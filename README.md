# BootFix · Windows 引导修复工具

**Windows 10 / 11 x64　·　3.2 测试版　·　中文图形界面**

[**下载 BootFix 3.2 x64 测试版（ZIP）**](https://github.com/Keithandjingyi/BootFix/releases/download/v3.2.0-beta.1/BootFix-3.2.0-beta.1-x64.zip)　·　[校验文件](https://github.com/Keithandjingyi/BootFix/releases/download/v3.2.0-beta.1/SHA256SUMS.txt)　·　[版本说明](https://github.com/Keithandjingyi/BootFix/releases/tag/v3.2.0-beta.1)　·　[使用说明](04-源码仓库/docs/使用说明.md)

电脑提示 BCD 缺失、找不到 Windows 启动项，或 EFI 系统分区（ESP）变成 RAW 时，可以先用 BootFix 查看检测报告。程序支持修复引导文件、在原位置重建 ESP，以及在同一块硬盘另建 ESP。

> [!WARNING]
> 本版未签名，已通过 770 项模拟检查，真实 WinPE 写入及拔掉救援 U 盘后的冷启动仍待验证。请先使用演示模式。仅在有快照的虚拟机或有独立备份、可恢复的测试机上验证写入。硬盘掉盘、异响或报读写错误时，请停止操作，优先保全数据。

## 先试演示模式

1. 下载上方的 **`BootFix-3.2.0-beta.1-x64.zip`**。GitHub 自动生成的 **Source code** 压缩包不含 EXE。
2. 核对校验值后解压全部文件，阅读 `先读我.txt`，双击 `演示模式.cmd`。确认右上角显示“演示模式 · 模拟数据”。
3. 在 7 个模拟案例中，第一项演示 ESP 变成 RAW 后的原位重建，第二项演示原位格式化失败后的同盘替换。演示不会修改本机分区，图中的盘符和编号仅为示例。

<details>
<summary>在 Windows 中核对下载文件的 SHA-256</summary>

在下载目录打开 PowerShell，运行以下命令。

```powershell
(Get-FileHash -LiteralPath '.\BootFix-3.2.0-beta.1-x64.zip' -Algorithm SHA256).Hash
```

结果应与 [SHA256SUMS.txt](https://github.com/Keithandjingyi/BootFix/releases/download/v3.2.0-beta.1/SHA256SUMS.txt) 及下方的值一致，忽略字母大小写。若不一致请勿运行。校验值可以检查文件内容是否一致，无法替代发行者的数字签名。

```text
ff8dbd4219b735cc0ca11a9db9aec84630cfad9f5f897035fbcbad68cf669c34
```

</details>

![演示模式中检测到 ESP 变为 RAW，提示先备份镜像再重建](04-源码仓库/docs/esp-raw.png)

## 支持的修复方式

| 检测结果 | 程序提供的操作 |
| --- | --- |
| EFI 分区可读，引导文件缺失或异常 | 备份原文件，再用 BCDBoot 修复 |
| 同盘唯一 ESP 变为 RAW 或文件系统损坏 | 备份并校验原始镜像，确认后快速格式化为 FAT32，再生成 Windows 引导 |
| 原位格式化明确失败，旧分区和镜像复核通过 | 优先使用同盘未分配空间。必要时单独确认压缩 Windows 分区 512 MiB，再另建 ESP |
| 同盘 ESP 缺失 | 检查可用空间和磁盘布局，确认后新建 ESP |
| 传统 BIOS / MBR，唯一 NTFS 活动主分区 | 修复 BIOS 引导文件，保留原分区标志和引导扇区 |

<details>
<summary>查看同盘另建 ESP 的演示画面</summary>

![模拟原位格式化失败，尚未压缩系统分区](04-源码仓库/docs/esp-fallback.png)

新 ESP 的引导文件和 BCD 检查通过后，仍可保留旧 ESP。移除旧分区需要单独核对两次，程序不会自动删除。请在移除救援介质后验证固件实际从哪个分区启动。

</details>

## 使用前请确认

- **普通 Windows 仅检测。** 验证修复功能需要从已制作好的 64 位 WinPE 救援 U 盘启动，用管理员权限运行 `BootFix.exe`。EFI 重建还要求 UEFI 模式和 VDS 服务。程序包不含 WinPE。
- **先把重要资料备份到另一块盘。** 格式化会清空 ESP 上的所有文件，包括其他系统和厂商的引导文件。BootFix 只重建 Windows 引导，操作失败不会自动回滚。
- **先核实目标。** PE 中的系统盘符可能变化。多系统、第三方引导、跨盘布局、多个 ESP、BitLocker 或误删分区等情况请先人工核查。
- **求助时保护隐私。** 只分享脱敏后的报错文字、操作阶段和必要的环境信息。请勿公开原始报告、磁盘镜像、序列号、密码或 BitLocker 恢复密钥。

[演示步骤和修复限制](04-源码仓库/docs/使用说明.md)　·　[WinPE 测试清单](04-源码仓库/docs/WinPE验收清单.md)

## 从源码构建

[源码目录](04-源码仓库/src/)　·　[构建脚本](04-源码仓库/build.cmd)　·　[模拟测试](04-源码仓库/src/tests.cpp)

在 Windows x64 安装 Visual Studio 2022 或 Build Tools，选择“使用 C++ 的桌面开发”、MSVC x64/x86 工具和 Windows SDK。仓库已有应用图标，常规编译不需要 Python。

在克隆后的仓库根目录打开 PowerShell，先进入项目目录，再运行构建脚本。

```powershell
Set-Location -LiteralPath '.\04-源码仓库'
.\build.cmd
```

脚本会编译资源并执行模拟测试。看到 `PASS: 770 checks` 和 `Ready: release\BootFix.exe` 后，在同一窗口运行以下命令即可打开演示。

```powershell
.\release\BootFix.exe --demo
```

测试输出位于项目目录的 `build\` 中。分发自行编译的程序时，只将 `release\` 里的 `BootFix.exe`、`演示模式.cmd` 和 `先读我.txt` 打包，并重新计算校验值。
