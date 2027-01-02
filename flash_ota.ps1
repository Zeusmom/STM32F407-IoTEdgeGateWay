# ******************************************************************************
# * @file    flash_ota.ps1
# * @brief   按升级分区构建并烧录引导程序和应用
# *
# *  - 引导程序从 0x08000000 启动，应用从 0x08010000 启动，两者可分别更新。
# *  - 全片擦除会同时清除两个分区，日常只更新应用时应保留引导区。
# ******************************************************************************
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

function Find-FirstExisting {
    param([string[]]$Paths)
    foreach ($p in $Paths) {
        if ($p -and (Test-Path -LiteralPath $p)) { return $p }
    }
    return $null
}

function Search-CubeIdeTool {
    param([string]$FileName)
    $roots = @("C:\ST", $env:LOCALAPPDATA, "C:\Program Files\STMicroelectronics\STM32Cube", "D:\File")
    foreach ($r in $roots) {
        if (-not (Test-Path -LiteralPath $r)) { continue }
        $ideDirs = Get-ChildItem -LiteralPath $r -Filter "STM32CubeIDE*" -Directory -ErrorAction SilentlyContinue
        foreach ($d in $ideDirs) {
            $found = Get-ChildItem -LiteralPath $d.FullName -Recurse -Filter $FileName -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($found) { return $found.FullName }
        }
    }
    return $null
}

# 烧录工具查找顺序：环境变量 STLINK_CLI、系统搜索路径、常见安装目录、开发环境插件。
$cli = Find-FirstExisting @(
    $env:STLINK_CLI,
    (Get-Command STM32_Programmer_CLI -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source),
    "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    "C:\Program Files (x86)\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe",
    (Search-CubeIdeTool "STM32_Programmer_CLI.exe")
)
if (-not $cli) {
    throw "找不到 STM32_Programmer_CLI.exe：请安装 STM32CubeProgrammer，或设置环境变量 STLINK_CLI 指向其路径"
}

# 镜像转换工具查找顺序：环境变量 GCC_PATH、系统搜索路径、开发环境自带工具链。
$objcopy = Find-FirstExisting @(
    $(if ($env:GCC_PATH) { Join-Path $env:GCC_PATH "arm-none-eabi-objcopy.exe" }),
    (Get-Command arm-none-eabi-objcopy -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source),
    (Search-CubeIdeTool "arm-none-eabi-objcopy.exe")
)

$bootBin = Join-Path $proj "Bootloader\build_out\Bootloader.bin"
$appElf = Join-Path $proj "build\IoTEdgeGateway.elf"
$appBin = Join-Path $proj "build\IoTEdgeGateway.bin"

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
    & (Join-Path $proj "build.bat")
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
        throw "找不到 $appElf，请先运行 .\build.bat"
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

# -BootOnly 时若有应用 ELF，也可生成 bin 供 RK3568 的 chunk1 服务使用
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
