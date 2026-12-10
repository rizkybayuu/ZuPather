# Digital Signing, Verification & OS Trust Guide (`ZuPather`)

Guide for configuring automated **SignPath Foundation** HSM Authenticode signing, **GitLab CI/CD** / **GitHub Actions** release pipelines, and OS trust submissions for **ZuPather**.

Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

---

## 1. CI/CD Variables (`GitLab CI/CD` & `GitHub Actions`)

Configure the following secrets/variables in **GitLab** (`Settings -> CI/CD -> Variables`) and/or **GitHub** (`Settings -> Secrets and variables -> Actions`):

| Variable | Visibility / Flags | Required For | Value / How to Generate |
| :--- | :--- | :--- | :--- |
| `SIGNPATH_ORGANIZATION_ID` | Plain / Variable | Windows Authenticode | Organization GUID from `app.signpath.io` after approval |
| `SIGNPATH_API_TOKEN` | Masked + Protected / Secret | Windows Authenticode | Submitter CI API token from SignPath |
| `GPG_PRIVATE_KEY` | Masked + Protected | Linux `.asc` signatures | `gpg --export-secret-keys --armor <KEY_ID> \| base64 -w0` |
| `GPG_KEY_ID` | Plain | Linux `.asc` signatures | 16-char or 40-char GPG key fingerprint |

*(Note: Sigstore `cosign` keyless signing for Linux uses GitLab CI OIDC tokens automatically and requires no secret variables.)*

---

## 2. Windows Trust (`SignPath Foundation` + Microsoft WDSI)

### Step A — Apply to SignPath Foundation (Free Official Authenticode)
1. Apply at **SignPath Foundation**: <https://signpath.org/> (link your **GitHub** / **GitLab** account).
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
Submit every signed release `.exe` at **Microsoft Security Intelligence**: <https://www.microsoft.com/en-us/wdsi/filesubmission>
- Select **Software Developer** -> **Incorrectly detected as malware/PUA**.
- Suggested description:
  ```text
  ZuPather (https://github.com/rizkybayuu/ZuPather) is an open-source GPLv3 vector path editor, SVG/Adobe/Affinity converter, and level layout composer written in C11. It edits user-owned vector project files (.zupath), images, and local level XML/CURV .dat files only upon explicit user action. Zero telemetry, zero external credential reading, and zero background network activity. Built reproducibly in CI from public source and Authenticode-signed via SignPath Foundation.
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
   gpg --verify SHA256SUMS.txt.asc SHA256SUMS.txt
   cosign verify-blob \
     --bundle ZuPather-v0.6.1.2-linux-x86_64-64bit.tar.gz.sigstore.json \
     --certificate-oidc-issuer https://gitlab.com \
     --certificate-identity-regexp "^https://gitlab\.com/rizkybayuu/ZuPather//" \
     ZuPather-v0.6.1.2-linux-x86_64-64bit.tar.gz
   ```
3. Optional **Free Official Linux Store**: submit a **Flatpak** manifest referencing the public source repository to **Flathub** (<https://flathub.org/>) so desktop software centers (GNOME Software / KDE Discover) install verified signed builds automatically.

---

## 4. Platform Support Note (macOS Deprecated)

Starting with **v0.6**, **macOS** support is **deprecated / unsupported** (legacy Cocoa source remains archived in `compat/macos/win32_macos_*` only; no official CI builds or code signing are maintained for macOS).
