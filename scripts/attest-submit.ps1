param(
    [ValidateSet("x64", "arm64")]
    [string]$Arch = "x64",
    [string]$DriverOutDir = ".\driver\package",
    [string]$CertThumbprint = ""
)

$ErrorActionPreference = "Stop"

$sys = Join-Path $DriverOutDir "$Arch\banixdrv.sys"
$inf = ".\driver\inf\banixdrv.inf"
if (-not (Test-Path $sys)) {
    throw "Built driver binary not found at $sys. Build with WDK first (see docs/BLOCKERS.md)."
}

$cabDir = Join-Path $DriverOutDir "cab"
New-Item -ItemType Directory -Force -Path $cabDir | Out-Null
$ddf = Join-Path $cabDir "banixdrv_$Arch.ddf"
$cab = Join-Path $cabDir "banixdrv_$Arch.cab"

@"
.OPTION EXPLICIT
.Set CabinetNameTemplate=banixdrv_$Arch.cab
.Set DiskDirectoryTemplate=$cabDir
.Set CompressionType=MSZIP
.Set Cabinet=ON
.Set Compress=ON
"$((Resolve-Path $inf).Path)"
"$((Resolve-Path $sys).Path)"
"@ | Set-Content -Path $ddf -Encoding ASCII

makecab /f $ddf
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($CertThumbprint) {
    signtool sign /sha1 $CertThumbprint /tr http://timestamp.digicert.com /td sha256 /fd sha256 $cab
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} else {
    Write-Warning "No -CertThumbprint provided; CAB created unsigned at $cab. Sign with your EV cert before Hardware Dev Center upload."
}

Write-Host "Attestation CAB ready: $cab"
