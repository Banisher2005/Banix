param(
    [string]$InfPath = ".\driver\inf\banixdrv.inf",
    [switch]$ConfirmInsideVm
)

$ErrorActionPreference = "Stop"

if (-not $ConfirmInsideVm) {
    Write-Warning "Safety guard: NEVER run test-signing on your gaming host (Vanguard/EAC will fail)."
    Write-Host "Re-run inside your isolated Hyper-V VM with: .\scripts\testsign-vm.ps1 -ConfirmInsideVm"
    exit 1
}

Write-Host "Enabling test signing and Driver Verifier (HVCI flags) inside VM..."
bcdedit /set testsigning on
verifier /flags 0x0200083F /driver banixdrv.sys

if (Test-Path $InfPath) {
    Write-Host "Installing test-signed driver INF: $InfPath"
    pnputil /add-driver $InfPath /install
} else {
    Write-Warning "Driver INF/binary not built yet ($InfPath). Install WDK 10.0.26100.0+ first."
}

Write-Host "Done. Reboot the VM to apply testsigning and Driver Verifier."
