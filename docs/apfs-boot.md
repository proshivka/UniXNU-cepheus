# iPadOS 17.7.11 APFS boot test on cepheus

The goal is to observe PID 1 on an Apple Update RAM disk. This disk contains recovery services. It does not contain a complete installed iPadOS environment or SpringBoard.

UEFI reads a FAT32 volume from userdata and passes the APFS image to DarwinBoot. XNU uses md0 as its root. The test does not depend on the experimental XNU UFS driver. Use the FDT-only Mu image from the temporary UEFI workflow, without the previous console FAT initrd. That embedded FAT would supply a competing configuration.

## Build locally

Run the console workflow with the APFS option enabled. Extract the downloaded artifact into build/apfs-kernel and check its SHA256SUMS. Use the Update identity of iPad_Pro_HFR_17.7.11_21H461_Restore.ipsw for j120ap. Preserve the IM4P containers, including the header. The packer checks their SHA-384 against the selected BuildManifest entries.

| IPSW member | Local file |
| --- | --- |
| 044-75209-038.dmg | build/RestoreRamDisk.im4p |
| Firmware/044-75209-038.dmg.trustcache | build/RestoreTrustCache.im4p |

Use Python 3.11 or newer on macOS with mtools and 7zz on PATH.

```sh
(cd build/apfs-kernel && shasum -a 256 -c SHA256SUMS)
CHECK_FAT=1 python3 -m unittest discover -s scripts -p test_pack_apfs.py
python3 scripts/pack-apfs.py build build/apfs-kernel/kernel.macho build/userdata-apfs.img
```

The packer verifies the APFS container and checks the signatures and CDHashes of launchd, dyld and libSystem. DarwinBoot accepts a bundle of version 2 trust caches. The converter keeps all original version 1 records and the UUID, appending zero category and reserved bytes to each entry. The original APFS bytes are unchanged. The output has a 384 MiB FAT32 filesystem with 4096-byte sectors. The final image is checked with fsck_msdos and every file is read back.

## Device test

Writing this image to userdata destroys Android user data and may require reformatting data in recovery before Android can start again. It does not securely erase the entire partition. Confirm device identity, unlocked state, partition size and block size before any write. Only userdata is the intended flash target. Load the UEFI image temporarily with fastboot boot. A successful fastboot transfer does not prove a successful APFS mount.

Record the screen. The menu title is Mi 9 APFS. Check for DarwinBoot handoff, the mounted root, and evidence of launchd execution. A green exec errno line is a failed attempt. Capture the number and preceding messages.
