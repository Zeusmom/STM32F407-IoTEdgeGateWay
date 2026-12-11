# flash_ota.ps1
# 一键编译并烧录 OTA 分区：Bootloader -> 0x08000000，应用 -> 0x08010000
#
# 常用：
#   .\flash_ota.ps1                    编译 + 烧录 Bootloader 和应用
#   .\flash_ota.ps1 -BootOnly          只烧 Bootloader
#   .\flash_ota.ps1 -AppOnly           只烧应用（日常调试最常用）
#   .\flash_ota.ps1 -NoBuild           跳过编译，直接烧现有产物
#   .\flash_ota.ps1 -DryRun            只打印命令，不连板子
#   .\flash_ota.ps1 -EraseAll          先全片擦除，再烧两份（救砖）
#   .\flash_ota.ps1 -Mode normal       复位连接失败时改用普通连接

[CmdletBinding()]
param(
    [switch]$BootOnly,
    [switch]$AppOnly,
    [switch]$EraseAll,
    [switch]$NoBuild,
    [switch]$DryRun,
    [ValidateSet("UR", "normal", "hotplug")]
    [string]$Mode = "UR"
)

$ErrorActionPreference = "Stop"

$proj = $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($proj)) {
    $proj = (Get-Location).Path
}

if ($BootOnly -and $AppOnly) {
    throw "BootOnly 和 AppOnly 不能同时使用"
}

if ($EraseAll -and $AppOnly) {
    throw "EraseAll 会擦掉 Bootloader，不能只烧应用；请去掉 AppOnly，脚本会擦除后同时烧两份"
}

$cliCandidates = @(
    "D:\File\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.win32_2.2.500.202603051304\tools\bin\STM32_Programmer_CLI.exe",
    "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    "C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"
)
$cli = $cliCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $cli) {
    throw "找不到 STM32_Programmer_CLI.exe，请修改脚本顶部的 cliCandidates 路径"
}

$tool = "D:\File\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740\tools\bin"
$objcopy = Join-Path $tool "arm-none-eabi-objcopy.exe"

$bootBin = Join-Path $proj "Bootloader\build_out\Bootloader.bin"
$appElf = Join-Path $proj ".codebuddy\build_out\IoTEdgeGateway.elf"
$appBin = Join-Path $proj ".codebuddy\build_out\IoTEdgeGateway.bin"

function Invoke-Cli {
    param([string[]]$CliArgs)

    $line = "`"$cli`" $($CliArgs -join ' ')"
    if ($DryRun) {
        Write-Host "[DryRun] $line" -ForegroundColor DarkGray
        return
    }

    Write-Host "> $line" -ForegroundColor DarkGray
    & $cli @CliArgs
    if ($LASTEXITCODE -ne 0) {
        throw "STM32_Programmer_CLI 执行失败（exit $LASTEXITCODE）"
    }
}

if (-not $NoBuild) {
    Write-Host "== 编译应用 ==" -ForegroundColor Cyan
    & (Join-Path $proj ".codebuddy\build.ps1")
    if ($LASTEXITCODE -ne 0) {
        throw "应用编译失败"
    }

    Write-Host "== 编译 Bootloader ==" -ForegroundColor Cyan
    & (Join-Path $proj "Bootloader\build_boot.ps1")
    if ($LASTEXITCODE -ne 0) {
        throw "Bootloader 编译失败"
    }
}

if (-not $AppOnly) {
    if (-not (Test-Path $bootBin)) {
        throw "找不到 $bootBin，请先运行 .\Bootloader\build_boot.ps1"
    }
}

if (-not $BootOnly) {
    if (-not (Test-Path $appElf)) {
        throw "找不到 $appElf，请先运行 .\.codebuddy\build.ps1"
    }

    $needObjcopy = $true
    if (Test-Path $appBin) {
        if ((Get-Item $appElf).LastWriteTime -le (Get-Item $appBin).LastWriteTime) {
            $needObjcopy = $false
        }
    }

    if ($needObjcopy) {
        Write-Host "== 生成应用 bin ==" -ForegroundColor Cyan
        if ($DryRun) {
            Write-Host "[DryRun] `"$objcopy`" -O binary `"$appElf`" `"$appBin`"" -ForegroundColor DarkGray
        }
        else {
            & $objcopy -O binary $appElf $appBin
            if ($LASTEXITCODE -ne 0) {
                throw "生成应用 bin 失败"
            }
        }
    }
}

# -BootOnly 时也生成 app bin，方便 ota_server.py 直接使用
if ($BootOnly -and (Test-Path $appElf)) {
    $needObjcopy = $true
    if (Test-Path $appBin) {
        if ((Get-Item $appElf).LastWriteTime -le (Get-Item $appBin).LastWriteTime) {
            $needObjcopy = $false
        }
    }
    if ($needObjcopy) {
        Write-Host "== 生成应用 bin ==" -ForegroundColor Cyan
        if ($DryRun) {
            Write-Host "[DryRun] `"$objcopy`" -O binary `"$appElf`" `"$appBin`"" -ForegroundColor DarkGray
        }
        else {
            & $objcopy -O binary $appElf $appBin
            if ($LASTEXITCODE -ne 0) {
                throw "生成应用 bin 失败"
            }
        }
    }
}

if ($EraseAll) {
    Write-Host "== 全片擦除（Bootloader 也会被擦掉） ==" -ForegroundColor Yellow
    Invoke-Cli @("-c", "port=SWD", "mode=$Mode", "-e", "all", "-rst")
}

if (-not $AppOnly) {
    Write-Host "== 烧录 Bootloader -> 0x08000000 ==" -ForegroundColor Cyan
    Invoke-Cli @("-c", "port=SWD", "mode=$Mode", "-w", $bootBin, "0x08000000", "-v", "-rst")
}

if (-not $BootOnly) {
    Write-Host "== 烧录应用 -> 0x08010000 ==" -ForegroundColor Cyan
    Invoke-Cli @("-c", "port=SWD", "mode=$Mode", "-w", $appBin, "0x08010000", "-v", "-rst")
}

Write-Host ""
Write-Host "完成。串口 115200 应依次看到：[BOOT] ... 然后应用启动 Banner。" -ForegroundColor Green
Write-Host "如果 No debug probe detected：检查 ST-Link/USB、关闭 CubeIDE，再试 -Mode normal。" -ForegroundColor Yellow
