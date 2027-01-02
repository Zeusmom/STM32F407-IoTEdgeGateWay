# ******************************************************************************
# * @file    verify_build.ps1
# * @brief   汇总应用、引导程序与主机回归检查
# *
# *  - 交叉工具链构建固件，主机编译器运行模拟测试，另行检查工程配置。
# *  - 按顺序检查各步骤的退出码，遇到失败即停止，不执行设备烧录。
# ******************************************************************************
param(
    [string]$GccPath = $env:GCC_PATH
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$gcc = Get-Command gcc -ErrorAction SilentlyContinue
if (-not $gcc) {
    throw "找不到主机 GCC。请安装 GCC 并加入 PATH。"
}
if ([string]::IsNullOrWhiteSpace($GccPath)) {
    $cross = Get-Command arm-none-eabi-gcc -ErrorAction SilentlyContinue
    if ($cross) {
        $GccPath = Split-Path -Parent $cross.Source
    }
}
if ([string]::IsNullOrWhiteSpace($GccPath)) {
    throw "请把 STM32 工具链 bin 目录传给 -GccPath。"
}

Push-Location $root
try {
    $env:GCC_PATH = $GccPath
    & .\build.bat
    if ($LASTEXITCODE -ne 0) { throw "GCC 固件构建失败。" }

    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Bootloader\build_boot.ps1
    if ($LASTEXITCODE -ne 0) { throw "Bootloader 构建失败。" }

    python .\tools\check_cubemx_config.py
    if ($LASTEXITCODE -ne 0) { throw "CubeMX 工程配置检查失败。" }

    python .\tools\test_eth_cache.py
    if ($LASTEXITCODE -ne 0) { throw "网络和缓存主机测试失败。" }
    python .\tools\test_ota_chunk1.py
    if ($LASTEXITCODE -ne 0) { throw "chunk1 发送端主机测试失败。" }

    $transportExe = Join-Path $env:TEMP "IoTEdgeGateway-test-ota-transport.exe"
    & $gcc.Source -std=c11 -O2 -Wall -Wextra -Werror `
        -Itools/ota_host -IApp/Ota -IApp/Network -IApp/Health -IBSP/System `
        tools/test_ota_transport.c App/Ota/app_ota.c App/Ota/app_ota_transport.c App/Ota/ota_crc32.c `
        -o $transportExe
    if ($LASTEXITCODE -ne 0) { throw "OTA 应用传输层主机测试编译失败。" }
    & $transportExe
    if ($LASTEXITCODE -ne 0) { throw "OTA 应用传输层主机测试失败。" }

    $bootExe = Join-Path $env:TEMP "IoTEdgeGateway-test-ota-boot.exe"
    & $gcc.Source -std=c11 -O2 -Wall -Wextra -Werror `
        -Itests/ota -IBootloader -IApp/Ota `
        tests/ota/test_boot.c App/Ota/ota_crc32.c -o $bootExe
    if ($LASTEXITCODE -ne 0) { throw "OTA Bootloader 主机测试编译失败。" }
    & $bootExe
    if ($LASTEXITCODE -ne 0) { throw "OTA Bootloader 主机测试失败。" }

    Write-Host "ALL HOST AND GCC CHECKS PASSED"
}
finally {
    Pop-Location
}
