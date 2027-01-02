# Security & Code Signing Policy (`ZuPather`)

> **Code Signing Status (Windows):** **Planned / Pending Re-Application** — automated **SignPath Foundation** HSM Authenticode signing is configured in CI, but **not yet active**. Current Windows release binaries are unsigned (verify via SHA-256 checksums and GPG2 signatures). SignPath Foundation attribution applies once approved.

## Code Signing Policy

### Scope of Artifacts

Official release binaries built from public source (`https://github.com/rizkybayuu/ZuPather` / `https://gitlab.com/rizkybayuu/ZuPather`) cover all three supported desktop platforms (**Windows**, **Linux**, and **macOS** — desktop-only, no iOS):

| Platform | Artifact(s) | Signing Authority / Mechanism | Verification Details |
| :--- | :--- | :--- | :--- |
| **Windows** (`x86` WinXP SP3+ / `x64`) | `ZuPather-<tag>-windows-x86-32bit.zip` (`ZuPather.exe` standalone zero-dependency C11 vector path & level composer) | **Planned:** SignPath Foundation (HSM Authenticode — *pending re-application, currently unsigned*); **Active:** SHA-256 + GPG2 `.asc` | Compiled reproducibly from clean-room C11 sources with statically linked `libwebp`, `libzstd`, `zlib`, and `BearSSL`. Verify using `KEYS.asc` (`6CC86944895CFB3EFF3BE21553A09B141189CCAA`). |
| **Linux** (`x86_64`) | `ZuPather-<tag>-linux-x86_64-64bit.tar.gz` (`ZuPather.AppImage`), `SHA256SUMS.txt` | **Sigstore `cosign`** (keyless CI OIDC `.sigstore.json`) + **GPG2** detached signature (`.asc`) | Verified against public CI OIDC identity, `SHA256SUMS.txt`, and GPG fingerprint `6CC86944895CFB3EFF3BE21553A09B141189CCAA`. |
| **macOS** (`x86_64` 10.9+ / `arm64` 11.0+) | `ZuPather-<tag>-macos-<arch>-64bit.tar.gz` (`ZuPather.app`) | **Ad-hoc local signature** (`codesign --sign -`, not Apple Developer ID notarized) + SHA-256 / GPG2 `.asc` | Verify with `codesign --verify --deep --strict ZuPather.app` and `sha256sum -c SHA256SUMS.txt`. |

### Build Provenance

- Every official release binary is compiled exclusively from tagged commits or protected branches on automated **GitLab CI/CD** (`.gitlab-ci.yml`) and **GitHub Actions** (`.github/workflows/build.yml`) pipelines directly from public source in this repository.
- Once SignPath Foundation approval is granted, Windows artifacts will transfer directly from CI build jobs to SignPath HSM without manual local tampering or third-party uploaders.

### Team Roles & Access Control

- **Committer, Reviewer, Approver**: Rizky Bayuu (`@rizkybayuu`)
- Signing tokens (`SIGNPATH_API_TOKEN`, `SIGNPATH_ORGANIZATION_ID`) and GPG keys are stored exclusively as **masked & protected CI/CD Variables/Secrets** and never committed to source control.

### Open-Source & Clean-Room Compliance

- **License**: **GNU General Public License v3.0 (GPLv3)** (see [`LICENSE.md`](LICENSE.md)).
- **No Proprietary Third-Party Binaries**: Neither the repository nor any release package contains retail commercial executables, game `.pak` archives, audio tracks, or proprietary SDKs.
- **No Credential Harvesting / Telemetry**: Binaries contain zero telemetry, zero advertising SDKs, and never read external application credentials from system stores. Network access is strictly limited to user-initiated release update checks against official GitHub/GitLab API endpoints and user-triggered browser links.
- **Privacy Policy**: This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

## Reporting a Vulnerability

Please report security issues, false-positive AV/SmartScreen detections, or build integrity concerns via **GitLab Confidential Issues** (`https://gitlab.com/rizkybayuu/ZuPather/-/issues` with *"This issue is confidential"*) or **GitHub Security Advisories** (`https://github.com/rizkybayuu/ZuPather/security`).
