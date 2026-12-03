[CmdletBinding()]
param(
    [ValidateSet('All', 'SBUS', 'USB Demo')]
    [string]$Target = 'All',
    [string]$ArmBin = $env:KEIL_ARMCLANG_BIN
)

$ErrorActionPreference = 'Stop'

function Invoke-ArmTool([string]$Name, [string[]]$Arguments) {
    & (Join-Path $ArmBin "$Name.exe") @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Name failed (exit code $LASTEXITCODE)"
    }
}

if (!$ArmBin) {
    $mdk = Get-ItemProperty -Path 'HKCU:\Software\Keil\Products\MDK',
        'HKLM:\SOFTWARE\WOW6432Node\Keil\Products\MDK' -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Version -match '^V?5\.' }
    $ArmBin = @(
        $mdk | ForEach-Object { Join-Path $_.Path 'ARMCLANG\bin' }
        'C:\Keil_v5\ARM\ARMCLANG\bin'
    ) | Where-Object { Test-Path -LiteralPath (Join-Path $_ 'armclang.exe') } | Select-Object -First 1
}
if (!$ArmBin -or !(Test-Path -LiteralPath (Join-Path $ArmBin 'armclang.exe'))) {
    throw 'Keil Arm Compiler 6 was not found. Pass -ArmBin or set KEIL_ARMCLANG_BIN.'
}
$ArmBin = (Resolve-Path -LiteralPath $ArmBin).Path

# 使用和 Keil GUI 相同的源文件列表、预处理宏和 scatter 文件。
Push-Location $PSScriptRoot
try {
    [xml]$project = Get-Content -LiteralPath 'Keil/Joystick.uvprojx' -Raw
    foreach ($item in $project.Project.Targets.Target) {
        if ($Target -ne 'All' -and $item.TargetName -ne $Target) {
            continue
        }
        $option = $item.TargetOption
        $outputName = $option.TargetCommonOption.OutputName
        $build = ".build/$outputName"
        $done = "Firmware/$outputName"
        New-Item -ItemType Directory -Path $build,'Firmware' -Force | Out-Null
        Write-Host "Building $($item.TargetName)"

        $controls = $option.TargetArmAds.Cads.VariousControls
        $includes = $controls.IncludePath.Split(';') | ForEach-Object { "-IKeil/$_" }
        $defines = $controls.Define.Split(',') | ForEach-Object { "-D$_" }
        $scatter = 'Keil/' + $option.TargetArmAds.LDads.ScatterFile
        $cpu = '--cpu=Cortex-M7.fp.dp'
        $objects = @()
        foreach ($file in $item.Groups.Group.Files.File) {
            $source = 'Keil/' + $file.FilePath
            $object = "$build/$([IO.Path]::GetFileNameWithoutExtension($file.FileName)).o"
            if ($file.FileType -eq '2') {
                Invoke-ArmTool armasm @($cpu, '--debug', '--pd', '__MICROLIB SETA 1', '-o', $object, $source)
            } elseif ($file.FileType -eq '1') {
                Invoke-ArmTool armclang (@('--target=arm-arm-none-eabi', '-mcpu=cortex-m7',
                    '-mfpu=fpv5-d16', '-mfloat-abi=hard', '-std=c11', '-Oz', '-g',
                    '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra',
                    '-c', $source, '-o', $object) + $includes + $defines)
            } else {
                continue
            }
            $objects += $object
        }

        Invoke-ArmTool armlink (@($cpu, '--library_type=microlib', '--strict', '--datacompressor=off',
            "--scatter=$scatter", '--map', '--symbols', "--list=$build/image.map",
            "--output=$build/image.elf") + $objects)
        Invoke-ArmTool fromelf @('--bin', "--output=$build/image.bin", "$build/image.elf")
        Invoke-ArmTool fromelf @('--i32', "--output=$build/image.hex", "$build/image.elf")

        foreach ($extension in @('elf', 'hex', 'bin')) {
            Copy-Item -LiteralPath "$build/image.$extension" -Destination "$done.$extension" -Force
        }
        Invoke-ArmTool fromelf @('--text', '-z', "$done.elf")
    }
} finally {
    Pop-Location
}
