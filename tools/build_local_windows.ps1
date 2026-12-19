[CmdletBinding()]
param(
    [string]$UpstreamRoot,
    [string]$BuildRoot,
    [string]$MsysRoot = 'C:\msys64',
    [switch]$InstallDependencies,
    [string]$TestApp
)

$ErrorActionPreference = 'Stop'

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$workspaceRoot = Split-Path -Parent $repoRoot
if (-not $UpstreamRoot) { $UpstreamRoot = Join-Path $workspaceRoot 'neomod' }
if (-not $BuildRoot) { $BuildRoot = Join-Path $workspaceRoot 'build' }
$UpstreamRoot = [IO.Path]::GetFullPath($UpstreamRoot)
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)

function ConvertTo-MsysPath([string]$Path) {
    $absolute = [IO.Path]::GetFullPath($Path).Replace('\', '/')
    if ($absolute -notmatch '^([A-Za-z]):(.*)$') { throw "Expected a drive-qualified Windows path: $Path" }
    return '/' + $Matches[1].ToLowerInvariant() + $Matches[2]
}

function Get-WinGetPackage([string]$Prefix) {
    $packagesRoot = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
    if (-not (Test-Path -LiteralPath $packagesRoot)) { return $null }
    return Get-ChildItem -LiteralPath $packagesRoot -Directory |
        Where-Object { $_.Name.StartsWith($Prefix, [StringComparison]::OrdinalIgnoreCase) } |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
}

function Install-WinGetPackage([string]$Id, [string]$Prefix) {
    if (Get-WinGetPackage $Prefix) { return }
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        throw "winget is required to install $Id. Run: winget install --id $Id --exact --scope user"
    }
    & winget install --id $Id --exact --scope user --accept-source-agreements --accept-package-agreements
    if ($LASTEXITCODE -ne 0) { throw "winget failed to install $Id (exit $LASTEXITCODE)." }
}

function Assert-ExternalSuccess([string]$Operation) {
    if ($LASTEXITCODE -ne 0) { throw "$Operation failed (exit $LASTEXITCODE)." }
}

$repoPrefix = $repoRoot.TrimEnd('\') + '\'
if ($BuildRoot.StartsWith($repoPrefix, [StringComparison]::OrdinalIgnoreCase)) {
    throw "BuildRoot must be outside the repository; got $BuildRoot"
}

$baseText = Get-Content -LiteralPath (Join-Path $repoRoot 'neosu_coach_mod\UPSTREAM_BASE.txt') -Raw
if ($baseText -notmatch '@\s*([0-9a-fA-F]{40})') { throw 'Could not read the pinned upstream commit.' }
$expectedBase = $Matches[1].ToLowerInvariant()
if (-not (Test-Path -LiteralPath (Join-Path $UpstreamRoot '.git'))) {
    throw "Upstream reference is not a git checkout: $UpstreamRoot"
}
$actualBase = (& git -C $UpstreamRoot rev-parse HEAD).Trim().ToLowerInvariant()
Assert-ExternalSuccess 'Reading the upstream revision'
if ($actualBase -ne $expectedBase) { throw "Expected neomod $expectedBase, found $actualBase at $UpstreamRoot" }
if (& git -C $UpstreamRoot status --porcelain) { throw 'The read-only upstream reference has local changes.' }

if (-not (Test-Path -LiteralPath (Join-Path $MsysRoot 'usr\bin\bash.exe'))) {
    throw "MSYS2 is missing. Install it, then rerun. The tested default path is $MsysRoot."
}
$bashExe = Join-Path $MsysRoot 'usr\bin\bash.exe'
$cmakeBin = 'C:\Program Files\CMake\bin'
if (-not (Test-Path -LiteralPath (Join-Path $cmakeBin 'cmake.exe'))) { throw "Windows CMake is missing at $cmakeBin" }

if ($InstallDependencies) {
    Install-WinGetPackage 'MartinStorsjo.LLVM-MinGW.UCRT' 'MartinStorsjo.LLVM-MinGW.UCRT_'
    Install-WinGetPackage 'Ninja-build.Ninja' 'Ninja-build.Ninja_'
    Install-WinGetPackage 'Microsoft.DirectX.ShaderCompiler' 'Microsoft.DirectX.ShaderCompiler_'
    $env:LOCAL_MSYS_ROOT = ConvertTo-MsysPath $MsysRoot
    $packageInstall = 'pacman -S --needed --noconfirm autoconf automake libtool autoconf-archive patch python mingw-w64-ucrt-x86_64-shaderc mingw-w64-ucrt-x86_64-spirv-cross mingw-w64-ucrt-x86_64-egl-headers'
    & $bashExe -lc $packageInstall
    Assert-ExternalSuccess 'Installing the MSYS2 build packages'
}

$llvmPackage = Get-WinGetPackage 'MartinStorsjo.LLVM-MinGW.UCRT_'
$dxcPackage = Get-WinGetPackage 'Microsoft.DirectX.ShaderCompiler_'
if (-not $llvmPackage) {
    throw 'LLVM-MinGW is missing. Run: winget install --id MartinStorsjo.LLVM-MinGW.UCRT --exact --scope user'
}
if (-not $dxcPackage) {
    throw 'DXC is missing. Run: winget install --id Microsoft.DirectX.ShaderCompiler --exact --scope user'
}
$llvmRoot = Get-ChildItem -LiteralPath $llvmPackage.FullName -Directory -Filter 'llvm-mingw-*-ucrt-x86_64' |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $llvmRoot) { throw "Could not find llvm-mingw under $($llvmPackage.FullName)" }
$llvmBin = Join-Path $llvmRoot.FullName 'bin'
$dxcBin = Join-Path $dxcPackage.FullName 'bin\x64'
foreach ($required in @(
        (Join-Path $llvmBin 'clang.exe'),
        (Join-Path $llvmBin 'clang++.exe'),
        (Join-Path $dxcBin 'dxc.exe'),
        (Join-Path $MsysRoot 'ucrt64\bin\glslc.exe'),
        (Join-Path $MsysRoot 'ucrt64\bin\spirv-cross.exe'),
        (Join-Path $MsysRoot 'ucrt64\include\EGL\egl.h'),
        'C:\Windows\System32\curl.exe',
        'C:\Windows\System32\tar.exe'
    )) {
    if (-not (Test-Path -LiteralPath $required)) { throw "Required build tool/file is missing: $required. Use -InstallDependencies where applicable." }
}

