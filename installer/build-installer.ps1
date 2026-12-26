param(
    [Parameter(Mandatory)][string]$PackageDir,
    [Parameter(Mandatory)][string]$OutputDir
)

$ErrorActionPreference = 'Stop'
$package = (Get-Item -LiteralPath $PackageDir).FullName
$output = (New-Item -ItemType Directory -Force $OutputDir).FullName
$version = (Get-Item -LiteralPath "$package/EndstoneManager.exe").VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "Unexpected product version $version." }

$compiler = Get-Command ISCC.exe -ErrorAction SilentlyContinue
if ($compiler) {
    $iscc = $compiler.Source
} else {
    $toolRoot = Join-Path $env:RUNNER_TEMP 'endstone-inno-6.7.3'
    New-Item -ItemType Directory -Force $toolRoot | Out-Null
    $download = Join-Path $toolRoot 'innosetup-6.7.3.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/jrsoftware/issrc/releases/download/is-6_7_3/innosetup-6.7.3.exe' -OutFile $download
    if ((Get-FileHash -LiteralPath $download).Hash -ne '9c73c3bae7ed48d44112a0f48e66742c00090bdb5bef71d9d3c056c66e97b732') {
        throw 'Inno Setup archive failed the pinned checksum check.'
    }
    $bootstrap = Start-Process -FilePath $download -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES',
        '/CURRENTUSER', '/NORESTART', '/PORTABLE=1', ('/DIR="' + $toolRoot + '/compiler"')) -WindowStyle Hidden -Wait -PassThru
    if ($bootstrap.ExitCode -ne 0) { throw "Inno Setup bootstrap exited with $($bootstrap.ExitCode)." }
    $iscc = Join-Path $toolRoot 'compiler/ISCC.exe'
}
& $iscc "/DAppVersion=$version" "/DPackageDir=$package" "/DOutputDir=$output" "$PSScriptRoot/EndstoneManager.iss"
if ($LASTEXITCODE -ne 0) { throw 'Installer compilation failed.' }

$setup = Join-Path $output "EndstoneManager-$version-Windows-x64-Setup.exe"
$sandbox = Join-Path $env:RUNNER_TEMP ('endstone-install-test-' + [guid]::NewGuid().ToString('N'))
$program = Join-Path $sandbox 'program'
$data = Join-Path $sandbox 'existing-server'
New-Item -ItemType Directory -Force $data | Out-Null
$fixture = Join-Path $data 'restore-marker.txt'
Set-Content -LiteralPath $fixture -Value 'User server data'
$expected = (Get-FileHash -LiteralPath $fixture).Hash
$env:QT_QPA_PLATFORM = 'offscreen'
$env:QT_PLUGIN_PATH = ''
$env:PATH = "$env:SystemRoot/System32;$env:SystemRoot"
if ($version -eq '1.10.0') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.9.2-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.9.2/EndstoneManager-1.9.2-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '9e0ec0f389df74ebe2e66087be5d0fe336fd5e2c96479b3f165924849fb2348b') {
        throw 'The v1.9.2 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.9.2' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.9.2') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.9.1-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.9.1/EndstoneManager-1.9.1-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '2aa6c05f35fd09baacdb6930b7a84e08bf78e0f5f562e1998d2e5daba4c15b53') {
        throw 'The v1.9.1 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.9.1' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.9.1') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.9.0-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.9.0/EndstoneManager-1.9.0-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '1bbc1cad8a9cbd61007fd0cfe518f1807bdb36d481ff96015036cee7fb002c10') {
        throw 'The v1.9.0 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.9.0' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.9.0') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.8.0-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.8.0/EndstoneManager-1.8.0-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '2364475727146ce4488c5c3e7bba59a3607b9c76e71e27c3a1b68cb244aa2d2b') {
        throw 'The v1.8.0 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.8.0' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.8.0') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.7.2-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.7.2/EndstoneManager-1.7.2-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne 'a3bc028a2af0b0e65b779a9164f47755e8e5dbac67072963c9c3f399d339d0cf') {
        throw 'The v1.7.2 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.7.2' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.4.0') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.3.1-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.1/EndstoneManager-1.3.1-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '07acbd51ea9f4979bbea6a793ed0afb3c876f6da02b9754ec7feb3739a801b8b') {
        throw 'The v1.3.1 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.3.1' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.3.1') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.3.0-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/EndstoneManager-1.3.0-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '5f3b7caee2846e9254f1fad741a608b0b0cb7d3a511c7cf68c3f41ad921040ed') {
        throw 'The v1.3.0 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.3.0' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.3.0') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.2.0-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.2.0/EndstoneManager-1.2.0-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '8bcf4dfce6c73fa96a5f6d8c7be48dcc89e890215c0aef5c7958d438c97396ac') {
        throw 'The v1.2.0 installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.2.0' }
        @{ Path = $setup; Version = $version }
    )
} elseif ($version -eq '1.1.0') {
    $previous = Join-Path $sandbox 'EndstoneManager-1.0.1-Windows-x64-Setup.exe'
    Invoke-WebRequest -UseBasicParsing 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.0.1/EndstoneManager-1.0.1-Windows-x64-Setup.exe' -OutFile $previous
    if ((Get-FileHash -LiteralPath $previous -Algorithm SHA256).Hash -ne '965f136c950a24f97f5a0f7cd2f553dfa45aa54d8c8595c9362085c12be216fb') {
        throw 'The previous stable installer failed the pinned SHA-256 check.'
    }
    $installations = @(
        @{ Path = $previous; Version = '1.0.1' }
        @{ Path = $setup; Version = $version }
    )
} else {
    $installations = @(
        @{ Path = $setup; Version = $version }
        @{ Path = $setup; Version = $version }
    )
}
foreach ($installation in $installations) {
    $result = Start-Process -FilePath $installation.Path -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART',
        ('/DIR="' + $program + '"')) -WindowStyle Hidden -Wait -PassThru
    if ($result.ExitCode -ne 0) { throw "Setup $($installation.Version) exited with $($result.ExitCode)." }
    $installed = Get-Item -LiteralPath "$program/EndstoneManager.exe"
    if ($installed.VersionInfo.ProductVersion -ne $installation.Version) { throw "Expected installed version $($installation.Version)." }
    $result = Start-Process -FilePath "$program/EndstoneManager.exe" -ArgumentList '--release-test' -WindowStyle Hidden -Wait -PassThru
    if ($result.ExitCode -ne 0) { throw "Installed version $($installation.Version) failed its smoke test." }
    if ((Get-FileHash -LiteralPath $fixture).Hash -ne $expected) { throw 'Installation changed external server data.' }
    if (!(Test-Path -LiteralPath "$program/licenses/Qt-LGPL-3.0-only.txt")) { throw 'Installed Qt license is missing.' }
    if (!(Test-Path -LiteralPath "$program/licenses/Qt-6.12.1-upstream-notices.zip")) { throw 'Installed Qt notices are missing.' }
}
$uninstall = Get-ChildItem -LiteralPath $program -Filter 'unins*.exe' | Select-Object -First 1
if (!$uninstall) { throw 'Uninstaller is missing.' }
$result = Start-Process -FilePath $uninstall.FullName -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART') -WindowStyle Hidden -Wait -PassThru
if ($result.ExitCode -ne 0 -or (Test-Path "$program/EndstoneManager.exe") -or
    ((Get-FileHash -LiteralPath $fixture).Hash -ne $expected)) { throw 'Uninstall did not preserve external server data.' }
