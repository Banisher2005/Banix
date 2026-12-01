# Banix Driver Signing & VM Development Guide (ADR-5)

## 1. Never Test-Sign on Your Gaming Host
Anti-cheat systems (Vanguard, EAC) refuse to run with `testsigning on`. Always develop and test `banixdrv.sys` inside an isolated Hyper-V VM.

## 2. Hyper-V VM Setup (One-Command Script)
Inside an elevated PowerShell prompt **inside the test VM**:
```powershell
.\scripts\testsign-vm.ps1 -InfPath .\driver\inf\banixdrv.inf
```
This configures `bcdedit /set testsigning on`, disables integrity checks for test builds, enables Driver Verifier for `banixdrv.sys` (HVCI check), and reminds you to reboot the VM.

## 3. Production Attestation Signing (v0.2.0)
1. Acquire an **EV Code-Signing Certificate** (days–weeks lead time).
2. Register a **Microsoft Hardware Dev Center** account using the EV certificate.
3. Build `x64` and `ARM64` WDK driver packages separately (`driver/src/banixdrv.vcxproj`).
4. Run `.\scripts\attest-submit.ps1` to generate the DDF/CAB package (`makecab`) and sign the CAB with your EV cert for Hardware Dev Center attestation upload (Windows 10/11 client).
5. Install the Microsoft-signed INF package via `pnputil /add-driver banixdrv.inf /install` in the v0.2.0 Driver Edition installer.
