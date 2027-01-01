// Dedicated read-only block major. The RAM device remains separate.
typedef int (*cepheus_reader_t)(unsigned, uint64_t, unsigned char *, unsigned);
static cepheus_reader_t ufs_reader;
#ifdef CEPHEUS_SYSTEM
static const uint64_t ufs_bytes[] = {5796ULL << 20, 3150ULL << 20, 10ULL << 20};
#else
static const uint64_t ufs_bytes[] = {45568ULL * 4096};
#endif
#define CEPHEUS_UNITS (sizeof(ufs_bytes)/sizeof(ufs_bytes[0]))
static unsigned ufs_sector[3] = {512, 512, 512};
static int ufs_major = -1;
dev_t cepheus_minor(unsigned);
dev_t
cepheus_minor(unsigned unit)
{
    if (ufs_major < 0 || unit >= CEPHEUS_UNITS) return NODEV;
    return makedev(ufs_major, unit);
}
static unsigned ufs_opens, ufs_ioctls, ufs_reads, ufs_errors, ufs_last_ioctl;
static void (*ufs_media_report)(void);
void cepheus_publish(cepheus_reader_t, void (*)(void));
void cepheus_report(void);
void
cepheus_report(void)
{
    extern void nabu_mark_num(const char *, unsigned long, unsigned int);
    if (ufs_media_report) ufs_media_report();
    nabu_mark_num("S1 OPEN ", __atomic_load_n(&ufs_opens, __ATOMIC_RELAXED), 1100);
    nabu_mark_num("S1 IOCTL ", __atomic_load_n(&ufs_ioctls, __ATOMIC_RELAXED), 1180);
    nabu_mark_num("S1 READ ", __atomic_load_n(&ufs_reads, __ATOMIC_RELAXED), 1260);
    nabu_mark_num("S1 IO ERR ", __atomic_load_n(&ufs_errors, __ATOMIC_RELAXED), 1340);
    nabu_mark_num("S1 UNKNOWN ", __atomic_load_n(&ufs_last_ioctl, __ATOMIC_RELAXED), 1420);
}
dev_t cepheus_disk(void);

void
cepheus_publish(cepheus_reader_t reader, void (*report)(void))
{
    ufs_media_report = report;
	__atomic_store_n(&ufs_reader, reader, __ATOMIC_RELEASE);
}

static int
ufsro_open(dev_t d, int flags, __unused int type, __unused struct proc *p)
{
	if ((unsigned)minor(d) >= CEPHEUS_UNITS) return ENXIO;
	if (minor(d) == 1) __atomic_fetch_add(&ufs_opens, 1, __ATOMIC_RELAXED);
	return (flags & FWRITE) ? EROFS : 0;
}

static int
ufsro_size(__unused dev_t d)
{
	if ((unsigned)minor(d) >= CEPHEUS_UNITS) return -1;
	return (int)__atomic_load_n(&ufs_sector[minor(d)], __ATOMIC_RELAXED);
}

static int
ufsro_ioctl(dev_t d, u_long cmd, caddr_t data, __unused int flag, __unused struct proc *p)
{
	uint32_t *v = (uint32_t *)data;
	if ((unsigned)minor(d) >= CEPHEUS_UNITS) return ENXIO;
	if (minor(d) == 1) __atomic_fetch_add(&ufs_ioctls, 1, __ATOMIC_RELAXED);
	switch (cmd) {
	case DKIOCGETBLOCKSIZE: *v = (unsigned)ufsro_size(d); break;
	case DKIOCSETBLOCKSIZE:
		if (*v < 512 || *v > 4096 || (*v & (*v - 1))) return EINVAL;
		__atomic_store_n(&ufs_sector[minor(d)], *v, __ATOMIC_RELAXED);
		break;
	case DKIOCISWRITABLE: *v = 0; break;
	case DKIOCGETBLOCKCOUNT: *(uint64_t *)data = ufs_bytes[minor(d)] / (unsigned)ufsro_size(d); break;
	case DKIOCGETMAXBLOCKCOUNTREAD:
	case DKIOCGETMAXSEGMENTCOUNTREAD: *(uint64_t *)data = 32; break;
	default:
        if (minor(d) == 1) __atomic_store_n(&ufs_last_ioctl, (unsigned)cmd, __ATOMIC_RELAXED);
        return ENOTTY;
	}
	return 0;
}

static void
ufsro_strategy(struct buf *bp)
{
	dev_t d = buf_device(bp);
    unsigned sec = (unsigned)ufsro_size(d);
	uint64_t block = (uint64_t)buf_blkno(bp);
	unsigned count = (unsigned)buf_count(bp);
	caddr_t ptr;
	int error = 0;
	buf_setresid(bp, buf_count(bp));
	if (!(buf_flags(bp) & B_READ)) error = EROFS;
	else if ((unsigned)minor(d) >= CEPHEUS_UNITS || !sec) error = ENXIO;
	else if (block > ufs_bytes[minor(d)] / sec || count > ufs_bytes[minor(d)] - block * sec) error = EINVAL;
	else if (buf_map(bp, &ptr)) error = EIO;
	else {
		if (!ufs_reader((unsigned)minor(d), block * sec, (unsigned char *)ptr, count)) error = EIO;
		buf_unmap(bp);
		if (!error) buf_setresid(bp, 0);
	}
	if (minor(d) == 1) {
        if (buf_flags(bp) & B_READ) __atomic_fetch_add(&ufs_reads, 1, __ATOMIC_RELAXED);
        if (error) __atomic_fetch_add(&ufs_errors, 1, __ATOMIC_RELAXED);
    }
    if (error) buf_seterror(bp, error);
	buf_biodone(bp);
}

static const struct bdevsw ufsro_switch = {
	.d_open = ufsro_open, .d_close = mdevclose, .d_strategy = ufsro_strategy,
	.d_ioctl = ufsro_ioctl, .d_dump = eno_dump, .d_psize = ufsro_size, .d_type = D_DISK,
};

dev_t
cepheus_disk(void)
{
	if (!__atomic_load_n(&ufs_reader, __ATOMIC_ACQUIRE)) return NODEV;
	int maj = bdevsw_add(-1, &ufsro_switch);
	if (maj < 0) return NODEV;
    static const char *const names[] = {"ufsro0", "ufsro1", "ufsro2"};
    for (unsigned unit = 0; unit < CEPHEUS_UNITS; ++unit) {
        if (!devfs_make_node(makedev(maj, unit), DEVFS_BLOCK, UID_ROOT, GID_OPERATOR,
            0400, "%s", names[unit])) panic("ufsro node creation failed");
    }
    ufs_major = maj;
    return cepheus_minor(0);
}
