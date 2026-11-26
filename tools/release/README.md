# Windows x64 release candidate

The Windows x64 release candidate workflow produces a verified unsigned MSI on
manual dispatch from `main` in `YukkuriMikan/YmKey`. Enter the release version
from `src/version.bzl`. Changes to the release workflow or its tools also run
the source-contract tests on pull requests.

The workflow checks the repository origin, Git revision and installer identity.
A Windows runner generates the daily dictionary and records the SHA-256 hashes
of its files. A second Windows runner checks those inputs, verifies the x64
Zenz runtime and model, builds Qt and packages the MSI. The release job
downloads checksum-verified build dependencies on each run.

## Reviewing the candidate

The MSI verification step reads the installer database and extracts the package
to verify the product identity, version, unsigned status, notices, PE architecture
and pinned payload hashes. Download `Mozkey_vX.Y.Z_windows_x64.msi` and the
verification evidence from the same run. Compare the MSI checksum and source
revision with the candidate manifest. Run the release-tool tests locally with
`python -B -m unittest discover -s tools/release/tests -v`.

Before publishing, review the input provenance and licenses and test installation,
upgrade, Japanese input, Zenz operation and uninstallation on Windows x64.
The evidence records dictionary integrity across jobs and the exact package
bytes. Approval, signing decisions and publication are manual.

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
