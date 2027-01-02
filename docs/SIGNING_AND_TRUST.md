# Digital Signing, Verification & OS Trust Guide (`ZuPather`)

Guide for configuring planned **SignPath Foundation** HSM Authenticode signing, **GitLab CI/CD** / **GitHub Actions** release pipelines, and OS trust verification for **ZuPather** across **Windows**, **Linux**, and **macOS**.

> **Status Note (SignPath Foundation):** **Planned / Pending Re-Application (not yet active).** Automated CI signing jobs are pre-wired and remain gated until the project meets SignPath Foundation's community visibility requirements and re-application is approved. Current Windows release binaries are unsigned and verified via SHA-256 + GPG2 `.asc`.

---

## 1. CI/CD Variables (`GitLab CI/CD` & `GitHub Actions`)

Configure the following secrets/variables in **GitLab** (`Settings -> CI/CD -> Variables`) and/or **GitHub** (`Settings -> Secrets and variables -> Actions`):

| Variable | Visibility / Flags | Required For | Value / How to Generate |
| :--- | :--- | :--- | :--- |
| `SIGNPATH_ORGANIZATION_ID` | Plain / Variable | Windows Authenticode | Organization GUID from `app.signpath.io` after approval |
| `SIGNPATH_API_TOKEN` | Masked + Protected / Secret | Windows Authenticode | Submitter CI API token from SignPath |
| `GPG_PRIVATE_KEY` | Masked + Protected | Linux `.asc` signatures | `gpg --export-secret-keys --armor <KEY_ID> \| base64 -w0` |
| `GPG_KEY_ID` | Plain | Linux `.asc` signatures | `6CC86944895CFB3EFF3BE21553A09B141189CCAA` |

*(Note: Sigstore `cosign` keyless signing for Linux uses GitLab CI OIDC tokens automatically and requires no secret variables.)*

---

## 2. Windows Trust (`SignPath Foundation` — Planned + Microsoft WDSI)

### Step A — SignPath Foundation Re-Application (Planned / Not Yet Active)
> SignPath Foundation is **not yet active** for ZuPather (initial application was deferred pending community visibility / public activity signals). Until approved, official Windows binaries are unsigned and verified via `SHA256SUMS.txt` + GPG2 `.asc`.

1. Apply / re-apply at **SignPath Foundation**: <https://signpath.org/> (link your **GitHub** / **GitLab** account).
2. Submit **`https://github.com/rizkybayuu/ZuPather`** and/or **`https://gitlab.com/rizkybayuu/ZuPather`** (`project_slug: zupather`, `signing_policy_slug: release-signing`).
3. Verify prerequisites already present in this repository:
   - OSI license: [`LICENSE.md`](../LICENSE.md) (GNU GPLv3)
   - Code Signing Policy & attribution: [`SECURITY.md`](../SECURITY.md) & [`README.md`](../README.md)
   - Automated pipelines: [`.gitlab-ci.yml`](../.gitlab-ci.yml) (`gitlab.com/signpath/components/submit-signing-request@1.0.0`) and [`.github/workflows/build.yml`](../.github/workflows/build.yml)
   - Zero third-party commercial binaries or assets; static-only MinGW-w64 / MSVC build with PE Import Table verification.
4. Once approved, configure `SIGNPATH_ORGANIZATION_ID` and `SIGNPATH_API_TOKEN`, push a `v*` tag, and verify the signed output:
   ```powershell
   Get-AuthenticodeSignature .\ZuPather.exe
   ```

### Step B — Clear Microsoft Defender Heuristics (Free WDSI)
Submit every release `.exe` at **Microsoft Security Intelligence**: <https://www.microsoft.com/en-us/wdsi/filesubmission>
- Select **Software Developer** -> **Incorrectly detected as malware/PUA**.
- Suggested description:
  ```text
  ZuPather (https://github.com/rizkybayuu/ZuPather) is an open-source GPLv3 vector path editor, SVG/Adobe/Affinity converter, and level layout composer written in C11. It edits user-owned vector project files (.zupath), images, and local level XML/CURV .dat files only upon explicit user action. Zero telemetry, zero external credential reading, and zero background network activity. Built reproducibly in CI from public source (SignPath Foundation Authenticode signing planned / pending re-application).
  ```

---

## 3. Linux Trust (`ZuPather-<tag>-linux-x86_64-64bit.tar.gz`, `ZuPather.AppImage`, `SHA256SUMS`, GPG2, Sigstore `cosign` & Flathub)

1. Generate `ZuPather.AppImage`, `ZuPather-<tag>-linux-x86_64-64bit.tar.gz`, checksums, GPG2 `.asc` detached signatures, and optional Sigstore bundles in `compat/linux/build/`:
   ```bash
   bash compat/linux/build_linux.sh
   ```
2. Publish your GPG public key (`KEYS.asc` from `gpg --export --armor <KEY_ID> > KEYS.asc`) on the repository/releases so Linux users can verify release downloads in `compat/linux/build/` offline:
   ```bash
   sha256sum -c SHA256SUMS.txt
   gpg --import KEYS.asc && gpg --verify SHA256SUMS.txt.asc SHA256SUMS.txt  # Fingerprint: 6CC86944895CFB3EFF3BE21553A09B141189CCAA
   cosign verify-blob \
     --bundle ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz.sigstore.json \
     --certificate-oidc-issuer https://gitlab.com \
     --certificate-identity-regexp "^https://gitlab\.com/rizkybayuu/ZuPather//" \
     ZuPather-v0.7.2-linux-x86_64-64bit.tar.gz
   ```
3. Optional **Free Official Linux Store**: submit a **Flatpak** manifest referencing the public source repository to **Flathub** (<https://flathub.org/>) so desktop software centers (GNOME Software / KDE Discover) install verified signed builds automatically.

---

## 4. macOS Trust (`ZuPather-<tag>-macos-<arch>-64bit.tar.gz` & Ad-hoc Signing)

Official macOS releases (`ZuPather.app` for **macOS 10.9+ Intel `x86_64`** and **macOS 11.0+ Apple Silicon `arm64`** through **macOS 26 Tahoe**) are built reproducibly via `compat/macos/build_macos.sh` with strict `otool -L` standalone dependency verification and signed locally with an **ad-hoc signature** (`codesign --force --deep --sign -`; Apple Developer ID notarization is not yet configured).

Verify downloaded macOS bundles locally:
```bash
sha256sum -c SHA256SUMS.txt
codesign --verify --deep --strict ZuPather.app
```

If macOS Gatekeeper blocks first launch of a browser-downloaded ad-hoc bundle, clear the quarantine attribute once:
```bash
xattr -dr com.apple.quarantine ZuPather.app
open ZuPather.app
```
