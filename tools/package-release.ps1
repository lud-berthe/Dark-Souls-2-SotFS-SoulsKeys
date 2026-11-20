param([string]$Configuration = 'Release')

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$distribution = Join-Path $projectRoot 'dist'
$binaryRoot = Join-Path $projectRoot "build/$Configuration"
$ini = Join-Path $projectRoot 'SoulKeys.ini'
$license = Join-Path $projectRoot 'LICENSE.txt'
$cmake = Get-Content -LiteralPath (Join-Path $projectRoot 'CMakeLists.txt') -Raw
$version = [regex]::Match($cmake, 'project\(SoulKeys VERSION ([0-9.]+)').Groups[1].Value
if (!$version) { throw 'Cannot determine project version.' }

$packages = @(
    @{ Name = 'lazy-loader'; Folder = 'dllMods'; Module = 'SoulKeys.dll' },
    @{ Name = 'asi-loader'; Folder = 'scripts'; Module = 'SoulKeys.asi' }
)
foreach ($package in $packages) {
    $module = Join-Path $binaryRoot $package.Module
    if (!(Test-Path -LiteralPath $module -PathType Leaf)) { throw "Build the module first: $module" }
}

New-Item -ItemType Directory -Path $distribution -Force | Out-Null
foreach ($package in $packages) {
    $archive = Join-Path $distribution "SoulKeys-$version-$($package.Name).zip"
    $temporaryArchive = Join-Path $distribution ([guid]::NewGuid().ToString() + '.tmp')
    $entries = [ordered]@{
        ($package.Module) = Join-Path $binaryRoot $package.Module
        'SoulKeys.ini' = $ini
        'SoulKeys.LICENSE.txt' = $license
    }
    try {
        $zip = [IO.Compression.ZipFile]::Open($temporaryArchive, [IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($entry in $entries.GetEnumerator()) {
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                    $zip, $entry.Value, "$($package.Folder)/$($entry.Key)")
            }
        } finally {
            $zip.Dispose()
        }
        [IO.File]::Move($temporaryArchive, $archive, $true)
    } finally {
        if (Test-Path -LiteralPath $temporaryArchive) {
            Remove-Item -LiteralPath $temporaryArchive -Force
        }
    }
    Get-FileHash -LiteralPath $archive -Algorithm SHA256 | Select-Object Hash, Path
}
