@echo off
rem SPDX-License-Identifier: GPL-3.0-only
rem build.bat -- builds MiniWin from a Windows prompt. MiniWin is built with a Unix tool chain (bash, gcc -m32, GNU ld, nasm, cargo), so this file runs
rem ./build.sh inside WSL, in the folder build.bat is in, and hands back its exit code. There is no second copy of the build here to fall out of date.
rem No parenthesised blocks on purpose: a folder called "MiniWin-main (1)" would end them early.
setlocal
set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=all"
set "BASE=./build.sh && tools/install_all.sh"
if /i "%TARGET%"=="all"     set "CMD=%BASE%" & goto run
if /i "%TARGET%"=="x86_64"  set "CMD=%BASE% && BUILD=build-x86_64 tools/build_x86_64.sh" & goto run
if /i "%TARGET%"=="aarch64" set "CMD=%BASE% && BUILD=build-aarch64 tools/build_aarch64.sh" & goto run
if /i "%TARGET%"=="run"     set "CMD=qemu-system-i386 -drive file=build/os-image.img,format=raw" & goto run
if /i "%TARGET%"=="setup"   set "CMD=tools/ci/setup.sh" & goto run
if /i "%TARGET%"=="clean"   set "CMD=rm -rf build build-x86_64 build-aarch64 target" & goto run
if /i "%TARGET%"=="help"    goto usage
echo build.bat: unknown target "%TARGET%"
call :usage
exit /b 2

:run
where wsl.exe >nul 2>nul
if not "%ERRORLEVEL%"=="0" goto nowsl
set "WSL=wsl.exe"
if defined MW_WSL_DISTRO set "WSL=wsl.exe -d %MW_WSL_DISTRO%"
pushd "%~dp0"
if not "%ERRORLEVEL%"=="0" goto nodir
%WSL% -e bash -lc "test -f build.sh"
if not "%ERRORLEVEL%"=="0" goto nobash
%WSL% -e bash -lc "%CMD%"
set "RC=%ERRORLEVEL%"
popd
if not "%RC%"=="0" echo build.bat: "%TARGET%" FAILED with exit code %RC%
if "%RC%"=="0" echo build.bat: "%TARGET%" done
exit /b %RC%

:usage
echo usage: build.bat [all ^| x86_64 ^| aarch64 ^| run ^| setup ^| clean ^| help]
echo   all      the 32-bit images in build\ (default)
echo   x86_64   also the 64-bit UEFI disk in build-x86_64\
echo   aarch64  also the AArch64 UEFI disk in build-aarch64\
echo   run      boot build\os-image.img in the QEMU of WSL
echo   setup    install every tool in WSL (Ubuntu; asks for your sudo password)
echo   clean    delete the build folders
echo Set MW_WSL_DISTRO to use a WSL distribution other than the default one.
exit /b 0

:nowsl
echo build.bat: WSL is not installed. In an administrator prompt run:  wsl --install -d Ubuntu
echo then restart, open Ubuntu once, and run:  build.bat setup
exit /b 1

:nodir
echo build.bat: cannot enter "%~dp0"
exit /b 1

:nobash
popd
echo build.bat: WSL started but cannot run bash in this folder. Use an Ubuntu distribution (set MW_WSL_DISTRO=Ubuntu)
echo and keep the source on a local drive, not on a network share.
exit /b 1
