# BootFix · Windows 引导修复工具

**Windows 10 / 11 x64　|　3.2 测试版　|　中文图形界面**

电脑找不到 Windows 启动项、提示 BCD 缺失，或 EFI 系统分区（ESP）变成 RAW 时，可以先用 BootFix 检测，再根据报告选择修复方式。

> [!WARNING]
> 本版未签名，已通过 770 项模拟检查，真实 WinPE 写入和断开救援 U 盘后的冷启动仍待验证。请先使用演示模式。分区操作仅建议在有快照的虚拟机或有独立备份、可恢复的测试机上进行。硬盘掉盘、异响或报读写错误时，请停止操作，优先保全数据。

## 下载与演示

1. 在本仓库的 **Releases** 打开 **`v3.2.0-beta.1`**，展开 **Assets**，下载 **`BootFix-3.2.0-beta.1-x64.zip`** 和 `SHA256SUMS.txt`。GitHub 自动生成的 **Source code** 压缩包里没有程序。
2. 核对校验值后解压整个程序包。双击 **`演示模式.cmd`**，确认右上角显示“演示模式 · 模拟数据”。演示使用 7 组模拟案例，不会修复本机磁盘。
3. 首项展示 ESP 变成 RAW 的情况。第二项展示原位格式化失败后如何在同一块 SSD 上另建 ESP。图中的盘符和分区编号仅用于演示。

<details>
<summary>如何在 Windows 上核对下载文件</summary>

在下载目录打开 PowerShell，运行以下命令，把结果与同一版本的 `SHA256SUMS.txt` 中的 64 位十六进制数逐位核对，大小写可忽略。不同则不要运行。

```powershell
(Get-FileHash -LiteralPath '.\BootFix-3.2.0-beta.1-x64.zip' -Algorithm SHA256).Hash
```

校验值可以检查文件内容是否一致，无法替代发行者的数字签名。

</details>

![演示模式中选中 ESP 分区损坏，原位重建前会备份镜像](04-源码仓库/docs/esp-raw.png)

## 能处理哪些情况

| 检测结果 | 程序提供的操作 |
| --- | --- |
| EFI 分区可读，引导文件缺失或异常 | 备份原文件，再用 BCDBoot 修复 |
| 同盘唯一 ESP 变为 RAW 或文件系统损坏 | 备份并校验原始镜像，确认后快速格式化为 FAT32，再生成 Windows 引导 |
| 原位格式化明确失败，旧分区和镜像复核通过 | 优先使用同盘未分配空间。必要时单独确认压缩 Windows 分区 512 MiB，再另建 ESP |
| 同盘 ESP 缺失 | 检查可用空间和磁盘布局，确认后新建 ESP |
| 传统 BIOS / MBR，唯一 NTFS 活动主分区 | 修复 BIOS 引导文件，保留原分区标志和引导扇区 |

<details>
<summary>查看同盘另建 ESP 的演示画面</summary>

![模拟格式化失败，尚未压缩系统分区](docs/esp-fallback.png)

新 ESP 的引导文件和 BCD 检查通过后，仍可保留旧 ESP。移除旧分区需要单独核对两次，程序不会自动删除。文件检查通过后仍需验证固件实际从哪个分区启动。

</details>

## 使用前请确认

- **普通 Windows 仅检测。** 验证修复功能需要从已制作好的 64 位 WinPE 救援 U 盘启动，用管理员权限运行 `BootFix.exe`。EFI 重建还要求 UEFI 模式和 VDS 服务。程序包不含 WinPE。
- **先备份重要资料到另一块盘。** 格式化会清空 ESP 上的所有文件，包括其他系统和厂商的引导文件。BootFix 只重建 Windows 引导，操作失败不会自动回滚。
- **先核实目标。** PE 中的系统盘符可能变化。多系统、第三方引导、跨盘布局、多个 ESP、BitLocker 或误删分区等情况请先人工核查。
- **求助时保护隐私。** 只分享脱敏后的报错文字、操作阶段和必要的环境信息。请勿公开原始报告、磁盘镜像、序列号、密码或 BitLocker 恢复密钥。

[查看演示步骤和修复限制](04-源码仓库/docs/使用说明.md) · [WinPE 测试清单](04-源码仓库/docs/WinPE验收清单.md)

## 从源码构建

1. 在 Windows x64 安装 Visual Studio 2022 或 Build Tools，选择“使用 C++ 的桌面开发”、MSVC x64/x86 工具和 Windows SDK。仓库已有应用图标，常规编译不需要 Python。仅重新生成图标时需要 Python 与 Pillow。
2. 在仓库根目录打开 PowerShell，运行 `.\build.cmd`。脚本会查找本机 MSVC，编译资源，运行模拟测试，成功后生成 `release\BootFix.exe`。
3. 在根目录双击 `演示模式.cmd`，或在 PowerShell 运行 `.\release\BootFix.exe --demo`。检查报告和演示步骤，不要在开发机上验证实际分区写入。

构建使用 C++17、Win32 和静态运行库。测试入口为 `src/tests.cpp`，使用模拟存储和工作目录内的测试文件。成功时有 `PASS: 770 checks` 字样。测试输出在 `build/`，不应提交到仓库。

重新分发自己编译的版本时，只将 `release/` 里的 `BootFix.exe`、`演示模式.cmd` 和 `先读我.txt` 打成程序包。两处同名演示脚本使用的相对路径不同，务必保留各自的位置。重新打包后重新计算校验值。
