    if (cepheus_minor(0) != NODEV) {
        user_addr_t area = (user_addr_t)scratch_addr;
        nabu_mark_text("MOUNT SYSTEMOS", 1100);
        int ce = cepheus_mount(p, area, "/private/preboot", "/dev/ufsro1", cepheus_minor(1), 1);
        if (ce) {
            nabu_mark_num("SYSTEMOS ERR ", (unsigned long)ce, 1180);
            panic("cepheus SystemOS failed %d", ce);
        }
        nabu_mark_text("SYSTEMOS RO OK", 1180);
        ce = cepheus_mount(p, area, "/private/var", "/dev/md0", mdevlookup(0), 0);
        if (ce) {
            nabu_mark_num("DATA ERR ", (unsigned long)ce, 1260);
            panic("cepheus RAM Data failed %d", ce);
        }
        nabu_mark_text("RAM DATA RW OK", 1260);
        const char env[] = "DYLD_SHARED_CACHE_DIR=/private/preboot/System/Library/Caches/com.apple.dyld";
        user64_addr_t vec[2] = {area + 0x600, USER_ADDR_NULL};
        if (copyout(env, vec[0], sizeof(env)) || copyout(vec, area+0x500, sizeof(vec)))
            panic("cepheus cache path");
        init_envp = area+0x500;
        nabu_mark_text("SYSTEM LAUNCHD EXEC", 1340);
    }
