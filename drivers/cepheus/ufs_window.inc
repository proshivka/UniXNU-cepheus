// Fixed FAT32 layout of the cepheus Update payload. Reject any other layout.
static constexpr unsigned imageBlocks = 45568, imageStart = 228;
static unsigned partitionBase;
static uint32_t little(const uint8_t *p)
{
    return p[0] | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

static bool checkImage(uint64_t first, uint64_t last)
{
    if (first < 3 || last > gLastBlock || last < first || last - first < 98303) return false;
    partitionBase = unsigned(first);
    const uint8_t *p = buffer + 8192;
    if (!receiveBlock(partitionBase) || little(p+11) != 0x20011000 ||
        p[15] || p[16] != 2 || little(p+32) != 98304 || little(p+36) != 96 ||
        little(p+44) != 2 || p[510] != 85 || p[511] != 170) return false;
    const char *names[] = {"EFI        ", "UNIXNU     ", "PAYLOADS   ", "RAMDISK IMG"};
    for (unsigned i = 0; i < 4; ++i) {
        if (!receiveBlock(partitionBase + 224 + i)) return false;
        unsigned j = 0;
        for (; j < 4096 && p[j]; j += 32) {
            if (p[j+11] & 8 || memcmp(p+j, names[i], 11)) continue;
            if (!!(p[j+11] & 16) != (i < 3) || p[j+20] || p[j+21] ||
                p[j+26] != i+3 || p[j+27] ||
                (i == 3 && little(p+j+28) != imageBlocks * 4096)) return false;
            break;
        }
        if (j == 4096 || !p[j]) return false;
    }
    for (unsigned fat = 32; fat <= 128; fat += 96) {
        for (unsigned c = 6; c < imageBlocks + 6; ++c) {
            if ((c == 6 || !(c % 1024)) && !receiveBlock(partitionBase + fat + c/1024)) return false;
            unsigned next = little(p + 4*(c % 1024)) & 0x0fffffff;
            if (c == imageBlocks + 5 ? next < 0x0ffffff8 : next != c+1) return false;
        }
    }
    return receiveBlock(partitionBase + imageStart) && !memcmp(p+32, "NXSB", 4) &&
        little(p+36) == 4096 && little(p+40) == imageBlocks && !little(p+44);
}

static bool readWindow(uint64_t off, uint8_t *out, unsigned len)
{
    constexpr uint64_t size = imageBlocks * 4096ULL;
    if (off > size || len > size - off || !out || !partitionBase) return false;
    while (len) {
        unsigned skip = off % 4096;
        unsigned n = len < 4096 - skip ? len : 4096 - skip;
        if (!receiveBlock(partitionBase + imageStart + unsigned(off/4096))) return false;
        memcpy(out, buffer + 8192 + skip, n);
        off += n;
        out += n;
        len -= n;
    }
    return true;
}
