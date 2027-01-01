/* Included in nabu_early_mark.c only for the cepheus touch test.
 * SM8150 QUPv3 SE17, 7-bit address 0x49. Requires firmware and rails
 * from the boot chain. No reset, PMIC, firmware loading or flash writes. */
static unsigned long fts_ticks(void)
{
    unsigned long t;
    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(t));
    return t;
}

static unsigned long fts_hz;

static void fts_pause(unsigned ms)
{
    unsigned long start = fts_ticks();
    while (fts_ticks() - start < (fts_hz / 1000) * ms) {}
}

static unsigned fts_rd(vm_offset_t base, unsigned offset)
{
    unsigned v = *(volatile unsigned *)(base + offset);
    __asm__ volatile("dmb oshld" ::: "memory");
    return v;
}

static void fts_wr(vm_offset_t base, unsigned offset, unsigned value)
{
    __asm__ volatile("dmb oshst" ::: "memory");
    *(volatile unsigned *)(base + offset) = value;
    __asm__ volatile("dsb osh" ::: "memory");
}

/* One byte command, optionally followed by an 8-byte FIFO read. */
static unsigned fts_msg(vm_offset_t se, unsigned cmd, uint8_t *rx)
{
    unsigned sent = 0, words = 0;
    if (fts_rd(se, 0x40) & 0x1001) { return 1; }
    fts_wr(se, 0x618, ~0u);
    fts_wr(se, 0x80c, rx ? 0 : 1);
    fts_wr(se, rx ? 0x270 : 0x26c, rx ? 8 : 1);
    fts_wr(se, 0x600, ((rx ? 2u : 1u) << 27) | (0x49u << 9) |
           (cmd == 0x85 && !rx ? 4u : 0u));
    unsigned long start = fts_ticks();
    while (fts_ticks() - start < fts_hz / 100) {
        unsigned irq = fts_rd(se, 0x610);
        if (irq & 0x3300363eu) { return irq; }
        if (!rx && !sent && (irq & (1u << 30))) {
            fts_wr(se, 0x700, cmd);
            fts_wr(se, 0x80c, 0);
            sent = 1;
        }
        if (rx) {
            unsigned count = fts_rd(se, 0x804) & 0x1ffffff;
            if (count > 2 - words) { return 2; }
            while (count--) {
                unsigned v = fts_rd(se, 0x780);
                for (unsigned j = 0; j < 4; ++j) {
                    rx[4 * words + j] = (uint8_t)(v >> (8 * j));
                }
                ++words;
            }
        }
        if (irq & 1) {
            fts_wr(se, 0x618, irq);
            return (rx ? words == 2 : sent == 1) ? 0 : 3;
        }
        if (irq) { fts_wr(se, 0x618, irq & 0x4c000000); }
    }
    return 4;
}

static unsigned fts_poll(vm_offset_t se)
{
    unsigned fw = fts_rd(se, 0x68);
    nabu_mark_num("GENI protocol ", (fw >> 8) & 255, 420);
    if (((fw >> 8) & 255) != 3 || (fts_rd(se, 0x64) & 1)) { return 10; }
    if (fts_rd(se, 0x40) & 0x1001) { return 11; }
    for (unsigned i = 0xe24; i <= 0xe28; i += 4) {
        unsigned hw = fts_rd(se, i);
        if (((hw >> 24) & 63) != 32 || ((hw >> 16) & 63) < 2) { return 12; }
    }
    if ((fts_rd(se, 0x804) & 0x1ffffff) || (fts_rd(se, 0x800) & 0xfffffff)) { return 13; }
    static const unsigned config[][2] = {
        {0xe18,0},{0xe1c,0},{0x644,0},{0x258,0},{0x24,0x7f},{0x20,1},
        {0x7c,0},{0x48,0x71},{0x278,(10u<<20)|(11u<<10)|26u},
        {0x254,0},{0x260,0x7f8fe},{0x264,0xffefe},{0x284,0x7f8fe},
        {0x288,0xffefe},{0x810,0},{0x614,0x7f00363f}
    };
    fts_wr(se, 0x28, fts_rd(se, 0x28) | 0x7f);
    fts_wr(se, 0xe30, fts_rd(se, 0xe30) | 15);
    for (unsigned i = 0; i < sizeof(config)/sizeof(config[0]); ++i) {
        fts_wr(se, config[i][0], config[i][1]);
    }
    fts_wr(se, 0x814, ((fts_rd(se, 0xe28) >> 16) & 63) - 1);
    nabu_mark_text("ST FTS 0x49 SENSE ON", 500);
    unsigned err = fts_msg(se, 0x93, NULL);
    if (err) { return err; }
    fts_pause(30);
    nabu_mark_text("TOUCH SCREEN 30 SEC", 580);
    unsigned long start = fts_ticks();
    unsigned frames = 0;
    while (fts_ticks() - start < 30 * fts_hz) {
        uint8_t raw[8] = {0};
        struct cepheus_contact c;
        err = fts_msg(se, 0x85, NULL);
        if (!err) { err = fts_msg(se, 0, raw); }
        if (err) { return err; }
        if (cepheus_fts_decode(raw, sizeof(raw), &c)) {
            nabu_mark_num("SLOT ", c.slot, 700);
            if (c.event != 4) {
                nabu_mark_num("X ", c.x, 800);
                nabu_mark_num("Y ", c.y, 900);
            }
            nabu_mark_text(c.event == 4 ? "UP" : "DOWN", 1000);
            nabu_mark_num("EVENTS ", ++frames, 1100);
        } else { fts_pause(4); }
    }
    return frames ? 0 : 14;
}