$buildSource = Join-Path $BuildRoot 'src'
$expectedBuildSource = [IO.Path]::GetFullPath((Join-Path $BuildRoot 'src'))
if ([IO.Path]::GetFullPath($buildSource) -ne $expectedBuildSource) { throw 'Refusing to replace an unexpected source path.' }
$cacheBackup = Join-Path $BuildRoot 'source-cache'
$oldCache = Join-Path $buildSource 'build-aux\cache'
if (Test-Path -LiteralPath $oldCache) {
    New-Item -ItemType Directory -Path $cacheBackup -Force | Out-Null
    Get-ChildItem -LiteralPath $oldCache -Force | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination $cacheBackup -Recurse -Force
    }
}
if (Test-Path -LiteralPath $buildSource) { Remove-Item -LiteralPath $expectedBuildSource -Recurse -Force }
New-Item -ItemType Directory -Path $buildSource -Force | Out-Null
Get-ChildItem -LiteralPath $UpstreamRoot -Force | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $buildSource -Recurse -Force
}
$copiedBase = (& git -C $buildSource rev-parse HEAD).Trim().ToLowerInvariant()
Assert-ExternalSuccess 'Verifying the staged upstream revision'
if ($copiedBase -ne $expectedBase) { throw "Staged source is $copiedBase, expected $expectedBase" }

$buildAux = Join-Path $buildSource 'build-aux'
$buildCache = Join-Path $buildAux 'cache'
if (Test-Path -LiteralPath $cacheBackup) {
    New-Item -ItemType Directory -Path $buildCache -Force | Out-Null
    Get-ChildItem -LiteralPath $cacheBackup -Force | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination $buildCache -Recurse -Force
    }
}

$overlaySource = Join-Path $repoRoot 'neosu_coach_mod\src'
$stagedSource = Join-Path $buildSource 'src'
Get-ChildItem -LiteralPath $overlaySource -Force | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $stagedSource -Recurse -Force
}
Copy-Item -LiteralPath (Join-Path $repoRoot 'neosu_coach_mod\assets\icon.ico') -Destination (Join-Path $buildSource 'assets\icon.ico') -Force

foreach ($patchName in @('neosu_coach.patch', 'update_handler.patch')) {
    $patchPath = Join-Path $repoRoot "neosu_coach_mod\$patchName"
    & git -C $buildSource apply --check $patchPath
    Assert-ExternalSuccess "Checking $patchName"
    & git -C $buildSource apply $patchPath
    Assert-ExternalSuccess "Applying $patchName"
}

