@echo off
rem SPDX-License-Identifier: Apache-2.0
rem @file build_host.cmd
rem @brief 在 VS x64 开发者命令行编译 DLL，可选打包 Python 上位机。
setlocal
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Run from an x64 Native Tools Command Prompt.
    exit /b 1
)
pushd "%~dp0..\..\..\..\.." || exit /b 1
set "out=build\examples\dual-usbx-winusb-serial\host"
if not exist "%out%" mkdir "%out%"
cl /nologo /O2 /EHsc /std:c++17 /utf-8 /W4 /WX /MT /LD /I"%~dp0.." "%~dp0ws.cpp" /Fo"%out%\ws.obj" /Fe"%out%\WinUsbSerial.dll" /link winusb.lib cfgmgr32.lib /IMPLIB:"%out%\WinUsbSerial.lib"
if errorlevel 1 goto failed
if /i "%~1"=="exe" (
    python -m PyInstaller --noconfirm --onefile --windowed --noupx --name WinUsbSerial --add-binary "%CD%\%out%\WinUsbSerial.dll;." --distpath "%out%" --workpath "%out%\work" --specpath "%out%" "%~dp0assistant_gui.py"
    if errorlevel 1 goto failed
)
popd
exit /b 0
:failed
popd
exit /b 1
