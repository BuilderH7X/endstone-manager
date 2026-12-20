$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$root = Join-Path $env:RUNNER_TEMP 'windows-updater'
$source = Join-Path $root 'source'
$metadata = Join-Path $root 'metadata'
$evidence = Join-Path $env:RUNNER_TEMP 'updater-evidence'
New-Item -ItemType Directory -Path $source, $metadata, $evidence | Out-Null

$archive = Join-Path $root 'source.zip'
git archive --format=zip -o $archive 9f7ef82e8649e23bfc601b1f05f9d61bac5aaed8
Expand-Archive -LiteralPath $archive -DestinationPath $source
python "$PSScriptRoot/overlay.py" $source
$release = gh api repos/BuilderH7X/endstone-manager/releases/tags/v1.3.0
"[$release]" | Set-Content -Encoding utf8NoBOM "$metadata/release.json"
Invoke-WebRequest 'https://github.com/BuilderH7X/endstone-manager/releases/download/v1.3.0/SHA256SUMS' -OutFile "$metadata/SHA256SUMS"

$env:QT_ROOT = $env:QT_ROOT_DIR
$env:PATH = "$env:QT_ROOT_DIR/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'offscreen'
$env:ENDSTONE_SKIP_STARTUP_UPDATES = '1'
Push-Location $source
try {
    cmake --preset windows-msvc -DENDSTONE_RELEASE_BUILD=ON
    cmake --build --preset windows-release --parallel --target EndstoneManager
} finally {
    Pop-Location
}
$app = "$source/build/msvc/Release/EndstoneManager.exe"

foreach ($mode in 'Windows Portable', 'Windows Installer') {
    $profile = Join-Path $evidence ($mode -replace ' ', '-')
    New-Item -ItemType Directory -Path $profile | Out-Null
    if ($mode -eq 'Windows Installer') {
        # Route detection uses this marker. The separate installer acceptance test runs Inno Setup.
        New-Item -ItemType File -Path "$source/build/msvc/Release/unins000.dat" | Out-Null
    }
    $log = Join-Path $profile 'application.log'
    $arguments = @('--stage3-test', '--portable-live-driver', "`"$metadata`"", "`"$profile`"")
    $process = Start-Process -FilePath $app -ArgumentList $arguments -RedirectStandardError $log -WindowStyle Hidden -Wait -PassThru
    Get-Content -LiteralPath $log
    if ($process.ExitCode -or -not (Select-String -LiteralPath $log -SimpleMatch "Installation mode: $mode" -Quiet)) {
        throw "$mode native transfer verification failed."
    }
}
