@echo off
setlocal enabledelayedexpansion
title STM32F407 IoT Edge Gateway - Build

REM ============================================================
REM  STM32F407 IoT Edge Gateway command-line build script
REM  Auto-locates arm-none-eabi-gcc, outputs to build\
REM  Usage: double-click, or run "build.bat" in a terminal.
REM  Optional env:
REM    GCC_PATH   toolchain bin folder containing arm-none-eabi-gcc.exe
REM ============================================================

set "PROJ=%~dp0"
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"
cd /d "%PROJ%"

set "OBJDIR=%PROJ%\build\obj"
set "OUTDIR=%PROJ%\build"
set "RSP=%OUTDIR%\objs.rsp"
set "BUILD_ERROR="

if exist "%PROJ%\build" rmdir /s /q "%PROJ%\build"
mkdir "%OBJDIR%" 2>nul

echo ============================================================
echo  STM32F407 IoT Edge Gateway - Build
echo ============================================================

REM ---- locate arm-none-eabi-gcc ----
set "GCC="
if defined GCC_PATH if exist "%GCC_PATH%\arm-none-eabi-gcc.exe" set "GCC=%GCC_PATH%\arm-none-eabi-gcc.exe"
if not defined GCC for /f "delims=" %%i in ('where arm-none-eabi-gcc 2^>nul') do if not defined GCC set "GCC=%%i"
if not defined GCC call :scan_roots
if not defined GCC (
  echo [ERROR] arm-none-eabi-gcc.exe not found.
  echo         Set GCC_PATH to the toolchain bin folder, or install STM32CubeIDE.
  exit /b 1
)
for %%F in ("%GCC%") do set "GCCDIR=%%~dpF"
set "OBJCOPY=%GCCDIR%arm-none-eabi-objcopy.exe"
set "SIZE=%GCCDIR%arm-none-eabi-size.exe"
echo [INFO] GCC : %GCC%

REM ---- compile flags ----
set "CPU=-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard"
set "DEFS=-DUSE_HAL_DRIVER -DSTM32F407xx -DLV_CONF_INCLUDE_SIMPLE"
set "INC=-I%PROJ%\Core\Inc -I%PROJ%\BSP -I%PROJ%\BSP\System -I%PROJ%\BSP\Sensors -I%PROJ%\BSP\Display -I%PROJ%\BSP\Storage"
set "INC=%INC% -I%PROJ%\App -I%PROJ%\App\Core -I%PROJ%\App\Config -I%PROJ%\App\Cloud -I%PROJ%\App\Network -I%PROJ%\App\Network\Ethernet -I%PROJ%\App\Storage -I%PROJ%\App\Ota -I%PROJ%\App\Gui"
set "INC=%INC% -I%PROJ%\App\Device -I%PROJ%\App\Diagnostics -I%PROJ%\App\Health -I%PROJ%\App\Input -I%PROJ%\App\Sensor -I%PROJ%\App\Time"
set "INC=%INC% -I%PROJ%\Drivers\STM32F4xx_HAL_Driver\Inc -I%PROJ%\Drivers\STM32F4xx_HAL_Driver\Inc\Legacy -I%PROJ%\Drivers\CMSIS\Device\ST\STM32F4xx\Include -I%PROJ%\Drivers\CMSIS\Include -I%PROJ%\FreeRTOS\Inc -I%PROJ%\ThirdParty\LVGL -I%PROJ%\ThirdParty\cJSON -I%PROJ%\LWIP\App -I%PROJ%\LWIP\Target -I%PROJ%\Middlewares\Third_Party\LwIP\src\include -I%PROJ%\Middlewares\Third_Party\LwIP\system -I%PROJ%\Drivers\BSP\Components\lan8742"
set "CFLAGS=%CPU% %DEFS% %INC% -Og -Wall -fdata-sections -ffunction-sections -g3 -fmacro-prefix-map=%PROJ%=."

REM ---- collect and compile sources ----
set /a idx=0
call :add_dir "%PROJ%\BSP" 1
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\App" 1
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\Core\Src" 0
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\Drivers" 1
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\FreeRTOS\Src" 0
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\ThirdParty\LVGL\src" 1
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\ThirdParty\LVGL" 0
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\ThirdParty\cJSON" 0
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\LWIP" 1
if defined BUILD_ERROR goto :fail
call :add_dir "%PROJ%\Middlewares\Third_Party\LwIP\src" 1
if defined BUILD_ERROR goto :fail

REM ---- assemble startup ----
"%GCC%" %CFLAGS% -x assembler-with-cpp -c "%PROJ%\Core\Startup\startup_stm32f407zgtx.s" -o "%OBJDIR%\startup.o"
if errorlevel 1 (
  echo [ERROR] assemble failed: startup_stm32f407zgtx.s
  goto :fail
)
echo "%OBJDIR:\=/%/startup.o">>"%RSP%"

REM ---- link ----
"%GCC%" %CFLAGS% @"%RSP%" -T "%PROJ%\STM32F407ZGTX_FLASH.ld" -Wl,-Map="%OUTDIR%\IoTEdgeGateway.map" -Wl,--gc-sections -specs=nano.specs -specs=nosys.specs -lm -o "%OUTDIR%\IoTEdgeGateway.elf"
if errorlevel 1 (
  echo [ERROR] link failed
  goto :fail
)

REM ---- produce hex / bin ----
"%OBJCOPY%" -O ihex "%OUTDIR%\IoTEdgeGateway.elf" "%OUTDIR%\IoTEdgeGateway.hex"
if errorlevel 1 ( echo [ERROR] objcopy hex failed & goto :fail )
"%OBJCOPY%" -O binary "%OUTDIR%\IoTEdgeGateway.elf" "%OUTDIR%\IoTEdgeGateway.bin"
if errorlevel 1 ( echo [ERROR] objcopy bin failed & goto :fail )

echo.
echo ===== BUILD OK =====
"%SIZE%" "%OUTDIR%\IoTEdgeGateway.elf"
echo.
echo Output: %OUTDIR%\IoTEdgeGateway.hex
exit /b 0

REM ============================================================
:add_dir
set "BASE=%~1"
set "RECURSE=%~2"
if not exist "%BASE%" exit /b 0
if "%RECURSE%"=="1" (
  for /r "%BASE%" %%F in (*.c) do call :compile "%%F"
) else (
  for %%F in ("%BASE%\*.c") do call :compile "%%F"
)
exit /b 0

:compile
if defined BUILD_ERROR exit /b 0
set /a idx+=1
set "OBJFILE=%OBJDIR%\f!idx!.o"
"%GCC%" %CFLAGS% -c %1 -o "!OBJFILE!"
if errorlevel 1 (
  echo [ERROR] compile failed: %~1
  set "BUILD_ERROR=1"
  exit /b 0
)
echo "!OBJFILE:\=/!">>"%RSP%"
exit /b 0
REM ============================================================

:fail
echo.
echo ===== BUILD FAILED =====
exit /b 1

REM ---- scan common STM32CubeIDE install roots for the toolchain ----
:scan_roots
for %%R in ("C:\ST" "%LOCALAPPDATA%" "C:\Program Files\STMicroelectronics\STM32Cube" "D:\File") do (
  if exist "%%~R" for /d %%D in ("%%~R\STM32CubeIDE*") do (
    pushd "%%~D"
    for /r %%F in (arm-none-eabi-gcc.exe) do (
      if exist "%%F" if not defined GCC set "GCC=%%F"
    )
    popd
  )
)
exit /b 0
