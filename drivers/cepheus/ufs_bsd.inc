// Dedicated read-only block major. The RAM device remains separate.
typedef int (*cepheus_reader_t)(uint64_t, unsigned char *, unsigned);
static cepheus_reader_t ufs_reader;
static unsigned ufs_sector = 512;
#define UFS_BYTES (45568ULL * 4096)
void cepheus_publish(cepheus_reader_t);
dev_t cepheus_disk(void);

void
cepheus_publish(cepheus_reader_t reader)
{
	__atomic_store_n(&ufs_reader, reader, __ATOMIC_RELEASE);
}

static int
ufsro_open(dev_t d, int flags, __unused int type, __unused struct proc *p)
{
	if (minor(d)) return ENXIO;
	return (flags & FWRITE) ? EROFS : 0;
}

static int
ufsro_size(__unused dev_t d)
{
	return (int)__atomic_load_n(&ufs_sector, __ATOMIC_RELAXED);
}

static int
ufsro_ioctl(dev_t d, u_long cmd, caddr_t data, __unused int flag, __unused struct proc *p)
{
	uint32_t *v = (uint32_t *)data;
	switch (cmd) {
	case DKIOCGETBLOCKSIZE: *v = (unsigned)ufsro_size(d); break;
	case DKIOCSETBLOCKSIZE:
		if (*v < 512 || *v > 4096 || (*v & (*v - 1))) return EINVAL;
		__atomic_store_n(&ufs_sector, *v, __ATOMIC_RELAXED);
		break;
	case DKIOCISWRITABLE: *v = 0; break;
	case DKIOCGETBLOCKCOUNT: *(uint64_t *)data = UFS_BYTES / (unsigned)ufsro_size(d); break;
	case DKIOCGETMAXBLOCKCOUNTREAD:
	case DKIOCGETMAXSEGMENTCOUNTREAD: *(uint64_t *)data = 32; break;
	default: return ENOTTY;
	}
	return 0;
}

static void
ufsro_strategy(struct buf *bp)
{
	unsigned sec = (unsigned)ufsro_size(buf_device(bp));
	uint64_t block = (uint64_t)buf_blkno(bp);
	unsigned count = (unsigned)buf_count(bp);
	caddr_t ptr;
	int error = 0;
	buf_setresid(bp, buf_count(bp));
	if (!(buf_flags(bp) & B_READ)) error = EROFS;
	else if (block > UFS_BYTES / sec || count > UFS_BYTES - block * sec) error = EINVAL;
	else if (buf_map(bp, &ptr)) error = EIO;
	else {
		if (!ufs_reader(block * sec, (unsigned char *)ptr, count)) error = EIO;
		buf_unmap(bp);
		if (!error) buf_setresid(bp, 0);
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
	dev_t dev = makedev(maj, 0);
	if (!devfs_make_node(dev, DEVFS_BLOCK, UID_ROOT, GID_OPERATOR, 0400, "ufsro0")) {
		bdevsw_remove(maj, &ufsro_switch);
		return NODEV;
	}
	return dev;
}
