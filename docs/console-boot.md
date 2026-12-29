# Temporary XNU console on cepheus

The two manual workflows produce a Mu-Silicium boot image and an ARM64 kernel with a single-CPU ADT. The kernel source is XNU 10063.141.1. The DriverKit header set uses 10063.121.3. The console uses an empty RAM disk as md0. A missing root or init is expected. This test cannot start the iOS UI.

Use the firmware from temporary-uefi.yml with the FDT-only driver and the kernel from console.yml. The older stock Mu images lack the required compressed initrd support. Extract the artifacts into separate directories named firmware and console. In an isolated Python environment install uefi_firmware==1.17 and put mtools on PATH.

```sh
(cd console && shasum -a 256 -c SHA256SUMS)
python3 -m unittest discover -s scripts -p test_pack_console.py
python3 scripts/pack-console.py firmware/Mu-cepheus-unixnu.img \
  console/kernel.macho console/kernel.macho.adt cepheus-console.img
```

The packer checks the boot v1 layout, the original image ID, FAT file contents and each compressed chunk. It checks the firmware volume for the required loader and compressed initrd markers. These checks do not authenticate the firmware. The firmware expects ABL to place the initrd between DBI Dump and HYP. A different bootloader layout may cause payload discovery to fail.

Before a temporary boot confirm the target is an unlocked Mi 9 in bootloader fastboot. Record the screen from another device. ADB will disconnect. The diagnostic sequence is the UniXNU menu, DarwinBoot video and entry addresses, a green bar along the bottom, then kernel output. Only the last stage demonstrates XNU execution. A hang may require holding Power to restart.

```sh
fastboot getvar product
fastboot getvar unlocked
fastboot boot cepheus-console.img
```

Stop if the product differs from cepheus or the bootloader is locked. The test does not require unlocking, formatting, flashing or replacing any partition. Do not select unrelated boot entries.
