"""Install the read-only block major in the patched XNU tree."""
from pathlib import Path
import sys

bsd = Path(sys.argv[1]) / 'bsd'
mem = bsd / 'dev/memdev.c'
init = bsd / 'kern/bsd_init.c'
parts = Path(__file__).parent
system = (parts/'ufs_init.inc').exists()
if 'cepheus_publish(' not in mem.read_text():
    with mem.open('a') as f:
        if system:
            f.write('\n#define CEPHEUS_SYSTEM 1\n')
        f.write('\n' + Path(__file__).with_name('ufs_bsd.inc').read_text())
s = init.read_text()
if 'cepheus_disk(' in s:
    sys.exit(0)

def insert(anchor, text):
    global s
    if s.count(anchor) != 1:
        raise ValueError(anchor)
    s = s.replace(anchor, text + '\n' + anchor)

insert('dev_t   rootdev;', '''
extern dev_t cepheus_disk(void);
extern void nabu_mark_text(const char *, unsigned int);
extern void nabu_mark_num(const char *, unsigned long, unsigned int);
static dev_t cepheus_root = NODEV;
static __attribute__((noreturn)) void
cepheus_stop(const char *msg)
{
    nabu_mark_text(msg, 2000);
    __asm__ volatile("msr daifset, #0xf" ::: "memory");
    for (;;) __asm__ volatile("wfe");
}
''')
insert('\t\tsetconf();', '''
        if (cepheus_root != NODEV) cepheus_stop("ROOT RETRY STOP");''')
insert('\t\tbsd_init_kprintf("vfs_mountroot\\n");', '''
        int ufs_test = 0;
        if (PE_parse_boot_argn("cepheus-ufs-ro", &ufs_test, sizeof(ufs_test)) && ufs_test == 1) {
            for (int i = 0; i < 500 && cepheus_root == NODEV; ++i) {
                cepheus_root = cepheus_disk();
                if (cepheus_root == NODEV) IOSleep(10);
            }
            if (cepheus_root == NODEV) cepheus_stop("UFS DISK NOT READY");
            rootdev = cepheus_root;
            strlcpy(rootdevice, "ufsro0", sizeof(rootdevice));
            nabu_mark_text("UFSRO0 MOUNT BEGIN", 1680);
        }''')
insert("\t\trootdevice[0] = '\\0';", '''
        if (cepheus_root != NODEV) {
            nabu_mark_num("MOUNT ERR ", (unsigned long)err, 1840);
            cepheus_stop("UFS MOUNT FAILED");
        }''')
insert('\t(void)vnode_ref(init_rootvnode);', '''
    if (cepheus_root != NODEV) {
        mount_t cm = mountlist.tqh_first;
        if (rootdev != cepheus_root || !cm->mnt_devvp ||
            vnode_specrdev(cm->mnt_devvp) != cepheus_root)
            cepheus_stop("ROOT DEVICE MISMATCH");
        if (strcmp(vfs_statfs(cm)->f_fstypename, "apfs")) cepheus_stop("ROOT NOT APFS");
        if (!(vfs_flags(cm) & MNT_RDONLY)) cepheus_stop("ROOT NOT READ ONLY");
        nabu_mark_text("UFS APFS RO ROOT OK", 1850);
    }''')
insert('\tload_init_program(p);', '''
    if (cepheus_root != NODEV) {
        mount_t cm = rootvnode ? vnode_mount(rootvnode) : NULL;
        if (!cm || !cm->mnt_devvp || vnode_specrdev(cm->mnt_devvp) != cepheus_root ||
            strcmp(vfs_statfs(cm)->f_fstypename, "apfs") || !(vfs_flags(cm) & MNT_RDONLY))
            cepheus_stop("UFS ROOT CHANGED");
        nabu_mark_text("UFS RO PID1 EXEC", 1920);
    }''')
init.write_text(s)

if system:
    target = bsd / 'kern/kern_exec.c'
    s = target.read_text()
    if 'SYSTEM LAUNCHD EXEC' not in s:
        anchor = '#if defined(XNU_OWNER_CACHE_MOUNT) && XNU_OWNER_CACHE_MOUNT'
        if anchor not in s:
            raise ValueError('Missing SystemOS patch')
        s = s.replace(anchor, (parts/'ufs_mount.inc').read_text() + '\n' + anchor, 1)
        marker = 'user_addr_t init_envp = USER_ADDR_NULL;'
        if s.count(marker) != 1:
            raise ValueError('Missing PID 1 environment')
        target.write_text(s.replace(marker, marker+'\n'+(parts/'ufs_init.inc').read_text()))
    # Only report failures, keeping the normal VFS control flow unchanged.
    target = bsd / 'vfs/vfs_syscalls.c'
    s = target.read_text()
    if 'APFS RETURN ERR ' not in s:
        for anchor, label in [
            ('NDINIT(&nd, LOOKUP, OP_MOUNT, FOLLOW, seg, devpath, ctx);', 'VFS DEVICE ERR '),
            ('error = VFS_MOUNT(mp, device_vnode, fsmountargs, ctx);', 'APFS RETURN ERR '),
        ]:
            if s.count(anchor) != 1:
                raise ValueError(anchor)
            if label == 'VFS DEVICE ERR ':
                start = s.index(anchor)
                end = s.index('goto out1;', start)
                if 'namei(&nd)' not in s[start:end]:
                    raise ValueError('Unexpected device lookup')
                s = s[:end] + 'extern void nabu_mark_num(const char *, unsigned long, unsigned int);\n' + \
                    f'                nabu_mark_num("{label}", (unsigned long)error, 1950);\n                ' + s[end:]
            else:
                s = s.replace(anchor, anchor + '''
        if (error) {
            extern void nabu_mark_num(const char *, unsigned long, unsigned int);
            nabu_mark_num("APFS RETURN ERR ", (unsigned long)error, 1950);
        }''')
        target.write_text(s)
