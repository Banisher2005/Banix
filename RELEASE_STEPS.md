# Banix `v0.1.0-preview` Release Steps

All code, tests, installer scripts, GitHub Actions workflows (`.github/workflows/ci.yml`, `.github/workflows/release.yml`), and dry-run release artifacts (`dist-release/`) are ready locally, and local git tag `v0.1.0-preview` points to the verified release commit.

Per project policy, automated engineering stops before `git push` so you stay in control of remote publishing.

## 1. Push `main` and Tag `v0.1.0-preview`

Run from the repository root (`Banix/`):

```powershell
git push -u origin main
git push origin v0.1.0-preview
```

## 2. Watch CI & Release Publication

```powershell
# Monitor both Banix CI and Banix Release workflows on GitHub Actions
gh run list --limit 5
gh run watch
```

When `Banix Release` completes on tag `v0.1.0-preview`, it publishes a GitHub **Pre-release** containing:
- `Banix-Setup-0.1.0-preview.exe`
- `Banix-0.1.0-preview-portable.zip`
- `SHA256SUMS.txt`

## 3. Optional Local Dry-Run Verification Artifacts

Local build artifacts verified during engineering remain in `dist-release/` (ignored by git):
- `dist-release\Banix-Setup-0.1.0-preview.exe`
- `dist-release\Banix-0.1.0-preview-portable.zip`
- `dist-release\SHA256SUMS.txt`

## 4. Remaining Human-Only Checks (Post-Preview / `v0.2.0` Driver Track)

See [`docs/BLOCKERS.md`](docs/BLOCKERS.md) for:
- **H-001:** 30-minute physical hardware + VB-Cable listening soak (`.\scripts\run-m1-hw-soak.ps1`) after enabling desktop microphone privacy access (`ms-settings:privacy-microphone`)
- **H-003 .. H-006:** WDK install, EV certificate / Dev Center registration, Hyper-V VM test-signed verification (`.\scripts\testsign-vm.ps1`), and WHQL attestation submission (`.\scripts\attest-submit.ps1`) for `v0.2.0`
