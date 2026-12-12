@echo off
setlocal
title STM32F407 IoT Edge Gateway - Flash

REM ============================================================
REM  Build (if needed) and flash the firmware via ST-LINK (SWD).
REM  Usage: connect the ST-LINK probe to the board, then run flash.bat
REM  Optional env:
REM    STLINK_CLI   full path to STM32_Programmer_CLI.exe or ST-LINK_CLI.exe
REM ============================================================

set "PROJ=%~dp0"
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"
cd /d "%PROJ%"

set "HEX=%PROJ%\build\IoTEdgeGateway.hex"

REM ---- build first if the hex is missing ----
if not exist "%HEX%" (
  echo [INFO] %HEX% not found, building first...
  call "%PROJ%\build.bat"
  if errorlevel 1 (
    echo [ERROR] build failed, aborting flash.
    exit /b 1
  )
)
if not exist "%HEX%" (
  echo [ERROR] %HEX% still missing after build.
  exit /b 1
)

REM ---- locate the programmer CLI ----
set "PROG="
if defined STLINK_CLI if exist "%STLINK_CLI%" set "PROG=%STLINK_CLI%"
if not defined PROG for /f "delims=" %%i in ('where STM32_Programmer_CLI 2^>nul') do if not defined PROG set "PROG=%%i"
if not defined PROG for /f "delims=" %%i in ('where ST-LINK_CLI 2^>nul') do if not defined PROG set "PROG=%%i"
if not defined PROG if exist "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe" set "PROG=C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"
if not defined PROG if exist "C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe" set "PROG=C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"
if not defined PROG if exist "C:\Program Files (x86)\STMicroelectronics\STM32 ST-LINK Utility\ST-LINK Utility\ST-LINK_CLI.exe" set "PROG=C:\Program Files (x86)\STMicroelectronics\STM32 ST-LINK Utility\ST-LINK Utility\ST-LINK_CLI.exe"
if not defined PROG (
  echo [ERROR] STM32 programmer CLI not found.
  echo         Install STM32CubeProgrammer or ST-LINK Utility,
  echo         or set the STLINK_CLI env var to the tool path.
  exit /b 1
)

echo [INFO] Programmer: %PROG%
echo [INFO] Flashing %HEX% via SWD...

REM ---- pick the right syntax for the detected tool ----
echo %PROG% | findstr /i "STM32_Programmer_CLI" >nul
if %errorlevel%==0 (
  "%PROG%" -c port=SWD mode=UR -w "%HEX%" -v -rst
) else (
  "%PROG%" -c SWD -P "%HEX%" -V -Rst
)

if errorlevel 1 (
  echo [ERROR] flash failed. Check ST-LINK connection, target power, and read protection.
  exit /b 1
)
echo.
echo ===== FLASH OK =====
exit /b 0
