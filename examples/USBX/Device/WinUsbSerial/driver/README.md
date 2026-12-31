<!-- SPDX-License-Identifier: Apache-2.0
     @file README.md
     @brief WinUsbSerial 七路 Windows 虚拟串口的构建、安装、使用和恢复。 -->

# WinUsbSerial 七路虚拟串口

一根 P2 数据线可以在 Windows 上打开七个 COM 口。设备管理器显示 `WinUsbSerial CH1 (COM12)` 这样的名称。**按 CH 号认通道，按括号里的 COM 号打开串口。** 七路可以同时收发，DTR 只控制本路回显。

[同一份固件](../README.md#编译和烧录)默认使用系统 WinUSB，适用于[配套调试助手和 DLL](../host/README.md)。安装这里的 KMDF 驱动后，普通串口软件就能直接打开 COM 口。两种驱动共用一个 USB 接口，要切回调试助手，请先[恢复系统驱动](#恢复系统驱动)。

- 已有驱动包，先[核对设备](#核对设备)，本地签名包还要[准备测试机](#准备测试机)，再[安装或升级](#安装或升级)。
- 只有源码，按[构建驱动包](#构建驱动包)生成父驱动和串口驱动。
- 已经能看到七个 COM 口，直接[用串口助手验证回显](#用串口助手验证回显)。

## 核对设备

目标系统为 Windows 11 x64，内部版本 26100（24H2）及以上，使用 KMDF 1.33。当前工程供开发测试，未提供正式发布签名。

1. 按[编译和烧录](../README.md#编译和烧录)写入 WinUsbSerial 固件。P2 和 P3 共用引脚，停止调试并断开板端 P3 后再接 P2。按下 RESET，约 5 秒后启动高速 USB。
2. 一次只接一块使用此序列号的板子。退出调试助手、串口软件及占用设备的脚本。
3. 在 PowerShell 查询设备，记下安装前的服务名和驱动包。首次使用通常是 `WINUSB` 和 `winusb.inf`。

```powershell
$id = 'USB\VID_1A86&PID_FE65\WCHSER0701'
Get-PnpDevice -PresentOnly -InstanceId $id | Format-List Status, FriendlyName, Service, InstanceId
pnputil /enum-devices /instanceid $id /drivers
```

[Ws7Bus.inf](Ws7Bus.inf) 按 `USB\VID_1A86&PID_FE65` 匹配。父驱动启动时还会检查序列号 `WCHSER0701`、厂商接口 0、七对批量端点、512 字节最大包长和[协议版本](../ws_protocol.h)。全速连接、其他回显固件或协议不匹配都会导致启动失败。

## 构建驱动包

准备 Visual Studio 的 MSVC x64 C++ 工具和 .NET 10 SDK。在 **x64 Native Tools Command Prompt** 中进入仓库根目录，运行 `powershell.exe -NoProfile`。下列构建命令都在这个窗口执行。

```powershell
$build = '.\examples\USBX\Device\WinUsbSerial\driver\build.ps1'
$out = '.\build\examples\dual-usbx-winusb-serial\kmdf'
& $build -Analyze
```

[build.ps1](build.ps1) 独立于固件构建。缺少工具时，脚本从微软 NuGet 源还原 [Kits.csproj](Kits.csproj) 锁定的 WDK 和 SDK。包缓存优先使用 `NUGET_PACKAGES`，默认在 `%USERPROFILE%\.nuget\packages`。`-Analyze` 额外运行 MSVC 静态分析。脚本还会检查 INF，并调用 Inf2Cat 生成目录文件。

默认构建不签名，适合检查编译。要在测试机加载本地构建的驱动，需要给 SYS 和 CAT 签名。已有专用代码签名证书时，在当前用户的“个人”证书库中选取带私钥的证书，用 `$cert = Get-Item 'Cert:\CurrentUser\My\实际指纹'` 取出。没有证书时，可在构建机[创建一张临时证书](https://learn.microsoft.com/en-us/powershell/module/pki/new-selfsignedcertificate)。

```powershell
$options = @{
    Type              = 'CodeSigningCert'
    Subject           = 'CN=WinUsbSerial Local Test'
    CertStoreLocation = 'Cert:\CurrentUser\My'
    KeyExportPolicy   = 'NonExportable'
    HashAlgorithm     = 'SHA256'
    NotAfter          = (Get-Date).AddDays(14)
}
$cert = New-SelfSignedCertificate @options
```

用证书指纹签名，单独导出公钥证书。记下构建机显示的指纹，留给测试机核对。

```powershell
& $build -TestCert $cert.Thumbprint -Analyze
Export-Certificate -Cert $cert -FilePath "$out\Ws7Test.cer" | Out-Null
$cert | Format-List Subject, Thumbprint, NotAfter
```

构建结果在 `build\examples\dual-usbx-winusb-serial\kmdf`。重新构建会覆盖同名文件。脚本先签 SYS，再生成并签署 CAT。签名后改动 SYS 或 INF 需要重新打包和签名。

| 输出 | 用途 |
| --- | --- |
| `Ws7Bus\` 下的 `Ws7Bus.inf`、`Ws7Bus.sys`、`Ws7Bus.cat` | USB 父设备，管理七对端点 |
| `Ws7Port\` 下的 `Ws7Port.inf`、`Ws7Port.sys`、`Ws7Port.cat` | 七个子设备共用的串口驱动 |
| `Ws7Test.cer` | 上一步单独导出的公钥证书。只随本地测试包使用 |
| `obj\` | 中间文件和 PDB 符号，安装时无需复制 |

把两个驱动目录完整复制到测试机的同一目录下。使用上面的自签名包时，把 `Ws7Test.cer` 放在两个目录旁边。不要分发私钥。构建脚本不会安装驱动、添加证书信任或更改启动设置。

## 准备测试机

本节只适用于上面生成的自签名测试包。**测试签名会放宽系统对内核驱动签名的限制，导入本机证书会影响所有用户。** 仅在允许这样配置的测试机上操作。保留安全启动、内存完整性和磁盘保护的现有设置。如果系统策略阻止加载，请使用符合策略的签名包或另一台测试机。

1. 在管理员 PowerShell 运行 `bcdedit /enum "{current}"`，记下 `testsigning` 原来是缺省、关闭还是开启。需要临时开启时，按微软的[测试签名说明](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/the-testsigning-boot-configuration-option)执行 `bcdedit /set "{current}" testsigning on`。命令成功后保存工作并重启。
2. 重启后重新打开管理员 PowerShell，进入能同时看到 `Ws7Bus`、`Ws7Port` 和 `Ws7Test.cer` 的目录。核对公钥证书指纹和有效期。指纹应与构建机另行提供的值一致。

```powershell
$cert = Get-PfxCertificate -FilePath .\Ws7Test.cer
$cert | Format-List Subject, Thumbprint, NotBefore, NotAfter
$thumb = $cert.Thumbprint
Test-Path "Cert:\LocalMachine\Root\$thumb"
Test-Path "Cert:\LocalMachine\TrustedPublisher\$thumb"
```

3. 记下两个查询结果。确认来源和指纹后，按[微软的证书安装说明](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/installing-a-test-certificate-on-a-test-computer)只向返回 `False` 的证书库导入这张证书。测试结束时只撤销本次新增的信任。

```powershell
foreach ($store in 'Cert:\LocalMachine\Root', 'Cert:\LocalMachine\TrustedPublisher') {
    if (-not (Test-Path -LiteralPath "$store\$thumb")) {
        Import-Certificate -FilePath .\Ws7Test.cer -CertStoreLocation $store
    }
}
```

4. 核对两个 SYS 和两个 CAT 的签名。四项都应为 `Valid`，签名者指纹都应与上面记录的一致。若有缺失或不符，先停止安装，检查包来源、证书和构建结果。

```powershell
$files = '.\Ws7Bus\Ws7Bus.sys', '.\Ws7Bus\Ws7Bus.cat', '.\Ws7Port\Ws7Port.sys', '.\Ws7Port\Ws7Port.cat'
Get-AuthenticodeSignature -FilePath $files |
    Format-List Path, Status, @{Label='Thumbprint'; Expression={$_.SignerCertificate.Thumbprint}}
```

## 安装或升级

在管理员 PowerShell 中进入驱动包所在目录。先让 Windows 识别子设备包，再切换父驱动，最后更新已有的串口实例。每步成功后再继续，记下 [PnPUtil](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/pnputil-command-syntax) 给两个包分配的发布名称 `oem数字.inf`。

```powershell
pnputil /add-driver .\Ws7Port\Ws7Port.inf
pnputil /add-driver .\Ws7Bus\Ws7Bus.inf /install
pnputil /add-driver .\Ws7Port\Ws7Port.inf /install
```

从旧版升级时，两个包要一起更新。父驱动上报 `WchWs7\Channel1` 到 `WchWs7\Channel7`，子驱动按各自的硬件 ID 匹配端口名称。只更新其中一个，可能仍显示旧的 `WinUsbSerial Port`。

### 查看通道和 COM 号

```powershell
$id = 'USB\VID_1A86&PID_FE65\WCHSER0701'
Get-PnpDevice -PresentOnly -InstanceId $id | Format-List Status, FriendlyName, Service
$ports = @(Get-PnpDevice -PresentOnly -Class Ports |
    Where-Object InstanceId -Like 'WCHWS7\CHANNEL\*' |
    Sort-Object InstanceId)
$ports | Format-Table Status, FriendlyName, Service, InstanceId -AutoSize -Wrap
$ports.Count
```

父设备服务应为 `Ws7Bus`。下方应列出七个状态为 `OK`、服务为 `Ws7Port` 的端口。实例路径末尾的 `CH01` 到 `CH07` 对应 CH1 到 CH7。COM 号由 Windows 分配，可能不连续，不能用第一个 COM 号推算其他六个。

如果只看见 WinUSB 设备，运行 `pnputil /enum-devices /instanceid $id /drivers` 查看实际绑定和候选包。`/install` 不会强制选用排名较低的驱动。父设备报错时，先核对固件、高速连接、签名和设备管理器错误代码，再查 `%windir%\inf\setupapi.dev.log`。父设备正常但缺少端口时，核对 `Ws7Port.inf` 版本和子设备硬件 ID。

## 用串口助手验证回显

1. 打开 CH1 和 CH2 对应的 COM 口。两边都选 115200、8N1，关闭流控、本地回显和自动追加换行，收发切到十六进制。有些软件打开串口时会自动勾选 DTR，打开后再确认一次。
2. CH1 勾选 DTR，发送 `00 41 0D FF`。CH2 取消 DTR，发送 `55 AA`。CH1 应只收到自己的四个字节，CH2 的接收计数应不变。
3. 交换两路 DTR，再分别发送 `11 22` 和 `33 44`。这次只有 CH2 收到 `33 44`。重新打开 DTR 不会补发之前丢弃的内容。切换 RTS 不改变回显。

### 用 Python 收发

使用 Python 3.8 或更高版本，装好 pySerial（`python -m pip install pyserial`），退出占用这个端口的串口助手。把 `COM12` 换成[实际查到的端口](#查看通道和-com-号)。下面在打开前就指定 DTR 状态，先检查关闭回显时能否保持静默，再检查二进制数据是否原样返回。

```python
import serial

port = serial.Serial(baudrate=115200, timeout=0.5, write_timeout=1)
port.port = "COM12"
port.dtr = False
port.rts = False
port.open()
try:
    port.write(b"\x55\xaa")
    if port.read(1):
        raise RuntimeError("DTR 关闭时仍收到数据")

    port.dtr = True
    payload = bytes.fromhex("00 11 13 41 0D FF")
    port.write(payload)
    reply = port.read(len(payload))
    if reply != payload:
        raise RuntimeError(f"回显不符，收到 {reply.hex(' ')}")
    print(reply.hex(" "))
finally:
    port.close()
```

预期输出为 `00 11 13 41 0d ff`。若只有发送计数，检查本路 DTR。若收到两份数据，先关闭软件的本地回显。遇到占用提示时，检查其他程序是否打开了同一个 COM 口。

## 应用接入

### 读写与控制线

- 每路独占打开，同一个句柄可以并行读写。数据是[原始字节流](../README.md#端点和字节流)，不附加通道号。一次写可以分多次读回，多次写也可能合并。应用需按长度或分隔符组帧，并处理超时和短读。
- 打开时驱动默认 115200、8N1，DTR 和 RTS 均低。应用可更改波特率、数据位、校验和停止位。固件记录这些参数，USB 传输不按波特率限速。驱动不支持硬件握手、XON/XOFF、空字节过滤和错误字符替换，请关闭这些选项。
- DTR 为低时，固件接收并丢弃本路数据。DTR 翻转会取消本路未完成的写、清空未交付的接收缓存。已读到部分字节的读请求提前返回，尚未读到数据的请求继续按原超时等待。需要保留数据时，等写完成并收齐回显后再翻转。
- 连续大块回显时，一边写一边读。主机接收环剩余空间不足一个 USB 请求时，驱动会停止预读。板端缓冲也填满后，继续写可能阻塞或超时。七路共享总线带宽，每路有自己的缓冲和工作线程。

### 状态和错误处理

| 接口 | 当前行为和用法 |
| --- | --- |
| `SetCommTimeouts` | 读支持立即返回、等待首字节、总超时和字节间隔超时。写支持总超时。超时从工作线程取到该笔请求时开始计算 |
| `WaitCommEvent` | 每路最多挂起一次等待。可产生 `EV_RXCHAR`、`EV_RXFLAG`、`EV_RX80FULL`、`EV_TXEMPTY` 和 `EV_ERR`。没有物理调制解调器信号，不要只等待 CTS、DSR 等信号变化 |
| [`COMSTAT.cbOutQue`](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-comstat) | 本路排队的写入字节数加上当前写请求尚未完成的字节数。USB 每完成一块就扣除实际长度，取消、失败或超时会扣除剩余部分。总数超过 32 位时返回 `0xFFFFFFFF` |
| [`DCB.fAbortOnError`](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-dcb) | 默认为 `FALSE`。设为 `TRUE` 后，通信错误会中止本路正在处理和排队的读写，确认错误前新读写也会失败。其他六路继续工作 |
| `SetupComm` | 接受建议值，接收环仍固定为每路 256 KiB。调整方法见[缓冲配置](#缓冲配置) |

例如当前请求还剩 4 KiB，另有两笔各 8 KiB 的写正在排队，`cbOutQue` 应为 20 KiB。取消其中一笔并等取消完成，若传输没有继续推进，读数应降为 12 KiB。零值只表示当前没有待发送的字节。应用仍要逐笔检查完成状态和长度，验证回显时还要等收齐返回数据。

### 通信出错后怎样恢复

1. 通过 `SetCommState` 设置 `fAbortOnError`。需要事件通知时，在 `SetCommMask` 中加入 `EV_ERR`。本驱动将 USB 批量收发故障和异常短写映射为 `CE_FRAME`，便于串口软件识别。正常的串口超时和应用主动取消不触发错误中止。
2. 收到 `EV_ERR` 或读写异常时，调用 [`ClearCommError`](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-clearcommerror) 取得错误标志和队列状态。成功后本次错误标志清零，驱动恢复已停止的收发线程。即使只关心 `cbOutQue`，这次查询也会确认错误，记得检查返回的错误标志。
3. 开启 `fAbortOnError` 时，切换 DTR 或调用 `PurgeComm` 都不能代替错误确认。关闭该选项时，故障不会中止另一方向的请求。若 USB 预读因故障退出，`ClearCommError` 会重新启动预读。

驱动不会自动重发失败的写。部分数据可能已经到达板端，应用应按协议确认后再决定是否重发。设备复位或掉线时，结束旧的异步请求并关闭句柄，等端口重新出现后按 CH 号重新打开，重新设置 DTR。

### 清缓存与取消请求

[PurgeComm](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-purgecomm) 只作用于指定的 COM 口。根据需要组合标志。

| 标志 | 当前行为 |
| --- | --- |
| `PURGE_RXCLEAR` | 清空驱动的接收环。保留等待中的读，已经在 USB 上传输的数据仍可能到达 |
| `PURGE_TXCLEAR` | 没有额外的发送缓存。单独指定时，已提交的写继续执行 |
| `PURGE_RXABORT` | 取消未完成的读 |
| `PURGE_TXABORT` | 取消未完成的写。已经送到板端的字节无法撤回 |

同时指定两个 CLEAR 会通知固件清空本路旧数据并退出定长测速。此时若仍有写未完成，且没有指定 `PURGE_TXABORT`，请求会失败。要彻底清空本路并撤销所有读写，组合使用四个标志。异步请求结束后再复用其缓冲区。

### 查询通道和切换测速模式

普通串口助手无需调用扩展接口。Win32 程序依次包含 `windows.h`、`winioctl.h` 和 [wscom.h](wscom.h)。用 `CreateFileW` 打开 `\\.\COM12` 这样的设备路径，再在该句柄上调用 `DeviceIoControl`。

| 控制码 | 句柄权限 | 参数 |
| --- | --- | --- |
| `IOCTL_WS_GET_CHANNEL` | 读 | 无输入，输出一个 `ULONG`，值为 1～7 |
| `IOCTL_WS_SET_BENCH` | 读写 | 输入一个 `ULONG`，1 进入定长测速，0 切回普通字节流。两种操作都要求 DTR 为高 |

先结束普通读写，再置 DTR 并切换模式。切换会取消本路未完成的读写。测速时在同一句柄上按 [USB1 帧格式](../../../Performance/ThroughputBench/README.md#计时和帧格式)收发。原 `speed.py` 只查找专用测速设备，无法直接打开这里的七路 COM 口。

翻转 DTR、同时清空收发缓存或关闭端口都会退出测速。端口重新上电时，驱动按普通字节流重新打开已占用的通道，需要测速时重新发起切换。

## 恢复系统驱动

1. 关闭所有串口软件。用 `pnputil /enum-drivers` 核对安装时记录的发布名称、原始 INF 名、版本和提供程序 `wch-threadx`。以下命令中的 `oemBUS.inf` 和 `oemPORT.inf` 是占位符，替换为本机实际名称。只卸载本次装入的包，保留系统的 `winusb.inf`。
2. 在管理员 PowerShell 先卸载父包，再卸载子包。升级过多个版本时，检查是否还绑定了旧版。若 Windows 提示需要重启，按提示操作。

```powershell
pnputil /delete-driver oemBUS.inf /uninstall
pnputil /delete-driver oemPORT.inf /uninstall
pnputil /scan-devices
```

3. 按[核对设备](#核对设备)重新查询。原来使用系统驱动的设备应恢复为 `WINUSB`，七个在线的 `Ws7Port` 端口应消失。此时可以重新打开 WinUSB 调试助手。
4. 使用自签名包时，打开 `certlm.msc`，按指纹在“受信任的根证书颁发机构”和“受信任的发布者”中逐一核对，只移除本次新导入的证书。构建机上已经不再使用的临时签名证书可在 `certmgr.msc` 的“个人”中按指纹清理。
5. 将 `testsigning` 恢复到安装前的状态。原来缺省用 `bcdedit /deletevalue "{current}" testsigning`，原来显式关闭用 `bcdedit /set "{current}" testsigning off`，原来开启则保持不变。修改启动项后保存工作并重启，再用 `bcdedit /enum "{current}"` 核对。

## 源码入口

| 文件 | 职责 |
| --- | --- |
| [bus.c](bus.c)、[Ws7Bus.inf](Ws7Bus.inf) | 校验 USB 设备，枚举七个子设备。EP0 控制请求串行执行，批量传输各用本路的 IN 和 OUT |
| [transport.h](transport.h) | 父子驱动共用的内核接口、版本和 USB 请求上限 |
| [port.c](port.c)、[Ws7Port.inf](Ws7Port.inf) | 发布 COM 名称，管理打开、关闭、上下电和请求分流 |
| [port.h](port.h)、[stream.c](stream.c) | 每路的队列、预读线程、读写线程、接收环、取消和超时 |
| [serial.c](serial.c)、[wscom.h](wscom.h) | 串口控制、事件、线路参数和应用可选的扩展接口 |

### 缓冲配置

| 宏 | 默认值 | 修改时注意 |
| --- | --- | --- |
| [`WS_CHUNK`](transport.h) | 64 KiB | 每次 USB 请求的上限。每路的 IN 和 OUT 各分配一块缓冲。使用非零的 512 字节整数倍，两个驱动保持相同配置 |
| [`WS_RING`](port.h) | `4 × WS_CHUNK` | 每路接收环大小，至少容纳一个 `WS_CHUNK`。仅增加接收余量时改这个倍数 |

每路预分配 `WS_RING + 2 × WS_CHUNK` 字节的非分页缓冲，默认 384 KiB，七路合计 2,688 KiB，另有线程和请求对象开销。修改宏后重新构建、签名并更新两个驱动包。板端缓冲另见[端点和字节流](../README.md#端点和字节流)。
