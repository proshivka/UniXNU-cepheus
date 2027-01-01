// Feed the exact OS, SystemOS and AppOS APFS paths, in that order.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
static unsigned gLastBlock=29644799;
static uint8_t buffer[12288];
static bool receiveBlock(unsigned);
#include "../drivers/cepheus/ufs_system.inc"
static FILE *volumes[3];
static int corrupt=-1;
static bool receiveBlock(unsigned block)
{
    for (unsigned i=0;i<3;i++) {
        unsigned offset=block-507904-starts[i];
        if (offset >= lengths[i]) continue;
        assert(!fseeko(volumes[i],off_t(offset)*4096,SEEK_SET));
        assert(fread(buffer+8192,1,4096,volumes[i])==4096);
        if (int(i)==corrupt) buffer[8192+72]^=1;
        return true;
    }
    assert(false);
    return false;
}
int main(int argc,char **argv)
{
    assert(argc==4);
    for (int i=0;i<3;i++) {
        volumes[i]=fopen(argv[i+1],"rb");
        assert(volumes[i]);
    }
    assert(!checkImage(507904,507904+9468*256-2));
    for (corrupt=2;corrupt>=0;--corrupt) assert(!checkImage(507904,29644794));
    assert(checkImage(507904,29644794));
    uint8_t data[8193], reference[8193];
    for (unsigned i=0;i<3;i++) {
        uint64_t size=uint64_t(lengths[i])*4096;
        uint64_t offsets[]={0,4095,size-sizeof data};
        for (auto off:offsets) {
            assert(readWindow(i,off,data,sizeof data));
            assert(!fseeko(volumes[i],off,SEEK_SET));
            assert(fread(reference,1,sizeof data,volumes[i])==sizeof data);
            assert(!memcmp(reference,data,sizeof data));
        }
        assert(!readWindow(i,size-1,data,2));
        assert(!readWindow(i,UINT64_MAX,data,1));
        fclose(volumes[i]);
    }
    assert(!readWindow(3,0,data,1));
    puts("3 volumes: UUID, bounds and aligned/unaligned reads passed");
}
