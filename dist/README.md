# WiFi 密码查看器

一个使用 C++17 和 Win32 API 编写的 Windows 桌面小工具，用来读取本机已经保存的
Wi-Fi 密码，并自动导出为 UTF-8 TXT 文件。界面为原生 Win32 GUI，无 .NET、无 Qt、
无 Electron，编译结果为静态链接的单文件 EXE。

> 仅用于查看和管理本人设备上已保存的网络。导出的 TXT 是明文密码，请妥善保管。

## 功能

- 枚举所有无线网卡和 Windows 已保存的 WLAN 配置。
- 调用 WLAN API 请求明文密钥，显示网络名称、密码、安全类型和网卡。
- 自动保存到 `文档\WifiPasswordTool\WiFi密码.txt`，每次刷新覆盖更新。
- 手动“保存为 TXT”，默认文件名带时间戳。
- 搜索过滤、双击复制密码、右键菜单复制密码/名称/全部信息。
- 启动时自动请求管理员权限；取消 UAC 后仍可运行，并可从界面重新提权。
- 无 Wi-Fi 硬件、WLAN 服务未启动、企业认证、开放网络、权限不足均有明确提示。
- 支持高 DPI（Per-Monitor V2），布局随 DPI 和窗口大小调整。
- 完全离线，不包含任何网络请求代码。

## 直接使用

发布包内有两个 EXE：

| 文件 | 适用系统 |
| --- | --- |
| `WifiPasswordTool_x64.exe` | 64 位 Windows 7 SP1 / 8 / 8.1 / 10 / 11 |
| `WifiPasswordTool_x86.exe` | 32 位或 64 位 Windows 7 SP1 / 8 / 8.1 / 10 / 11 |

两者都是静态链接，只依赖 Windows 自带组件（`msvcrt.dll`、`wlanapi.dll`、
`comctl32.dll` 等），不需要安装 .NET 或 VC++ 运行库。复制到其他 Windows 电脑
即可运行。

双击后会出现 UAC 提示，允许后自动扫描。默认自动保存位置：

```
%USERPROFILE%\Documents\WifiPasswordTool\WiFi密码.txt
```

实际“文档”路径可能被系统重定向到其他磁盘，程序界面会显示当前完整路径。

### 命令行参数

| 参数 | 说明 |
| --- | --- |
| `--no-elevate` | 不自动请求管理员权限；可列出网络，但部分密码可能不可读 |
| `--no-autosave` | 本次启动关闭自动保存 |
| `--elevated` | 内部使用，避免提权后的子进程再次请求 UAC |

环境变量 `WIFIPASSWORDTOOL_BACKUP_DIR` 可覆盖自动备份目录：

```powershell
$env:WIFIPASSWORDTOOL_BACKUP_DIR = "E:\MyWifiBackup"
.\WifiPasswordTool_x64.exe
```

## 从源码构建

要求：

- Windows 10/11（构建环境）；
- PowerShell 5.1 或更高版本；
- Node.js 18+（仅用于首次下载便携 MinGW-w64 工具链，如果已有工具链则不需要）；
- 可访问 GitHub Releases 或提前把工具链放到 `tools\mingw-x64` / `tools\mingw-x86`。

在项目根目录运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

脚本会：

1. 检查 `tools\mingw-x64` 和 `tools\mingw-x86`；
2. 缺失时调用 `tools/fetch_toolchains.mjs` 下载 WinLibs GCC 16.2 MSVCRT 工具链；
3. 编译资源、C++ 源码并静态链接 x64 / x86 两个 EXE 到 `dist\`；
4. 编译并运行核心解析与 TXT 导出测试；
5. 复制说明文档并生成 `dist\SHA256SUMS.txt`。

只构建一个架构：

```powershell
.\build.ps1 -Architecture x64
.\build.ps1 -Architecture x86 -SkipTests
```

如果工具链已就位，不希望联网：

```powershell
.\build.ps1 -NoFetch
```

> MinGW-w64 默认会在链接时加入自带的 `default-manifest.o`，与本项目自定义的
> `app.manifest` 冲突。`build.ps1` 会把这个文件重命名为 `default-manifest.o.disabled`，
> 这是构建脚本的正常步骤。

## 测试

`tests\test_core.cpp` 覆盖：

- WLAN Profile XML 解析：WPA2/WPA3、开放网络、企业认证、空密钥、隐藏 SSID；
- XML 实体、数字字符引用、中文、密码首尾空格；
- 权限不足和报表文本；
- UTF-8 BOM、原子写入和默认备份路径。

运行：

```powershell
.\build.ps1 -Architecture x64
```

测试失败时脚本会以非零退出码结束。

## 源码结构

```
src/
  main.cpp          Win32 GUI、布局、消息处理
  wifi_core.cpp     WLAN API 枚举、XML 解析、TXT 生成和保存
  wifi_core.h
  app.rc            图标、版本信息、快捷键
  app.manifest      通用控件 v6、Per-Monitor V2 DPI、asInvoker
  app.ico
tests/
  test_core.cpp
tools/
  fetch_toolchains.mjs
  make_icon.py
build.ps1
```

## 实现说明

- 使用 `WlanOpenHandle` / `WlanEnumInterfaces` / `WlanGetProfileList` 枚举配置。
- 通过 `WlanGetProfile(..., WLAN_PROFILE_GET_PLAINTEXT_KEY, ...)` 请求明文密钥。
- 普通权限被拒绝时，会用不带明文标志的参数重试，以便仍然显示 SSID、安全类型等
  元数据，并把密码标记为“需要管理员权限”。
- 解析 `<SSID><name>` 和 `<sharedKey><keyMaterial>`，并处理 XML 实体。
- 报表为 UTF-8 BOM + CRLF；先写 `.tmp`，`FlushFileBuffers` 后再
  `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)`，避免写到一半损坏旧文件。
- EXE 使用 `-static -static-libgcc -static-libstdc++`，链接到系统
  `msvcrt.dll`，Subsystem 版本设为 6.1，以兼容 Windows 7 SP1。

## 兼容性和限制

- 仅支持 Windows。macOS 和 Linux 不能直接运行 `.exe`。
- Windows 11 ARM64 可通过系统模拟运行 x64 版本。
- 读取明文密钥通常需要管理员权限；被组策略禁止时即使管理员也可能读不到。
- 企业 802.1X / EAP 网络通常不保存可还原的明文密码。
- 只有 Windows 曾经成功保存过配置的网络才会出现。
- 没有代码签名证书，部分电脑首次运行时可能出现 SmartScreen 提示。可选择
  “更多信息 → 仍要运行”，或自行从源码编译。

## 安全

程序不联网、不上传。自动保存的 TXT 包含明文密码，请保存在私人目录，使用后及时
删除，不要上传网盘或发送给他人。公共电脑上不建议使用。
