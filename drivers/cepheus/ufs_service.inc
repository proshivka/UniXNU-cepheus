#include <IOKit/IOLocks.h>
extern "C" void cepheus_publish(int (*)(unsigned, uint64_t, unsigned char *, unsigned));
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
