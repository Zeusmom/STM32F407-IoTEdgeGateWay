$ErrorActionPreference = "Stop"
$proj = "D:\EveryProject\STM32F4Project\IoTEdgeGateway"
$gcc  = "D:\File\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740\tools\bin\arm-none-eabi-gcc.exe"
$objdir = "$proj\.codebuddy\build_obj"
$outdir = "$proj\.codebuddy\build_out"
Remove-Item $objdir, $outdir -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $objdir, $outdir -Force | Out-Null

$common = @("-mcpu=cortex-m4","-mthumb","-mfpu=fpv4-sp-d16","-mfloat-abi=hard",
  "-DUSE_HAL_DRIVER","-DSTM32F407xx","-DLV_CONF_INCLUDE_SIMPLE",
  "-I$proj\Core\Inc",
  "-I$proj\BSP",
  "-I$proj\App",
  "-I$proj\Drivers\STM32F4xx_HAL_Driver\Inc",
  "-I$proj\Drivers\STM32F4xx_HAL_Driver\Inc\Legacy",
  "-I$proj\Drivers\CMSIS\Device\ST\STM32F4xx\Include",
  "-I$proj\Drivers\CMSIS\Include",
  "-I$proj\FreeRTOS\Inc",
  "-I$proj\Middlewares\LVGL",
  "-I$proj\Middlewares\cJSON",
  "-I$proj\LWIP\App",
  "-I$proj\LWIP\Target",
  "-I$proj\Middlewares\Third_Party\LwIP\src\include",
  "-I$proj\Middlewares\Third_Party\LwIP\system",
  "-I$proj\Drivers\BSP\Components\lan8742",
  "-Og","-Wall","-fdata-sections","-ffunction-sections","-g3")

$sources = @()
$sources += Get-ChildItem "$proj\BSP" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\App" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\Core\Src" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\Drivers" -Recurse -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\FreeRTOS\Src" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\Middlewares\LVGL\src" -Recurse -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\Middlewares\LVGL" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\Middlewares\cJSON" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\LWIP\App" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\LWIP\Target" -Filter "*.c" | Select-Object -ExpandProperty FullName
$sources += Get-ChildItem "$proj\Middlewares\Third_Party\LwIP\src" -Recurse -Filter "*.c" | Select-Object -ExpandProperty FullName

$objs = @()
$i = 0
foreach ($src in $sources) {
  $i++
  $obj = Join-Path $objdir ("f{0:d3}.o" -f $i)
  & $gcc @common -c $src -o $obj
  if ($LASTEXITCODE -ne 0) { Write-Host "COMPILE FAILED: $src"; exit 1 }
  $objs += $obj
}

# startup 汇编
$obj = Join-Path $objdir "startup.o"
& $gcc @common -x assembler-with-cpp -c "$proj\Core\Startup\startup_stm32f407zgtx.s" -o $obj
if ($LASTEXITCODE -ne 0) { Write-Host "ASSEMBLE FAILED"; exit 1 }
$objs += $obj

# 链接
& $gcc @common $objs `
  -T "$proj\STM32F407ZGTX_FLASH.ld" `
  "-Wl,-Map=$outdir\IoTEdgeGateway.map" "-Wl,--gc-sections" `
  "-specs=nano.specs" "-specs=nosys.specs" -lm `
  -o "$outdir\IoTEdgeGateway.elf"
if ($LASTEXITCODE -ne 0) { Write-Host "LINK FAILED"; exit 1 }

Write-Host "BUILD OK"
& "D:\File\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740\tools\bin\arm-none-eabi-size.exe" "$outdir\IoTEdgeGateway.elf"
