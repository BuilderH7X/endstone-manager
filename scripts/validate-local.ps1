param(
    [switch]$Clean,
    [switch]$SkipTests,
    [switch]$IncludeCompanion
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$defaultQtRoot = 'C:\dev\endstone-qt\6.12.1\msvc2022_64'

if ([string]::IsNullOrWhiteSpace($env:QT_ROOT)) {
    $env:QT_ROOT = [Environment]::GetEnvironmentVariable('QT_ROOT', 'User')
}
if ([string]::IsNullOrWhiteSpace($env:QT_ROOT)) {
    $env:QT_ROOT = $defaultQtRoot
}

$qtBin = Join-Path $env:QT_ROOT 'bin'
if (!(Test-Path -LiteralPath (Join-Path $qtBin 'windeployqt.exe'))) {
    throw "Qt 6.12.1 kit not found at '$($env:QT_ROOT)'. Run installer/prepare-windows-qt.ps1 -Destination C:\dev\endstone-qt first."
}

$ninjaPkg = Get-ChildItem -Path (Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages') -Filter 'Ninja-build.Ninja*' -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
$toolDirs = @(
    $qtBin,
    (Join-Path $env:ProgramFiles 'CMake\bin'),
    (Join-Path $env:ProgramFiles 'LLVM\bin'),
    (Join-Path $env:ProgramFiles '7-Zip'),
    (Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Links'),
    $(if ($ninjaPkg) { $ninjaPkg.FullName } else { '' })
) | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
foreach ($dir in $toolDirs) {
    if ((Test-Path -LiteralPath $dir) -and ($env:PATH -split ';' -notcontains $dir)) {
        $env:PATH = "$dir;$env:PATH"
    }
}

if (!(Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw 'CMake was not found on PATH.'
}

if ([string]::IsNullOrWhiteSpace($env:QT_QPA_PLATFORM)) {
    $env:QT_QPA_PLATFORM = 'offscreen'
}

Push-Location $repoRoot
try {
    if ($Clean) {
        if (Test-Path -LiteralPath 'build/msvc') {
            Write-Host 'Cleaning build/msvc...'
            Remove-Item -LiteralPath 'build/msvc' -Recurse -Force
        }
        if ($IncludeCompanion -and (Test-Path -LiteralPath 'build/companion')) {
            Write-Host 'Cleaning build/companion...'
            Remove-Item -LiteralPath 'build/companion' -Recurse -Force
        }
    }

    Write-Host "Using QT_ROOT=$($env:QT_ROOT)"
    & cmake --preset windows-msvc '-DENDSTONE_RELEASE_BUILD=ON' '-DCMAKE_POLICY_VERSION_MINIMUM=3.5'
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configure failed with exit code $LASTEXITCODE."
    }

    & cmake --build --preset windows-release --parallel
    if ($LASTEXITCODE -ne 0) {
        throw "Release build failed with exit code $LASTEXITCODE."
    }

    if (-not $SkipTests) {
        & ctest --preset windows-release --output-on-failure
        if ($LASTEXITCODE -ne 0) {
            throw "Local automated tests failed with exit code $LASTEXITCODE."
        }
    }

    if ($IncludeCompanion) {
        $vsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        $vsRoot = $null
        if (Test-Path -LiteralPath $vsWhere) {
            $vsRoot = (& $vsWhere -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
        }
        $vcvars = if ($vsRoot) { Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat' } else { $null }
        if (!$vcvars -or !(Test-Path -LiteralPath $vcvars)) {
            throw 'Could not locate vcvars64.bat for MSVC companion validation.'
        }
        $clangCl = (Join-Path $env:ProgramFiles 'LLVM\bin\clang-cl.exe')
        if (!(Test-Path -LiteralPath $clangCl)) {
            throw "clang-cl.exe not found at '$clangCl'."
        }
        $companionCmd = "call `"$vcvars`" && cmake --preset windows-clang `"-DCMAKE_CXX_COMPILER=$($clangCl -replace '\\','/')`" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 && cmake --build --preset windows-clang-release"
        if (-not $SkipTests) {
            $companionCmd += ' && ctest --test-dir ../build/companion --output-on-failure'
        }
        Push-Location 'endstone-plugin'
        try {
            & cmd.exe /c $companionCmd
            if ($LASTEXITCODE -ne 0) {
                throw "Companion validation failed with exit code $LASTEXITCODE."
            }
        } finally {
            Pop-Location
        }
    }

    Write-Host 'Local validation completed successfully.'
} finally {
    Pop-Location
}