/* GCC SM8150 CBCR bit 31 reports CLK_OFF. S_AHB also has a
 * hardware gating bit, so retain the raw registers for diagnosis. */
static unsigned fts_clock_sample(vm_offset_t gcc, unsigned raw[3])
{
    raw[0] = fts_rd(gcc, 0x1e004);
    raw[1] = fts_rd(gcc, 0x1e008);
    raw[2] = fts_rd(gcc, 0x1e274);
    return (raw[0] >> 31) | ((raw[1] >> 31) << 1) | ((raw[2] >> 31) << 2);
}

static void cepheus_fts_test(void)
{
    if (g_w != 1080 || g_h != 2340) { return; }
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(fts_hz));
    if (fts_hz < 1000 || fts_hz > 1000000000) { return; }
    nabu_mark_text("CEPHEUS FTS SE17 GCC V2", 260);
    vm_offset_t gcc = ml_io_map_unmappable(0x100000, 0x54000, VM_WIMG_IO);
    vm_offset_t pins = ml_io_map_unmappable(0x3d37000, 0x2000, VM_WIMG_IO);
    vm_offset_t se = ml_io_map_unmappable(0xc80000, 0x4000, VM_WIMG_IO);
    if (!gcc || !pins || !se) { nabu_mark_text("MAP ERROR", 340); return; }
    unsigned a = fts_rd(pins, 0), b = fts_rd(pins, 0x1000);
    unsigned vote = fts_rd(gcc, 0x52014);
    unsigned code = 15;
    if (((a | b) & 0x238) == 0) {
        unsigned raw[3];
        unsigned before = fts_clock_sample(gcc, raw);
        fts_wr(gcc, 0x52014, vote | 0x26);
        fts_pause(1);
        unsigned early = fts_clock_sample(gcc, raw);
        unsigned off = early;
        for (unsigned ms = 1; off && ms < 50; ++ms) {
            fts_pause(1);
            off = fts_clock_sample(gcc, raw);
        }
        unsigned readback = fts_rd(gcc, 0x52014);
        nabu_mark_num("GCC BEFORE ", vote, 340);
        nabu_mark_num("GCC VOTE ", readback, 1180);
        nabu_mark_num("OFF BEFORE ", before, 1360);
        nabu_mark_num("OFF 1MS ", early, 1440);
        nabu_mark_num("M AHB ", raw[0], 1910);
        nabu_mark_num("S AHB ", raw[1], 1990);
        nabu_mark_num("SE17 ", raw[2], 2070);
        nabu_mark_num("OFF MASK ", off, 2150);
        nabu_mark_num("GCC MISSING ", 0x26u & ~readback, 2230);
        code = 16;
        if (!off) {
            fts_wr(pins, 0, (a & ~0x1ffu) | 4);
            fts_wr(pins, 0x1000, (b & ~0x1ffu) | 4);
            code = fts_poll(se);
            fts_wr(pins, 0, a);
            fts_wr(pins, 0x1000, b);
        }
        fts_wr(gcc, 0x52014, vote);
    }
    nabu_mark_num("FTS RESULT ", code, 1280);
    fts_pause(30000);
}
