# ******************************************************************************
# * @file    build_boot.ps1
# * @brief   独立构建网关引导程序
# *
# *  - 使用引导程序专用链接脚本和启动文件，复用应用侧的镜像校验实现。
# *  - 产物写入引导目录下的 build_out，供分区烧录脚本使用。
# ******************************************************************************
$ErrorActionPreference = "Stop"

$proj = Split-Path -Parent $PSScriptRoot
$tool = $env:GCC_PATH
if (!$tool) {
    $compiler = Get-Command arm-none-eabi-gcc.exe -ErrorAction SilentlyContinue
    if ($compiler) { $tool = Split-Path -Parent $compiler.Source }
}
if (!$tool) {
    foreach ($root in @("C:\ST", $env:LOCALAPPDATA, "C:\Program Files\STMicroelectronics\STM32Cube", "D:\File")) {
        $compiler = Get-ChildItem "$root\STM32CubeIDE*\*\plugins\*\tools\bin\arm-none-eabi-gcc.exe",
            "$root\STM32CubeIDE*\plugins\*\tools\bin\arm-none-eabi-gcc.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($compiler) { $tool = $compiler.DirectoryName; break }
    }
}
if (!$tool -or !(Test-Path "$tool\arm-none-eabi-gcc.exe")) {
    throw "Set GCC_PATH to the directory containing arm-none-eabi-gcc.exe"
}
$gcc = "$tool\arm-none-eabi-gcc.exe"
$objcopy = "$tool\arm-none-eabi-objcopy.exe"
$size = "$tool\arm-none-eabi-size.exe"

$objdir = "$proj\Bootloader\build_obj"
$outdir = "$proj\Bootloader\build_out"
Remove-Item $objdir, $outdir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $objdir, $outdir -Force | Out-Null

$common = @("-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard",
    "-DSTM32F407xx",
    "-I$proj\Core\Inc",
    "-I$proj\Drivers\CMSIS\Device\ST\STM32F4xx\Include",
    "-I$proj\Drivers\CMSIS\Include",
    "-I$proj\App\Ota",
    "-I$proj\Bootloader",
    "-Og", "-Wall", "-fdata-sections", "-ffunction-sections", "-g3")

$srcs = @(
    "$proj\Bootloader\boot_main.c",
    "$proj\Bootloader\boot_w25q.c",
    "$proj\Bootloader\boot_flash.c",
    "$proj\Bootloader\boot_ota.c",
    "$proj\App\Ota\ota_crc32.c"
)
$objs = @()
foreach ($src in $srcs)
{
    $name = [IO.Path]::GetFileNameWithoutExtension($src)
    $obj = "$objdir\$name.o"
    & $gcc @common -c $src -o $obj
    if ($LASTEXITCODE -ne 0) { Write-Host "COMPILE FAILED: $src"; exit 1 }
    $objs += $obj
}

& $gcc @common -x assembler-with-cpp -c "$proj\Core\Startup\startup_stm32f407zgtx.s" -o "$objdir\startup.o"
if ($LASTEXITCODE -ne 0) { Write-Host "ASSEMBLE FAILED"; exit 1 }

& $gcc @common @objs "$objdir\startup.o" `
    -T "$proj\Bootloader\STM32F407ZGTX_BOOT.ld" `
    "-Wl,-Map=$outdir\Bootloader.map" "-Wl,--gc-sections" `
    "-specs=nano.specs" "-specs=nosys.specs" `
    -o "$outdir\Bootloader.elf"
if ($LASTEXITCODE -ne 0) { Write-Host "LINK FAILED"; exit 1 }

& $objcopy -O binary "$outdir\Bootloader.elf" "$outdir\Bootloader.bin"
if ($LASTEXITCODE -ne 0) { Write-Host "OBJCOPY FAILED"; exit 1 }

Write-Host "BOOT BUILD OK"
& $size "$outdir\Bootloader.elf"
