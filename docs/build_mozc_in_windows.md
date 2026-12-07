# Build Mozkey locally on Windows x64

Run the following commands in PowerShell. The installer is written to
`src/bazel-bin/win32/installer/Mozc64.msi`.

## Setup

### System Requirements

64-bit Windows 10 or later.

### Software Requirements

Building Mozc on Windows requires the following software.

*   [Visual Studio 2022 Community Edition](https://visualstudio.microsoft.com/downloads/#visual-studio-community-2022)
    with the following components.
    *   Windows 11 SDK
    *   MSVC v143 - VS 2022 C++ x64/x86 build tools (Latest)
    *   C++ ATL for latest v143 build tools (x86 & x64)
*   Git for Windows, including Git Bash for preparing the dictionary.
*   CMake, available to the Visual Studio build environment when compiling Qt.
*   Python 3.12 or later.
*   `.NET 6` or later (for `dotnet` command).
*   [Bazelisk](https://github.com/bazelbuild/bazelisk)

> [!TIP] Visual Studio 2026 Community Edition is also supported to build Mozc.
> When both VS 2022 and 2026 are installed, VS 2022 will be used.

> [!NOTE] Bazelisk is a wrapper of [Bazel](https://bazel.build) that allows you
> to use a specific version of Bazel.

### Download the repository from GitHub

```
git clone https://github.com/YukkuriMikan/mozkey.git
cd mozkey
git remote add upstream https://github.com/koyasi777/mozkey.git
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'
cd src
```

Hereafter you can do all the operations without changing directory.

### Check out additional build dependencies

```
python build_tools/update_deps.py
dotnet tool run wix --version
..\tools\dictionary\prepare_daily_dictionary.ps1
python ..\tools\zenz_runtime\runtime_lock.py check-windows-x64
```

The script retrieves the pinned Qt, LLVM, Ninja, MSYS2 and WiX dependencies.

## Build

### Build Qt

```
python build_tools/build_qt.py --release --confirm_license --target_arch=x64
```

If you would like to manually confirm the Qt license, omit the
`--confirm_license` option.

### Build Mozc

Assuming `bazelisk` is in your `%PATH%`, run the following command to build Mozc
for Windows.

```
bazelisk --nowindows_enable_symlinks build --config=oss_windows --config=release_build --platforms=//:windows-x86_64 --noenable_runfiles //:package
```

#### Install Mozc

After building Mozc, run the following command to install it:

```
python build_tools/open.py bazel-bin/win32/installer/Mozc64.msi
```

#### Uninstall Mozc

To Uninstall Mozc, press <kbd>Win</kbd>+<kbd>R</kbd> to open the Run dialog and
type `ms-settings:appsfeatures-app`, run the following command in the terminal:

```
start ms-settings:appsfeatures-app
```

Then, uninstall `Mozc` from the list of installed applications.

## Local checks

From `src`, run the configuration and usage-statistics tests with their data
files available through Bazel runfiles.

```powershell
bazelisk --nowindows_enable_symlinks test --config=oss_windows --config=release_build --enable_runfiles --test_output=errors //config:config_handler_test //config:stats_config_util_test
```

To test the settings dialog with a temporary profile and an offscreen Qt
window, run the following from `src`.

```powershell
$env:PATH = (Resolve-Path third_party/qt/bin).Path + ';' + $env:PATH
$env:QT_PLUGIN_PATH = (Resolve-Path third_party/qt/plugins).Path
bazelisk --nowindows_enable_symlinks test --config=oss_windows --config=release_build --noenable_runfiles --test_output=errors //gui/config_dialog:config_dialog_save_test
```

To run the default Windows test suite, replace the two configuration test
labels in the first command with `//...`.
If Buildifier is installed, run `buildifier -mode=diff -r .` from `src` to
check Bazel file formatting. Run the MSI build command again before following
the [local release checks](../tools/release/README.md) so that `bazel-bin`
points to the release package.

## Merge updates from the parent project

Run these commands from a clean checkout. `origin` points to
`YukkuriMikan/mozkey`, and `upstream` points to `koyasi777/mozkey`.

```powershell
git switch main
git pull --ff-only origin main
git fetch upstream main
git log --oneline main..upstream/main
git merge --no-ff --no-commit upstream/main
```

Check for features that now have an upstream implementation and apply the
[fork's upstream preference](../AGENTS.md#development-workflow).
Review the combined changes and resolve any conflicts, including newly added
workflows or platform-specific build targets. This fork builds Windows x64
locally. After running the build and tests above, commit the merge and push
with `git push origin main`.
