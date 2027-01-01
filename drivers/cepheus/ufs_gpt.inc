// SPDX-License-Identifier: BSD-2-Clause-Patent
// Single-shot NativeUfs transport. No disk publication or general SCSI interface.
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <libkern/libkern.h>
#include <vm/vm_kern.h>

static constexpr unsigned kDataMax = 4096;
static constexpr unsigned dmaBytes = 12288;
static struct {
    const char *stage;
    uint64_t first, last;
} gRootDiagnostic;
static uint32_t gLastBlock;
static uintptr_t host;
static uint8_t *buffer;
static uint64_t physical;

static void putReg(unsigned offset, uint32_t value)
{
    __asm__ volatile("dsb sy" ::: "memory");
    *reinterpret_cast<volatile uint32_t *>(host + offset) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

static void syncBuffer(bool before)
{
    for (unsigned i = 0; i < dmaBytes; i += 64) {
        if (before) {
            __asm__ volatile("dc civac, %0" :: "r"(buffer + i) : "memory");
        } else {
            __asm__ volatile("dc ivac, %0" :: "r"(buffer + i) : "memory");
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static uint32_t readBE(const uint8_t *p)
{
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

// Zero selects READ CAPACITY(10). Only the primary GPT blocks use READ(10).
static bool receiveBlock(unsigned block)
{
    if (block > 2 || readRegister(host, 0x58) || readRegister(host, 0x78)) return false;
    const unsigned size = block ? 4096 : 8;
    bzero(buffer, dmaBytes);
    uint32_t *list = reinterpret_cast<uint32_t *>(buffer);
    uint8_t *cmd = buffer + 4096;
    uint32_t *prd = reinterpret_cast<uint32_t *>(cmd + 1024);
    list[0] = 0x15000000; // storage, device to host, interrupt requested
    list[2] = 15;
    list[4] = uint32_t(physical + 4096);
    list[5] = uint32_t((physical + 4096) >> 32);
    list[6] = (128u << 16) | 128;
    list[7] = (256u << 16) | 1;
    prd[0] = uint32_t(physical + 8192);
    prd[1] = uint32_t((physical + 8192) >> 32);
    prd[3] = size - 1;
    cmd[0] = 1;
    cmd[1] = 0x40;
    cmd[14] = uint8_t(size >> 8);
    cmd[15] = uint8_t(size);
    cmd[16] = block ? 0x28 : 0x25;
    cmd[21] = uint8_t(block);
    cmd[24] = block ? 1 : 0;
    syncBuffer(true);
    showHex("READ STEP", block, 260);
    putReg(0x58, 1);
    unsigned n = 0;
    while ((readRegister(host, 0x58) & 1) && n++ < 100000) IODelay(10);
    if (readRegister(host, 0x58)) {
        showHex("DOORBELL", readRegister(host, 0x58), 330);
        showHex("UFS IS", readRegister(host, 0x20), 400);
        showHex("UFS HCS", readRegister(host, 0x30), 470);
        finish("UFS TIMEOUT");
    }
    syncBuffer(false);
    const uint8_t *rsp = cmd + 512;
    showHex("OCS", list[2] & 255, 330);
    showHex("UPIU", readBE(rsp), 400);
    showHex("SCSI", readBE(rsp + 4), 470);
    return !(list[2] & 255) && rsp[0] == 0x21 && !rsp[1] && !rsp[2] &&
           !rsp[3] && !rsp[6] && !rsp[7] && !readBE(rsp + 12);
}

static IOReturn hostRead4k(unsigned lun, uint64_t lba, unsigned blocks, uint8_t *out)
{
    if (lun || (lba != 1 && lba != 2) || blocks != 1 || !receiveBlock(unsigned(lba)))
        return kIOReturnIOError;
    memcpy(out, buffer + 8192, 4096);
    return kIOReturnSuccess;
}

/* ROOT_LAYOUT */

[[noreturn]] static void cepheusReadGpt(uintptr_t hc, uint32_t cap, uint32_t status, uint32_t enable)
{
    host = hc;
    if (!(enable & 1) || (status & 3) != 3 || readRegister(hc, 0x58) ||
        readRegister(hc, 0x78)) finish("UFS NOT IDLE OR READY");
    // Retain the allocation until reboot, even on timeout. Never reuse firmware memory.
    auto dma = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
        static_cast<IOOptionBits>(kIODirectionInOut) |
        static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
        static_cast<IOOptionBits>(kIOMemoryMapperNone), dmaBytes, 4096);
    if (!dma) finish("NO DMA BUFFER");
    IOByteCount bytes = 0;
    buffer = static_cast<uint8_t *>(dma->getBytesNoCopy());
    physical = dma->getPhysicalSegment(0, &bytes, kIOMemoryMapperNone);
    if (!buffer || !physical || (physical & 4095) || bytes < dmaBytes ||
        (!(cap & 0x01000000) && physical + dmaBytes > 0x100000000ULL)) finish("DMA RANGE");
    bzero(buffer, dmaBytes);
    syncBuffer(true);
    // Terminal single-CPU probe only. All allocation is complete. Keep the
    // mock root's PID 1 from preempting polling before the final WFE stop.
    __asm__ volatile("msr daifset, #3\n\tisb" ::: "memory");
    showHex("GPT POLL V2", 2, 190);
    putReg(0x24, 0);
    putReg(0x60, 0);
    for (unsigned n = 0; n < 10000 && (readRegister(hc, 0x60) & 1); ++n) IODelay(10);
    if ((readRegister(hc, 0x60) & 1) || readRegister(hc, 0x58)) finish("LIST BUSY");
    putReg(0x50, uint32_t(physical));
    putReg(0x54, uint32_t(physical >> 32));
    putReg(0x60, 1);
    if (readRegister(hc, 0x50) != uint32_t(physical) ||
        readRegister(hc, 0x54) != uint32_t(physical >> 32) ||
        !(readRegister(hc, 0x60) & 1) || !(readRegister(hc, 0x30) & 2)) finish("LIST REFUSED");
    if (!receiveBlock(0)) finish("READ CAPACITY FAILED");
    gLastBlock = readBE(buffer + 8192);
    showHex("LAST LBA", gLastBlock, 540);
    if (readBE(buffer + 8196) != 4096 || gLastBlock < 6 || gLastBlock == UINT32_MAX)
        finish("UNEXPECTED GEOMETRY");
    RootLayout layout;
    const char *reason = "GPT FAILED";
    if (!findRootLayout(&layout, &reason)) finish(reason);
    showHex("USERDATA FIRST", uint32_t(layout.userdataFirst), 860);
    showHex("USERDATA LAST", uint32_t(layout.userdataLast), 930);
    showHex("GPT COUNT", layout.gptEntryCount, 1000);
    finish("GPT OK BOTH CRC PASS");
}
