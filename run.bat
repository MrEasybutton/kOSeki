@echo off
cd /d "%~dp0"
title kOSeki Agent 4'7

echo windows launcher for kOSeki
echo.
echo Where is QEMU?
echo.
echo 1) PATH
echo 2) C:\Program Files\qemu\qemu-system-x86_64.exe
echo 3) custom path...
echo.

:MENU
set /p choice="1/2/3 >> "

if "%choice%"=="1" (
    set "QEMU=qemu-system-x86_64.exe"
    goto CHECK_QEMU
)
if "%choice%"=="2" (
    set "QEMU=C:\Program Files\qemu\qemu-system-x86_64.exe"
    goto CHECK_QEMU
)
if "%choice%"=="3" (
    set /p "QEMU=Enter the path to qemu-system-x86_64.exe: "
    goto CHECK_QEMU
)

echo hoeh? retry that
goto MENU

:CHECK_QEMU
if /I "%QEMU%"=="qemu-system-x86_64.exe" (
    where qemu-system-x86_64.exe >nul 2>&1
    if errorlevel 1 goto QEMU_NOT_FOUND
) else if not exist "%QEMU%" (
    goto QEMU_NOT_FOUND
)

set IMG=fat32.img

if not exist "%IMG%" (
    echo ERROR: disk image not found: %IMG%
    pause
    exit /b 1
)

echo.
echo target: %QEMU%
echo BIBOO'S HERE TO PLAY!! :D
echo.

:ARCH_MENU
echo Choose a build to run:
echo.
echo 1) 32-bit (i386)
echo 2) 64-bit (x86_64)
echo.

set /p "arch=1/2 >> "

if "%arch%"=="1" (
    set "BASE_ISO=build\i386\out\kOSeki.iso"
    set "ISO=build\i386\out\kOSeki.iso"
    set "WHPX_ISO=build\i386\out\kOSeki-win.iso"
    goto ACCEL_MENU
)
if "%arch%"=="2" (
    set "BASE_ISO=build\x86_64\out\kOSeki.iso"
    set "ISO=build\x86_64\out\kOSeki.iso"
    set "WHPX_ISO=build\x86_64\out\kOSeki.iso"
    goto ACCEL_MENU
)

echo hoeh? retry that
goto ARCH_MENU

:QEMU_NOT_FOUND
    echo ERROR: QEMU not found at "%QEMU%"
    pause
    goto MENU


:ACCEL_MENU

echo would u like to use WHPX? (hardware acceleration)
echo WHPX is generally way faster but might fail on some systems!
echo.
echo 1) no thanks!
echo 2) yes please!!
echo.

set /p "accel=1/2 >> "

if "%accel%"=="2" (
    set "ISO=%WHPX_ISO%"
    goto CHECK_ISO
)
if "%accel%"=="1" goto CHECK_ISO

echo hoeh? retry that
goto ACCEL_MENU

:CHECK_ISO

if not exist "%ISO%" (
    echo ERROR: ISO file not found: %ISO%
    pause
    exit /b 1
)

if "%accel%"=="2" goto RUN_WHPX

goto RUN_NORMAL


:RUN_NORMAL
echo.
echo launching QEMU...
echo ISO: %ISO%
echo.

"%QEMU%" ^
    -accel tcg ^
    -boot d ^
    -cdrom "%ISO%" ^
    -drive file="%IMG%",format=raw,if=ide ^
    -m 64 ^
    -netdev user,id=u1,hostfwd=udp::1234-:1234 ^
    -device e1000,netdev=u1 ^
    -audiodev dsound,id=snd0,out.frequency=44100 ^
    -device AC97,audiodev=snd0

goto DONE


:RUN_WHPX

echo.
echo launching QEMU... (WHPX will be used)
echo ISO: %ISO%
echo.

"%QEMU%" ^
    -accel whpx,kernel-irqchip=off ^
    -boot d ^
    -cdrom "%ISO%" ^
    -drive file="%IMG%",format=raw,if=ide ^
    -m 64 ^
    -netdev user,id=u1,hostfwd=udp::1234-:1234 ^
    -device e1000,netdev=u1 ^
    -audiodev dsound,id=snd0,out.frequency=44100 ^
    -device AC97,audiodev=snd0

if errorlevel 1 goto WHPX_FAILED

goto DONE


:WHPX_FAILED
echo.
echo exited with an error while using WHPX...
set /p "retry=do you want to retry with slower TCG? (Y/N) "
if /I "%retry%"=="Y" (
    set "ISO=%BASE_ISO%"
    goto RUN_NORMAL
)
goto DONE


:DONE
echo.
echo 4'7 out...
pause
exit /b