param([Parameter(Mandatory)][string]$Destination)
$ErrorActionPreference = 'Stop'
$base = Join-Path $PSScriptRoot '..'
$docs = Join-Path $Destination 'docs'
$noticeAssets = Join-Path $Destination 'licenses'
New-Item -ItemType Directory -Force $docs, $noticeAssets | Out-Null
foreach ($name in @('LICENSE','NOTICE','BRANDING.md','THIRD-PARTY-NOTICES.txt','CHANGELOG.md','README.md')) {
    Copy-Item -LiteralPath (Join-Path $base $name) -Destination $Destination
}
Copy-Item -Path (Join-Path $base 'licenses/*') -Destination $noticeAssets
foreach ($name in @('redistribution.md','installation.md','compatibility.md')) {
    Copy-Item -LiteralPath (Join-Path $base "docs/$name") -Destination $docs
}
Copy-Item -LiteralPath (Join-Path $base 'resources/artwork/ATTRIBUTION.md') -Destination (Join-Path $noticeAssets 'project-artwork.md')
Copy-Item -LiteralPath (Join-Path $base 'resources/audio/ATTRIBUTION.md') -Destination (Join-Path $noticeAssets 'project-audio.md')
Copy-Item -LiteralPath (Join-Path $base 'resources/fonts/ATTRIBUTION.md') -Destination (Join-Path $noticeAssets 'project-fonts.md')
if ($env:QT_ROOT_DIR -and (Test-Path "$env:QT_ROOT_DIR/sbom")) {
    Copy-Item -LiteralPath "$env:QT_ROOT_DIR/sbom" -Destination $Destination -Recurse
}
