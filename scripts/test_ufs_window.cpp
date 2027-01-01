// Run with the first 229 4K blocks of userdata and the original Update APFS image.
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
static uint8_t prefix[229*4096], buffer[12288];
static unsigned gLastBlock = 29644799;
static FILE *image;
static constexpr unsigned base = 507904;
static bool receiveBlock(unsigned block)
{
    assert(block >= base);
    unsigned i = block - base;
    if (i < 229) {
        memcpy(buffer+8192, prefix + i*4096, 4096);
        return true;
    }
    assert(i < 228+45568);
    return !fseek(image, (i-228)*4096, SEEK_SET) && fread(buffer+8192,1,4096,image)==4096;
}
#include "../drivers/cepheus/ufs_window.inc"
int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *disk = fopen(argv[1], "rb");
    image = fopen(argv[2], "rb");
    assert(disk && image && fread(prefix, 1, sizeof prefix, disk) == sizeof prefix);
    unsigned last = 29644794;
    assert(!checkImage(base, base+100));
    const unsigned damage[] = {11,32*4096+24,128*4096+24,227*4096+64,228*4096+32};
    for (unsigned i: damage) {
        prefix[i] ^= 1;
        assert(!checkImage(base, last));
        prefix[i] ^= 1;
    }
    assert(checkImage(base, last));
    uint8_t a[8193], b[8193];
    constexpr unsigned size = imageBlocks*4096;
    unsigned offsets[] = {0, 511, 4095, 0x1000000, size-sizeof(a)};
    for (unsigned off: offsets) {
        assert(!fseek(image,off,SEEK_SET) && fread(a,1,sizeof a,image)==sizeof a);
        assert(readWindow(off,b,sizeof b) && !memcmp(a,b,sizeof a));
    }
    assert(!readWindow(size, b, 1) && !readWindow(UINT64_MAX,b,1));
    fclose(image);
    fclose(disk);
    puts("FAT copies, NXSB, boundaries and unaligned reads passed");
}
