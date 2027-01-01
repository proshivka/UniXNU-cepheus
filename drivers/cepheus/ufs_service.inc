#include <IOKit/IOLocks.h>
extern "C" void cepheus_publish(int (*)(unsigned, uint64_t, unsigned char *, unsigned), void (*)(void));
static OSSharedPtr<IOMemoryMap> hcMap;
static IOLock *ioGate;
static int diskRead(unsigned unit, uint64_t off, uint8_t *dst, unsigned len)
{
    IOLockLock(ioGate);
#ifdef CEPHEUS_SYSTEM
    bool ok = readWindow(unit, off, dst, len);
#else
    bool ok = unit == 0 && readWindow(off, dst, len);
#endif
    IOLockUnlock(ioGate);
    return ok;
}

#include <libkern/c++/OSString.h>
#include <libkern/c++/OSIterator.h>
#include <libkern/c++/OSDictionary.h>
extern "C" void nabu_mark_num(const char *, unsigned long, unsigned int);
static void reportMedia()
{
    OSDictionary *match = IOService::serviceMatching("IOMedia");
    OSIterator *it = match ? IOService::getMatchingServices(match) : nullptr;
    if (!it) {
        nabu_mark_text("IOMEDIA ENUM FAILED", 900);
    } else {
        unsigned count = 0, found = 0;
        while (OSObject *obj = it->getNextObject()) {
            IOService *svc = OSDynamicCast(IOService, obj);
            if (!svc) continue;
            ++count;
            OSString *name = OSDynamicCast(OSString, svc->getProperty("BSD Name"));
            if (name && name->isEqualTo("ufsro1")) ++found;
        }
        if (it->isValid()) {
            nabu_mark_num("IOMEDIA TOTAL ", count, 900);
            nabu_mark_num("IOMEDIA UFSRO1 ", found, 980);
        } else nabu_mark_text("IOMEDIA RETRY", 900);
        it->release();
    }
    if (match) match->release();
}
