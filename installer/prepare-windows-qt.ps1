param([Parameter(Mandatory)][string]$Destination)

$ErrorActionPreference = 'Stop'
$repository = 'https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6121/qt6_6121_msvc2022_64'
$component = 'qt.qt6.6121.win64_msvc2022_64'
$build = '6.12.1-0-202611180427'
$platform = 'Windows-Windows_11_24H2-MSVC2022-Windows-Windows_11_24H2-X86_64'
$checksums = [ordered]@{
    qtbase = '7e96dac9569f350c4e328be9f4a53ed18175ebfeec3e997cdd16832582ceb71e'
    qtsvg = 'a45551f4e5876ad1b2cd8d969967f78f5040f3c31cf9991892a3da130b8ee739'
    qtmultimedia = 'f70caa38a0d3eb7203e361965eb52dba287710f653c18bb71e7f767cf9705b05'
}

$root = (New-Item -ItemType Directory -Force $Destination).FullName
$qt = (New-Item -ItemType Directory -Force (Join-Path $root '6.12.1/msvc2022_64')).FullName
$archiver = Join-Path $env:ProgramFiles '7-Zip/7z.exe'
foreach ($module in $checksums.Keys) {
    $package = if ($module -eq 'qtmultimedia') { 'qt.qt6.6121.addons.qtmultimedia.win64_msvc2022_64' } else { $component }
    $file = "$build$module-$platform.7z"
    $archive = Join-Path $root $file
    if (!(Test-Path -LiteralPath $archive)) {
        Invoke-WebRequest "$repository/$package/$file" -OutFile $archive
    }
    if ((Get-FileHash -LiteralPath $archive).Hash -ne $checksums[$module]) {
        throw "Qt archive failed the pinned SHA-256 check: $file."
    }
    & $archiver x $archive "-o$qt" -y -bso0
    if ($LASTEXITCODE -ne 0) { throw "Could not extract $file." }
}

if (!(Test-Path -LiteralPath "$qt/bin/windeployqt.exe")) { throw 'Qt kit is incomplete.' }
"[Paths]`nPrefix=.." | Set-Content -LiteralPath "$qt/bin/qt.conf" -Encoding ascii
"QT_ROOT_DIR=$qt" >> $env:GITHUB_ENV
"$qt/bin" >> $env:GITHUB_PATH
