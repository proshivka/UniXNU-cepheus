// Called from load_init_program after allocation of its scratch page.
extern dev_t cepheus_minor(unsigned);
extern dev_t mdevlookup(int);
extern void nabu_mark_text(const char *, unsigned int);
extern void nabu_mark_num(const char *, unsigned long, unsigned int);

static const char *cepheus_step;
static __attribute__((noreturn)) void
cepheus_mount_stop(const char *label, int error)
{
    extern void cepheus_report(void);
    cepheus_report();
    nabu_mark_text(cepheus_step, 2020);
    nabu_mark_num(label, (unsigned long)error, 2100);
    nabu_mark_text("MOUNT TEST STOPPED", 2180);
    __asm__ volatile("msr daifset, #0xf" ::: "memory");
    for (;;) __asm__ volatile("wfe");
}

static int
cepheus_mount(proc_t p, user_addr_t scratch, const char *path, const char *device,
    dev_t expected, int readonly)
{
    cepheus_step = "DEVICE ID";
    if (expected == NODEV || !scratch) return ENXIO;
    vnode_t node = NULLVP;
    cepheus_step = "LOOKUP TARGET";
    int err = vnode_lookup(path, 0, &node, vfs_context_current());
    if (err) return err;
    int valid = vnode_vtype(node) == VDIR;
    vnode_put(node);
    if (!valid) return ENOTDIR;
    cepheus_step = "LOOKUP DEVICE";
    err = vnode_lookup(device, 0, &node, vfs_context_current());
    if (err) return err;
    valid = vnode_vtype(node) == VBLK && vnode_specrdev(node) == expected;
    vnode_put(node);
    if (!valid) return ENXIO;
    cepheus_step = "MOUNT COPYOUT";
    user64_addr_t spec = scratch + 0x160;
    uint64_t flags = readonly ? MNT_RDONLY : 0;
    uint16_t mode = 1;
    uint32_t owner = 99;
    uint8_t payload[0x150] = {0};
    struct mount_args req = {.type = scratch + 0x100, .path = scratch + 0x120,
        .flags = (int)flags, .data = scratch + 0x200};
    memcpy(payload, &spec, sizeof(spec));
    memcpy(payload+8, &flags, sizeof(flags));
    memcpy(payload+16, &mode, sizeof(mode));
    memcpy(payload+0x144, &owner, sizeof(owner));
    memcpy(payload+0x148, &owner, sizeof(owner));
    if (copyout("apfs", req.type, 5) || copyout(path, req.path, strlen(path)+1) ||
        copyout(device, spec, strlen(device)+1) || copyout(payload, req.data, sizeof(payload)))
        return EFAULT;
    int32_t result = 0;
    cepheus_step = "VFS MOUNT CALL";
    err = mount(p, &req, &result);
    if (err) return err;
    cepheus_step = "POST MOUNT LOOKUP";
    vnode_t vp = NULLVP;
    err = vnode_lookup(path, 0, &vp, vfs_context_current());
    if (err) return err;
    cepheus_step = "VERIFY MOUNT";
    mount_t mp = vnode_mount(vp);
    vnode_t disk = vfs_devvp(mp);
    if (!disk || vnode_specrdev(disk) != expected || strcmp(vfs_statfs(mp)->f_fstypename,"apfs") ||
        ((vfs_flags(mp) & MNT_RDONLY) != 0) != readonly) err = EINVAL;
    if (disk) vnode_put(disk);
    vnode_put(vp);
    return err;
}
