# SPDX-License-Identifier: Apache-2.0
# @file build.ps1
# @brief 在 VS x64 开发者命令行构建 KMDF 父驱动与串口驱动，不安装驱动或修改启动策略。
[CmdletBinding()]
param([string]$TestCert = '', [switch]$Analyze)
$ErrorActionPreference = 'Stop'
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') { throw 'Use the x64 Native Tools command prompt.' }
$dest = [IO.Path]::GetFullPath("$PSScriptRoot\..\..\..\..\..\build\examples\dual-usbx-winusb-serial\kmdf")
$packages = $env:NUGET_PACKAGES
if (!$packages) { $packages = "$env:USERPROFILE\.nuget\packages" }
$wdk = "$packages\microsoft.windows.wdk.x64\10.0.28000.3231\c"
$sdk = "$packages\microsoft.windows.sdk.cpp\10.0.28000.1721\c"
$kit = '10.0.28000.0'
$kmdf = '1.33'
$sign = "$sdk\bin\$kit\x64\signtool.exe"
$cat = "$wdk\bin\$kit\x86\Inf2Cat.exe"
$verify = "$wdk\tools\$kit\x64\InfVerif.exe"
if ($TestCert -and $TestCert -notmatch '^[a-fA-F0-9]{40}$') { throw 'Use a certificate thumbprint.' }

function Invoke-Checked([string]$Tool, [string[]]$Options) {
    & $Tool @Options
    if ($LASTEXITCODE) { throw "$Tool failed ($LASTEXITCODE)." }
}

New-Item -ItemType Directory -Force -Path "$dest\obj" | Out-Null
if (!(Test-Path -LiteralPath $cat) -or !(Test-Path -LiteralPath $sign)) {
    Invoke-Checked dotnet @('restore', "$PSScriptRoot\Kits.csproj", '--packages', $packages,
        '--source', 'https://api.nuget.org/v3/index.json', "-p:BaseIntermediateOutputPath=$dest\obj\restore/")
}
$cc = @('/nologo', '/c', '/utf-8', '/TC', '/std:c17', '/O2', '/W4', '/WX', '/Zl',
    '/kernel', '/GS', '/guard:cf', '/Zi', '/Zp8', '/Gz', '/D_AMD64_', '/DAMD64',
    '/D_WIN64', '/D_WIN32_WINNT=0x0A00', '/DNTDDI_VERSION=0x0A00000C',
    '/DKMDF_VERSION_MAJOR=1', '/DKMDF_VERSION_MINOR=33',
    "/external:I$wdk\Include\$kit\km", "/external:I$wdk\Include\$kit\km\crt",
    "/external:I$wdk\Include\wdf\kmdf\$kmdf", "/external:I$sdk\Include\$kit\shared",
    '/external:W0', "/Fd$dest\obj\Ws7.pdb")
if ($Analyze) { $cc += @('/analyze', '/analyze:external-') }
$linker = @('/nologo', '/driver', '/machine:x64', '/subsystem:native,10.00', '/kernel',
    '/entry:FxDriverEntry', '/nodefaultlib', '/nxcompat', '/dynamicbase', '/guard:cf',
    '/integritycheck', '/opt:ref', '/opt:icf', '/debug:full', '/incremental:no', '/WX',
    "/libpath:$wdk\Lib\$kit\km\x64", "/libpath:$wdk\Lib\wdf\kmdf\x64\$kmdf",
    'wdfdriverentry.lib', 'wdfldr.lib', 'ntoskrnl.lib', 'hal.lib', 'BufferOverflowK.lib',
    'wmilib.lib', 'usbd.lib')
function Build-Package([string]$Name, [string[]]$Sources) {
    $folder = "$dest\$Name"
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $objects = foreach ($file in $Sources) { "$dest\obj\$file.obj" }
    foreach ($file in $Sources) {
        Invoke-Checked cl.exe ($cc + @("/Fo$dest\obj\$file.obj", "$PSScriptRoot\$file.c"))
    }
    Invoke-Checked link.exe ($linker + $objects + @("/out:$folder\$Name.sys", "/pdb:$dest\obj\$Name.pdb"))
    # 仓库保存 UTF-8，提交给 SetupAPI 的 INF 使用带 BOM 的 UTF-16LE 和 CRLF。

    $lines = [IO.File]::ReadAllLines("$PSScriptRoot\$Name.inf", [Text.Encoding]::UTF8)
    [IO.File]::WriteAllLines("$folder\$Name.inf", $lines, [Text.Encoding]::Unicode)
    Invoke-Checked $verify @('/w', "$folder\$Name.inf")
    if ($TestCert) {
        Invoke-Checked $sign @('sign','/fd','SHA256','/sha1',$TestCert,"$folder\$Name.sys")
    }
    Invoke-Checked $cat @("/driver:$folder", '/os:10_GE_X64')
    if ($TestCert) {
        Invoke-Checked $sign @('sign','/fd','SHA256','/sha1',$TestCert,"$folder\$Name.cat")
    }
}
Build-Package 'Ws7Bus' @('bus')
Build-Package 'Ws7Port' @('port','stream','serial')
Write-Output $dest
