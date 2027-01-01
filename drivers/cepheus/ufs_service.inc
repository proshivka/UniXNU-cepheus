#include <IOKit/IOLocks.h>
extern "C" void cepheus_publish(int (*)(uint64_t, unsigned char *, unsigned));
static OSSharedPtr<IOMemoryMap> hcMap;
static IOLock *ioGate;
static int diskRead(uint64_t off, uint8_t *dst, unsigned len)
{
    IOLockLock(ioGate);
    bool ok = readWindow(off, dst, len);
    IOLockUnlock(ioGate);
    return ok;
}
