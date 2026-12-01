# Security Policy

## Reporting a Vulnerability

Please **do not** open a public GitHub Issue for security vulnerabilities (including local named-pipe privilege escalation, kernel driver bugs, or installer flaws).

Instead, report privately via GitHub Security Advisories (`Security -> Advisories -> Report a vulnerability`) or open a minimal tracking issue asking maintainers for an encrypted contact channel.

## Supported Scope & Hardening Model

- **Named pipe (`\\.\pipe\banix-control`) & shared memory (`Local\banix-meters`):** Scoped with a current-user DACL restricting client connections and write access to the interactive user SID, plus maximum MessagePack frame validation (`1 MiB`) and parser fuzzing (`IpcProtocolTest`).
- **Virtual Audio Driver (`driver/`, v0.2.0+):** Built with `/INTEGRITYCHECK`, Spectre mitigation, Control Flow Guard, CET compat, and tested under Driver Verifier + HVCI.
- **No-Driver Preview (`v0.1.0-preview`):** Runs strictly in user-mode; does not install kernel drivers or require Administrator privileges when installed per-user (`PrivilegesRequired=lowest`).
