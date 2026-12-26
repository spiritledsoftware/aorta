# Installs aorta from a GitHub Release on Windows (x64):
#
#   irm https://aorta.spiritledsoftware.com/install.ps1 | iex
#
# Environment variables:
#   AORTA_VERSION      Release tag or version (e.g. v0.1.0 or 0.1.0; default: latest)
#   AORTA_INSTALL_DIR  Target directory for aorta.exe (default: $env:LOCALAPPDATA\Programs\aorta)
#   AORTA_PREFIX       Alternative prefix (installs to <prefix>\bin\aorta.exe if AORTA_INSTALL_DIR is unset)
#   AORTA_BASE_URL     Override release download base URL (requires AORTA_VERSION)
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$docsUrl = "https://aorta.spiritledsoftware.com/docs/getting-started/"

if ($env:OS -ne "Windows_NT") {
    throw "aorta installer: Windows is required (see $docsUrl)"
}

$architecture = if ($env:PROCESSOR_ARCHITEW6432) {
    $env:PROCESSOR_ARCHITEW6432
} else {
    $env:PROCESSOR_ARCHITECTURE
}
if ($architecture -ne "AMD64") {
    throw "aorta installer: unsupported Windows architecture '$architecture' (supported target: x86_64-pc-windows-msvc; see $docsUrl)"
}

$repository = "spiritledsoftware/aorta"
$baseUrlOverride = if ($env:AORTA_BASE_URL) { $env:AORTA_BASE_URL.TrimEnd("/") } else { "" }

if ($env:AORTA_VERSION) {
    $version = $env:AORTA_VERSION
} else {
    if ($baseUrlOverride) {
        throw "aorta installer: AORTA_VERSION must be set when AORTA_BASE_URL is set"
    }
    $headers = @{ "User-Agent" = "aorta-installer" }
    $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$repository/releases/latest" -Headers $headers
    $version = $release.tag_name
}

$version = ($version -replace '^v', '').Trim()
if ($version -notmatch '^[0-9A-Za-z.+-]+$') {
    throw "aorta installer: invalid release version '$version'"
}

$target = "x86_64-pc-windows-msvc"
$pkg = "aorta-v$version-$target"
$archive = "$pkg.zip"
$baseUrl = if ($baseUrlOverride) {
    $baseUrlOverride
} else {
    "https://github.com/$repository/releases/download/v$version"
}

function Fetch-Asset {
    param(
        [Parameter(Mandatory = $true)][string]$Uri,
        [Parameter(Mandatory = $true)][string]$OutFile
    )
    if ($Uri -match '^file://') {
        $localPath = ([Uri]$Uri).LocalPath
        if (-not (Test-Path -LiteralPath $localPath -PathType Leaf)) {
            throw "Local file not found: $localPath"
        }
        Copy-Item -LiteralPath $localPath -Destination $OutFile -Force
    } else {
        Invoke-WebRequest -UseBasicParsing -Uri $Uri -OutFile $OutFile
    }
}

$temp = Join-Path ([IO.Path]::GetTempPath()) ("aorta-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $temp | Out-Null

try {
    $archivePath = Join-Path $temp $archive
    Write-Output "aorta install: downloading $baseUrl/$archive"
    Fetch-Asset -Uri "$baseUrl/$archive" -OutFile $archivePath

    $expected = ""
    $shaPath = "$archivePath.sha256"
    $sumsPath = Join-Path $temp "SHA256SUMS"
    try {
        Fetch-Asset -Uri "$baseUrl/$archive.sha256" -OutFile $shaPath
        $expected = ((Get-Content -Raw -LiteralPath $shaPath).Trim() -split '\s+')[0].ToLowerInvariant()
    } catch {
        try {
            Fetch-Asset -Uri "$baseUrl/SHA256SUMS" -OutFile $sumsPath
            foreach ($line in (Get-Content -LiteralPath $sumsPath)) {
                $trimmed = $line.Trim()
                if (-not $trimmed) { continue }
                $parts = $trimmed -split '\s+', 2
                if ($parts.Length -eq 2) {
                    $fileName = $parts[1].Trim()
                    if ($fileName -eq $archive -or $fileName -eq "*$archive" -or $fileName -eq "./$archive") {
                        $expected = $parts[0].ToLowerInvariant()
                        break
                    }
                }
            }
        } catch {
            throw "aorta installer: couldn't download checksum ($archive.sha256 or SHA256SUMS) from $baseUrl"
        }
    }

    if ($expected -notmatch '^[a-f0-9]{64}$') {
        throw "aorta installer: no valid sha256 entry for $archive"
    }

    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $archivePath).Hash.ToLowerInvariant()
    if ($actual -ne $expected) {
        throw "aorta installer: $archive checksum mismatch: got $actual, expected $expected"
    }

    Expand-Archive -LiteralPath $archivePath -DestinationPath $temp -Force
    $sourceBin = Join-Path $temp "$pkg\bin\aorta.exe"
    if (-not (Test-Path -LiteralPath $sourceBin -PathType Leaf)) {
        throw "aorta installer: $archive does not contain $pkg\bin\aorta.exe"
    }

    if ($env:AORTA_INSTALL_DIR) {
        $installDir = $env:AORTA_INSTALL_DIR
    } elseif ($env:AORTA_PREFIX) {
        $installDir = Join-Path $env:AORTA_PREFIX "bin"
    } elseif ($env:LOCALAPPDATA) {
        $installDir = Join-Path $env:LOCALAPPDATA "Programs\aorta"
    } else {
        throw "aorta installer: LOCALAPPDATA, AORTA_INSTALL_DIR, or AORTA_PREFIX must be set"
    }

    New-Item -ItemType Directory -Force -Path $installDir | Out-Null
    $destination = Join-Path $installDir "aorta.exe"
    Copy-Item -LiteralPath $sourceBin -Destination $destination -Force

    if ([Environment]::OSVersion.Platform -eq [PlatformID]::Win32NT) {
        Unblock-File -LiteralPath $destination -ErrorAction SilentlyContinue
    }

    $global:LASTEXITCODE = 0
    $versionLines = @(& $destination --version)
    $exitCode = if (Test-Path variable:global:LASTEXITCODE) { $global:LASTEXITCODE } else { 0 }
    if ($exitCode -ne 0) {
        throw "aorta installer: $destination failed to run (exit code $exitCode)"
    }
    $installed = if ($versionLines.Count -gt 0) { "$($versionLines[0])".Trim() } else { "aorta" }
    Write-Output "aorta install: installed $installed to $destination"

    $pathEntries = ($env:PATH -split ';') | ForEach-Object { $_.Trim().TrimEnd('\') }
    $normalizedInstallDir = $installDir.Trim().TrimEnd('\')
    if ($pathEntries -notcontains $normalizedInstallDir) {
        Write-Output "aorta install: $installDir is not on your PATH; add it to run aorta directly:"
        Write-Output "  [Environment]::SetEnvironmentVariable('Path', `"$installDir;`" + [Environment]::GetEnvironmentVariable('Path', 'User'), 'User')"
    }
} finally {
    Remove-Item -Recurse -Force -LiteralPath $temp -ErrorAction SilentlyContinue
}