New-Item -ItemType Directory -Path (Join-Path $BuildRoot 'out\build'), (Join-Path $BuildRoot 'dist') -Force | Out-Null
$env:LOCAL_BUILD_ROOT = ConvertTo-MsysPath $BuildRoot
$env:LOCAL_CMAKE_BIN = ConvertTo-MsysPath $cmakeBin
$env:LOCAL_DXC_BIN = ConvertTo-MsysPath $dxcBin
$env:LOCAL_LLVM_BIN = ConvertTo-MsysPath $llvmBin
$env:LOCAL_MSYS_ROOT = ConvertTo-MsysPath $MsysRoot

$configureScript = @'
export PATH="$LOCAL_CMAKE_BIN:$LOCAL_DXC_BIN:/ucrt64/bin:$LOCAL_LLVM_BIN:$PATH"
export CC=clang CXX=clang++ MAKEFLAGS=-j4
cd "$LOCAL_BUILD_ROOT/src" || exit 1
./autogen.sh || exit $?
cd "$LOCAL_BUILD_ROOT/out" || exit 1
../src/configure --prefix="$LOCAL_BUILD_ROOT/dist" --disable-werror --enable-clang --with-audio="bass,soloud" --with-renderer="opengl,dx11,sdlgpu" --host=x86_64-w64-mingw32 --enable-tests --without-mimalloc
'@
& $bashExe -lc $configureScript
Assert-ExternalSuccess 'Running autogen.sh and configure'

$makefile = Join-Path $BuildRoot 'out\Makefile'
if (-not (Test-Path -LiteralPath $makefile)) { throw "Configure did not create $makefile" }
$makeLines = [System.Collections.Generic.List[string]]::new()
foreach ($line in [IO.File]::ReadAllLines($makefile)) { $makeLines.Add($line) }
$cFlagsIndex = -1
$cxxFlagsIndex = -1
for ($i = 0; $i -lt $makeLines.Count; $i++) {
    if ($makeLines[$i].StartsWith('CFLAGS = ')) { $cFlagsIndex = $i }
    if ($makeLines[$i].StartsWith('CXXFLAGS = ')) { $cxxFlagsIndex = $i }
}
if ($cFlagsIndex -lt 0 -or $cxxFlagsIndex -lt 0) { throw 'Could not find generated CFLAGS/CXXFLAGS definitions.' }
$eglInclude = '-I' + $MsysRoot.Replace('\', '/') + '/ucrt64/include '
$makeLines[$cFlagsIndex] = $makeLines[$cFlagsIndex].Replace('CFLAGS = ', 'CFLAGS = ' + $eglInclude)
$makeLines[$cxxFlagsIndex] = $makeLines[$cxxFlagsIndex].Replace('CXXFLAGS = ', 'CXXFLAGS = ' + $eglInclude)
if (-not $makeLines.Contains('export CXXFLAGS')) { $makeLines.Insert($cxxFlagsIndex + 1, 'export CXXFLAGS') }
[IO.File]::WriteAllLines($makefile, $makeLines.ToArray(), [Text.UTF8Encoding]::new($false))

$buildScript = @'
export PATH="$LOCAL_CMAKE_BIN:$LOCAL_DXC_BIN:/ucrt64/bin:$LOCAL_LLVM_BIN:$PATH"
export CC=clang CXX=clang++ MAKEFLAGS=-j4
cd "$LOCAL_BUILD_ROOT/out" || exit 1
make -j4 install CURLBIN=C:/Windows/System32/curl.exe TAR=C:/Windows/System32/tar.exe > "$LOCAL_BUILD_ROOT/build-local.log" 2>&1
status=$?
tail -n 80 "$LOCAL_BUILD_ROOT/build-local.log"
exit $status
'@
& $bashExe -lc $buildScript
Assert-ExternalSuccess 'Building and installing neomod'

$builtExe = Get-ChildItem -LiteralPath (Join-Path $BuildRoot 'dist') -Recurse -Filter 'neomod.exe' |
    Select-Object -First 1
if (-not $builtExe) { throw 'make install succeeded but neomod.exe was not found under BuildRoot\dist.' }
Write-Host "Built $($builtExe.FullName)"

if ($TestApp) {
    $stdout = Join-Path $BuildRoot 'testapp.stdout.log'
    $stderr = Join-Path $BuildRoot 'testapp.stderr.log'
    $process = Start-Process -FilePath $builtExe.FullName -ArgumentList @('-multi', '-testapp', $TestApp) `
        -WorkingDirectory $builtExe.DirectoryName -WindowStyle Hidden -PassThru -Wait `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    if ($process.ExitCode -ne 0) { throw "-testapp $TestApp exited $($process.ExitCode). See $stdout and $stderr." }
    Write-Host "-testapp $TestApp exited 0"
    Get-Content -LiteralPath $stdout
    Get-Content -LiteralPath $stderr
}
