# UniXNU · 小米 9

[English](README-en.md) · [Русский](README-ru.md) · [简体中文](README-zh.md)

**XNU 10063.141.1 已在骁龙 855 上启动 `launchd`。** 本项目为小米 9（`cepheus`，SM8150）的实验性移植，已在 6 GB 内存机型上测试。目前启动的是 iPadOS 17.7.11 更新环境的 RAM 磁盘，尚未验证 SpringBoard 和完整桌面。

## 真机验证进度

| 组件 | 结果与限制 |
| --- | --- |
| 启动链 | Android 启动镜像 → BootShim → Mu-Silicium UEFI → DarwinBoot → ARM64 XNU。控制台使用固件传入的帧缓冲区。 |
| PID 1 | 屏幕显示了 `LAUNCHD MAIN CONFIRMED`、`/usr/local/bin/restored_update` 和 `SPAWN errno 0`。服务启动请求成功，尚未确认服务能否持续运行。 |
| 存储 | XNU 已读取 UFSHCI 寄存器。通过 TWRP 读取的主、备 GPT 分区条目一致。NativeUfs 直接读取磁盘仍在测试中。 |
| 触控 | TWRP 已捕获 ST FTS 双指触控事件。XNU 测试在 I²C 传输前停于 S_AHB 时钟检查，显示 `OFF MASK 2`。 |

## 选择测试模式

建议先试用[临时控制台](docs/console-boot.md)。仅在已解锁的 `cepheus` 上测试，先校验镜像并确认可以进入恢复模式。XNU 启动时 ADB 会断开。若设备停止响应，请拍摄屏幕。

| 目标 | [内核构建参数](.github/workflows/console.yml) | 预期结果 |
| --- | --- | --- |
| 首次启动 | 关闭所有开关 | 控制台使用空 RAM 磁盘，找不到 init 属于预期现象。 |
| 检查 GPT | 仅开启 `gpt=true` | 查询容量，读取 LUN 0 的第 1 和第 2 号逻辑块，停在结果画面。 |
| PID 1 | 仅开启 `apfs=true` | [启动更新环境 RAM 磁盘](docs/apfs-boot.md)。 |
| 触控 | `apfs=true`、`touch=true` | 检查时钟，若控制器响应则进行 30 秒触控测试。 |

**APFS 测试流程会覆盖 userdata 上的 Android 数据和内部存储文件。** 请先备份。临时控制台与 GPT 测试使用独立的内存启动镜像，请勿将它刷入手机分区。

### 从内存启动 GPT 测试

准备[临时 UEFI 固件](.github/workflows/temporary-uefi.yml)和启用 GPT 测试的内核。目录及依赖见[控制台指南](docs/console-boot.md)。请使用尚不存在的输出文件名。

```sh
(cd console && shasum -a 256 -c SHA256SUMS)
python3 scripts/pack-console.py --gpt firmware/Mu-cepheus-unixnu.img \
  console/kernel.macho console/kernel.macho.adt cepheus-gpt.img
fastboot getvar product
fastboot getvar unlocked
```

确认只连接了一台已解锁的 `cepheus` 后，执行 `fastboot boot cepheus-gpt.img`。屏幕应显示 `CEPHEUS GPT READ ONLY`。[驱动](drivers/cepheus/ufs_gpt.inc)在内存中配置控制器队列，仅发送 READ CAPACITY(10) 和 READ(10)，要求逻辑块大小为 4096 字节，分区表包含 32 个条目。`GPT OK BOTH CRC PASS` 表示主 GPT 表头和条目数组均通过 CRC 校验。正常进入 launchd 不能证明该测试已通过。

## 开发资料

[设备配置](board.toml) · [内核配置](configs/cepheus_defconfig) · [显示与 ADT](scripts/make-cepheus-adt.py) · [真机记录清单](docs/device-capture-checklist.md)

本项目基于 [UniXNU](https://github.com/Lux12138/UniXNU) 和 [unixnu-nabu](https://github.com/Lux12138/unixnu-nabu)。[XNU 8796 构建流程](.github/workflows/build-kernel-8796.yml)和[早期设备笔记](https://github.com/proshivka/UniXNU-cepheus/blob/b2e74f4/README.md)记录了另一条开发路线。使用历史参数前请核对本机分区布局。
