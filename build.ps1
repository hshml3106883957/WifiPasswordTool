[CmdletBinding()]
param(
    [ValidateSet('all', 'x64', 'x86')]
    [string]$Architecture = 'all',
    [switch]$SkipTests,
    [switch]$NoFetch
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

$CommonFlags = @(
    '-std=c++17', '-O2', '-Wall', '-Wextra',
    '-DUNICODE', '-D_UNICODE', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX',
    '-D_WIN32_WINNT=0x0601', '-DWINVER=0x0601',
    '-finput-charset=UTF-8', '-fexec-charset=UTF-8'
)

$Targets = @{
    x64 = @{
        Prefix = 'mingw64'
        Triple = 'x86_64-w64-mingw32'
        Exe    = 'WifiPasswordTool_x64.exe'
    }
    x86 = @{
        Prefix = 'mingw32'
        Triple = 'i686-w64-mingw32'
        Exe    = 'WifiPasswordTool_x86.exe'
    }
}

function Get-Toolchain($Name) {
    $target = $Targets[$Name]
    $toolchain = Join-Path $Root "tools\mingw-$Name\$($target.Prefix)"
    $compiler = Join-Path $toolchain 'bin\g++.exe'
    if (-not (Test-Path $compiler)) {
        if ($NoFetch) {
            throw "Missing $Name toolchain. Run: node tools/fetch_toolchains.mjs $Name"
        }
        $node = Get-Command node -ErrorAction SilentlyContinue
        if (-not $node) {
            throw "Missing $Name toolchain and Node.js is not installed. Install Node.js, then run: node tools/fetch_toolchains.mjs $Name"
        }
        Write-Host "Downloading $Name MinGW-w64 toolchain..." -ForegroundColor Cyan
        & $node.Source (Join-Path $Root 'tools\fetch_toolchains.mjs') $Name
        if ($LASTEXITCODE -ne 0) {
            throw "Toolchain download failed for $Name"
        }
    }
    if (-not (Test-Path $compiler)) {
        throw "Compiler still missing: $compiler"
    }
    return $toolchain
}

function Disable-DefaultManifest($Toolchain, $Triple) {
    # MinGW-w64 auto-adds its own manifest, which conflicts with app.manifest.
    $manifest = Join-Path $Toolchain "$Triple\lib\default-manifest.o"
    if (Test-Path $manifest) {
        Move-Item -Force $manifest "$manifest.disabled"
    }
}

function Invoke-Checked([string]$FilePath, [string[]]$Arguments) {
    & $FilePath @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed ($LASTEXITCODE): $FilePath $($Arguments -join ' ')"
    }
}

function Build-Target([string]$Name) {
    $target = $Targets[$Name]
    $toolchain = Get-Toolchain $Name
    Disable-DefaultManifest $toolchain $target.Triple

    $compiler = Join-Path $toolchain 'bin\g++.exe'
    $windres = Join-Path $toolchain 'bin\windres.exe'
    $objDir = Join-Path $Root "build\obj\$Name"
    $distDir = Join-Path $Root 'dist'
    New-Item -ItemType Directory -Force $objDir, $distDir | Out-Null

    Write-Host "Building $Name..." -ForegroundColor Cyan
    Invoke-Checked $windres @(
        '--codepage=65001', '-I', 'src', 'src\app.rc', '-O', 'coff',
        '-o', (Join-Path $objDir 'app_res.o')
    )
    Invoke-Checked $compiler ($CommonFlags + @(
        '-c', 'src\main.cpp', '-o', (Join-Path $objDir 'main.o')
    ))
    Invoke-Checked $compiler ($CommonFlags + @(
        '-c', 'src\wifi_core.cpp', '-o', (Join-Path $objDir 'wifi_core.o')
    ))

    $linkFlags = @(
        '-municode', '-mwindows', '-static', '-static-libgcc', '-static-libstdc++',
        '-Wl,--gc-sections', '-Wl,--subsystem,windows',
        '-Wl,--major-subsystem-version,6', '-Wl,--minor-subsystem-version,1',
        '-Wl,--nxcompat', '-Wl,--dynamicbase'
    )
    if ($Name -eq 'x86') {
        $linkFlags += '-Wl,--large-address-aware'
    }
    $libraries = @(
        '-lwlanapi', '-lcomctl32', '-lcomdlg32', '-lshell32', '-lole32',
        '-luuid', '-luxtheme', '-lmsimg32', '-lgdi32', '-luser32', '-ladvapi32'
    )
    $output = Join-Path $distDir $target.Exe
    Invoke-Checked $compiler (@(
        '-o', $output,
        (Join-Path $objDir 'main.o'),
        (Join-Path $objDir 'wifi_core.o'),
        (Join-Path $objDir 'app_res.o')
    ) + $linkFlags + @('-s') + $libraries)

    $size = (Get-Item $output).Length
    Write-Host ("  -> {0} ({1:N0} bytes)" -f $output, $size) -ForegroundColor Green
}

function Run-Tests {
    $toolchain = Get-Toolchain 'x64'
    $compiler = Join-Path $toolchain 'bin\g++.exe'
    Write-Host 'Running parser and TXT export tests...' -ForegroundColor Cyan
    Invoke-Checked $compiler ($CommonFlags + @(
        'tests\test_core.cpp', 'src\wifi_core.cpp',
        '-o', 'build\test_core.exe', '-municode', '-static',
        '-static-libgcc', '-static-libstdc++',
        '-lwlanapi', '-lshell32', '-lole32', '-luuid'
    ))
    Invoke-Checked (Join-Path $Root 'build\test_core.exe') @(
        (Join-Path $Root 'build\core_test_output.txt')
    )
}

$running = Get-Process -Name 'WifiPasswordTool*' -ErrorAction SilentlyContinue
if ($running) {
    throw 'WifiPasswordTool is running. Close it before building.'
}

if ($Architecture -eq 'all' -or $Architecture -eq 'x64') {
    Build-Target 'x64'
}
if ($Architecture -eq 'all' -or $Architecture -eq 'x86') {
    Build-Target 'x86'
}
if (-not $SkipTests) {
    Run-Tests
}

$doc = Join-Path $Root '使用说明.txt'
if (Test-Path $doc) {
    Copy-Item -Force $doc (Join-Path $Root 'dist\使用说明.txt')
}
$readme = Join-Path $Root 'README.md'
if (Test-Path $readme) {
    Copy-Item -Force $readme (Join-Path $Root 'dist\README.md')
}

$hashes = Get-ChildItem (Join-Path $Root 'dist') -Filter '*.exe' |
    Sort-Object Name |
    ForEach-Object {
        $hash = (Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $($_.Name)"
    }
$hashes | Set-Content -Path (Join-Path $Root 'dist\SHA256SUMS.txt') -Encoding ascii

Write-Host ''
Write-Host 'Build complete:' -ForegroundColor Green
Get-ChildItem (Join-Path $Root 'dist') -Filter '*.exe' |
    Select-Object Name, Length, LastWriteTime |
    Format-Table -AutoSize
