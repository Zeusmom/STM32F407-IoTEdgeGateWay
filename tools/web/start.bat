@echo off
REM ******************************************************************************
REM * @file    start.bat
REM * @brief   启动本地消息服务器和调试网页  *
REM *
REM *  - 先尝试停止同名系统服务，再检查本机 1883 端口是否已有监听。  *
REM *  - 网页服务在当前窗口运行，独立启动的消息服务器需另行关闭。  *
REM ******************************************************************************
setlocal
set "MOSQ_DIR=D:\File\Mosquitto"
cd /d "%~dp0"

if not exist "%MOSQ_DIR%\mosquitto.exe" (
    echo [ERROR] mosquitto.exe not found in %MOSQ_DIR%
    echo Edit this file and change the MOSQ_DIR line.
    pause
    exit /b 1
)

rem 先尝试停止系统服务中的消息服务器，避免两个实例争用同一端口。  *
net stop mosquitto >nul 2>&1

netstat -ano | findstr ":1883" | findstr "LISTENING" >nul
if errorlevel 1 (
    start "broker" /min /d "%MOSQ_DIR%" "%MOSQ_DIR%\mosquitto.exe" -c mosquitto.conf
    ping -n 2 127.0.0.1 >nul
    echo [OK] broker started on 1883
) else (
    echo [OK] broker already listening on 1883
)

echo.
echo   PC    : http://127.0.0.1:8000
echo   Phone : use this PC's LAN IP and port 8000 on a trusted network
echo.
echo Close this window to stop the web service. Broker window must be closed separately.
echo.

python server.py
pause
