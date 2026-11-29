# Verify the Windows x64 MSI locally

Build the MSI using the [Windows x64 instructions](../../docs/build_mozc_in_windows.md).
Run these checks in PowerShell from the repository root. Set `$version` to the
public version in `src/version.bzl`. The source identity check uses the current
commit, the YmKey origin and a clean tracked working tree.

```powershell
$version = '1.1.6'
$revision = git rev-parse HEAD
python -B tools/release/verify_source_contract.py --version $version --expected-sha $revision
python -B -m unittest discover -s tools/release/tests -v
python -B -m unittest discover -s tools/zenz_runtime -v
python -B tools/zenz_runtime/runtime_lock.py check-windows-x64
python -B tools/check_no_network_symbols.py
python -B tools/check_no_network_imports.py --root src/bazel-bin
python -B tools/check_no_network_strings.py --root src/bazel-bin
python -B src/win32/custom_action/tip_dll_users_integration_test.py src/bazel-bin/win32/installer/Mozc64.msi
```

After the checks pass, verify the unsigned MSI. This command reads its product
identity, extracts its payload into a temporary directory and verifies the
architecture, runtime, model and license notices. The output directory must
have room for the MSI, and the verifier expects a fresh candidate filename.

```powershell
$out = Join-Path 'dist' $revision
.\tools\release\Verify-WindowsMsiCandidate.ps1 `
    -Repo . -SourceMsi 'src\bazel-bin\win32\installer\Mozc64.msi' `
    -Architecture x64 -ReleaseVersion $version -SourceSha $revision `
    -OutputDirectory $out -EvidenceDirectory $out
```

The output directory contains `Mozkey_vX.Y.Z_windows_x64.msi` and
`candidate-manifest.json` with its SHA-256 and source revision. Before
publishing, review the input provenance and licenses and test installation,
upgrade, Japanese input, Zenz operation and uninstallation on Windows x64.

## Upstream release history

The following gate records the upstream v1.0.0 release process.

## Manual v1.0.0 release promotion gate

Do not promote CI artifacts automatically. Before creating the `v1.0.0` tag or
publishing the Release, record an explicit release-approval decision and check:

1. `main` contains all intended fixes and is frozen for candidate builds.
   Dispatch **both** unsigned candidate workflows from the **same exact SHA**
   with `release_version=1.0.0`; record both run IDs and attempts.
2. Check successful Windows **x64 and ARM64** candidates and their matching
   dictionary provenance, source-contract JSON, MSI/package-identity checks,
   and Windows native installer lifecycle/TSF tests.
3. Check successful macOS **arm64 and Intel** jobs for the **same Universal PKG**;
   confirm `ARTIFACT-CONTRACT.txt`, preinstall audit, runtime audit and digest.
4. Download the **exact versioned MSI/PKG bytes** from their respective runs.
   Check each SHA-256 against the CI evidence and record them in a release
   manifest; rename is permitted only if hashes remain unchanged.
5. Re-run physical install, previous-version upgrade, uninstallation, and
   Japanese/Zenz/UI tests on the new Windows x64 and macOS Apple Silicon
   candidate bytes. Record which Windows ARM64 and Intel macOS checks were CI
   only, and do not claim physical GUI installation without evidence.
6. Review third-party license notices, model and runtime provenance, offline
   checks, documentation, version numbers, and the **unsigned/unnotarized**
   warning. Generate `SHA256SUMS.txt` for precisely the packages to publish.
7. Approve release publication, create `v1.0.0` at the **same source SHA**, and
   manually attach only the audited files:
   `Mozkey_v1.0.0_x64.msi`, `Mozkey_v1.0.0_arm64.msi`,
   `Mozkey_v1.0.0_macos_universal.pkg`, and `SHA256SUMS.txt`.
   Compare the uploaded assets' checksums with the approved release manifest.

**No release on failure:** missing build/audit, mismatched source SHA, altered
package bytes, a failed physical upgrade, or unresolved licensing/signature
status must stop the promotion. Signing-provider approval is separate: if a
future release requires signing, never publish an unsigned fallback on a
signature or verification failure.
