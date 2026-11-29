param(
    [string]$PackageDir = "dist"
)

$ErrorActionPreference = "Stop"

$Root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Package = if ([System.IO.Path]::IsPathRooted($PackageDir)) {
    $PackageDir
}
else {
    Join-Path $Root $PackageDir
}

function Find-Disassembler {
    $llvm = Get-Command llvm-objdump.exe -ErrorAction SilentlyContinue
    if ($llvm) {
        return @{ Path = $llvm.Source; Dumpbin = $false }
    }

    $llvmPath = "C:\Program Files\LLVM\bin\llvm-objdump.exe"
    if (Test-Path $llvmPath) {
        return @{ Path = $llvmPath; Dumpbin = $false }
    }

    $dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
    if ($dumpbin) {
        return @{ Path = $dumpbin.Source; Dumpbin = $true }
    }

    $objdump = Get-Command objdump.exe -ErrorAction SilentlyContinue
    if ($objdump) {
        return @{ Path = $objdump.Source; Dumpbin = $false }
    }

    $vswhere = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $install = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($install) {
            $candidate = Get-ChildItem (Join-Path $install "VC\Tools\MSVC") -Directory -ErrorAction SilentlyContinue |
                Sort-Object Name -Descending |
                ForEach-Object { Join-Path $_.FullName "bin\Hostx64\x64\dumpbin.exe" } |
                Where-Object { Test-Path $_ } |
                Select-Object -First 1
            if ($candidate) {
                return @{ Path = $candidate; Dumpbin = $true }
            }
        }
    }

    throw "No PE disassembler found. Install LLVM (llvm-objdump) or Visual Studio (dumpbin) to run the CPU baseline check."
}

$tool = Find-Disassembler
$targets = @(
    "RayWaves.exe",
    "rwcli.exe",
    "libraylib.dll",
    "Core\runtime.exe"
)

$failed = $false
foreach ($relative in $targets) {
    $file = Join-Path $Package $relative
    if (-not (Test-Path $file)) {
        throw "Missing packaged binary: $file"
    }

    $arguments = if ($tool.Dumpbin) { @("/disasm", $file) } else { @("-d", $file) }
    $matches = & $tool.Path @arguments 2>&1 | Select-String -Pattern 'zmm[0-9]|vmovdqu64|vpxord|vpternlog|kmov'
    if ($matches) {
        $failed = $true
        Write-Host "AVX-512 instructions in ${relative}:" -ForegroundColor Red
        $matches | Select-Object -First 8 | ForEach-Object { Write-Host "  $($_.Line.Trim())" -ForegroundColor Red }
    }
    else {
        Write-Host "OK: $relative has no AVX-512 instructions." -ForegroundColor Green
    }
}

if ($failed) {
    throw "Windows package is not x86-64-v2 baseline-safe. Rebuild with -mcpu=x86_64_v2."
}
