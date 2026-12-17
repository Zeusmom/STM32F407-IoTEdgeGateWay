@echo off
setlocal
set "MOSQ_DIR=D:\File\Mosquitto"
cd /d "%~dp0"

if not exist "%MOSQ_DIR%\mosquitto.exe" (
    echo [ERROR] mosquitto.exe not found in %MOSQ_DIR%
    echo Edit this file and change the MOSQ_DIR line.
    pause
    exit /b 1
)

rem Stop the Windows service version first, or two brokers fight for port 1883.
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
echo   Phone : http://192.168.1.10:8000   (same WiFi, allow port 8000 in firewall)
echo.
echo Close this window to stop the web service. Broker window must be closed separately.
echo.

python server.py
pause
