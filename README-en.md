# UniXNU · Xiaomi Mi 9

[English](README-en.md) · [Русский](README-ru.md) · [简体中文](README-zh.md)

**XNU 10063.141.1 reaches `launchd` on Snapdragon 855.** This experimental port targets the Xiaomi Mi 9 (`cepheus`, SM8150). The tested 6 GB phone boots an iPadOS 17.7.11 Update RAM disk. SpringBoard and a usable iPadOS desktop remain unverified.

## What runs on the phone

| Component | Evidence and limits |
| --- | --- |
| Boot | Android boot image → BootShim → Mu-Silicium UEFI → DarwinBoot → ARM64 XNU. The console uses the framebuffer supplied by firmware. |
| PID 1 | The screen showed `LAUNCHD MAIN CONFIRMED`, then `/usr/local/bin/restored_update` and `SPAWN errno 0`. These markers establish launchd startup and a successful spawn request. They do not measure service lifetime. |
| Storage | XNU read UFSHCI registers. The primary and backup GPT entries matched when read through TWRP. NativeUfs disk access is under test. |
| Touch | TWRP reported two simultaneous contacts on ST FTS. The XNU test stopped at `OFF MASK 2` on S_AHB before an I²C transfer. |

## Choose a test

Start with the [temporary console](docs/console-boot.md). Use an already unlocked `cepheus`, check the firmware and kernel artifacts, and keep a recovery path. ADB disconnects when XNU starts. Photograph the screen if the device stops responding.

| Goal | [Console workflow](.github/workflows/console.yml) inputs | Expected result |
| --- | --- | --- |
| First boot | All switches off | Console with an empty RAM disk. Missing init is expected. |
| GPT diagnostics | Only `gpt=true` | Read capacity and primary GPT blocks 1 and 2 on LUN 0. The test stops on screen. |
| PID 1 | Only `apfs=true` | [Update RAM disk procedure](docs/apfs-boot.md). |
| Touch | `apfs=true`, `touch=true` | Early clock checks followed by a 30-second input test if the controller responds. |

**The APFS procedure replaces Android userdata and internal files.** Back up first. The temporary console and GPT test use a separate RAM image. Never flash that image to a partition.

### RAM-only GPT test

Use the [temporary UEFI workflow](.github/workflows/temporary-uefi.yml) and the GPT kernel from the same project. Follow the [console setup](docs/console-boot.md) for directory names and tools. Use a fresh output filename.

```sh
(cd console && shasum -a 256 -c SHA256SUMS)
python3 scripts/pack-console.py --gpt firmware/Mu-cepheus-unixnu.img \
  console/kernel.macho console/kernel.macho.adt cepheus-gpt.img
fastboot getvar product
fastboot getvar unlocked
```

Only after confirming a single unlocked `cepheus`, run `fastboot boot cepheus-gpt.img`. Look for `CEPHEUS GPT READ ONLY`. The [reader](drivers/cepheus/ufs_gpt.inc) programs the controller queue in RAM and issues only READ CAPACITY(10) and READ(10). It requires 4096-byte blocks and 32 entries. `GPT OK BOTH CRC PASS` means the primary header and entry-array CRCs passed. A different boot menu or the normal launchd screen does not confirm this test.

## Development

[Board](board.toml) · [Kernel config](configs/cepheus_defconfig) · [Display and ADT](scripts/make-cepheus-adt.py) · [Capture checklist](docs/device-capture-checklist.md)

Based on [UniXNU](https://github.com/Lux12138/UniXNU) and [unixnu-nabu](https://github.com/Lux12138/unixnu-nabu). The [XNU 8796 workflow](.github/workflows/build-kernel-8796.yml) and [earlier board notes](https://github.com/proshivka/UniXNU-cepheus/blob/b2e74f4/README.md) describe a separate development path. Verify device geometry locally before using any historical values.
