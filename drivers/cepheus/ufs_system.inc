// Fixed 21H461 extents, in 4K blocks relative to userdata. No write path.
static constexpr unsigned starts[] = {512*256, 6308*256, 9458*256};
static constexpr unsigned lengths[] = {5796*256, 3150*256, 10*256};
static constexpr uint8_t ids[][16] = {
    {0x50,0xf8,0xa6,0x7f,0xaf,0xc1,0x4a,0x1b,0xbc,0xbb,0x82,0x16,0x26,0x74,0xc6,0x7f},
    {0xe8,0x86,0xf8,0x2c,0xee,0x56,0x4b,0x52,0xaf,0x5f,0xe7,0x0b,0xf4,0x63,0x20,0xc4},
    {0x3a,0x80,0xb4,0xd4,0xb9,0xe2,0x45,0x90,0xa4,0xe2,0x8d,0x81,0x33,0x31,0x07,0xba}
};
static unsigned partitionBase;

static bool checkImage(uint64_t first, uint64_t last)
{
    partitionBase = 0;
    if (first < 3 || last > gLastBlock || last < first || last-first+1 < starts[2]+lengths[2])
        return false;
    for (unsigned i=0; i<3; ++i) {
        if (!receiveBlock(unsigned(first)+starts[i])) return false;
        const uint8_t *p = buffer+8192;
        uint64_t blocks;
        memcpy(&blocks, p+40, sizeof(blocks));
        if (memcmp(p+32,"NXSB\0\x10\0\0",8) || blocks != lengths[i] ||
            memcmp(p+72, ids[i], 16)) return false;
    }
    partitionBase = unsigned(first);
    return true;
}

static bool readWindow(unsigned unit, uint64_t off, uint8_t *out, unsigned len)
{
    if (!partitionBase || unit >= 3 || !out) return false;
    uint64_t size = uint64_t(lengths[unit])*4096;
    if (off > size || len > size-off) return false;
    while (len) {
        unsigned skip = off % 4096;
        unsigned n = len < 4096-skip ? len : 4096-skip;
        if (!receiveBlock(partitionBase + starts[unit] + unsigned(off/4096))) return false;
        memcpy(out,buffer+8192+skip,n);
        off += n;
        out += n;
        len -= n;
    }
    return true;
}
