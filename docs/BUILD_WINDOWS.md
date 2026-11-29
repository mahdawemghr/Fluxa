# Building Fluxa on Windows

This is the exact recipe that builds Fluxa (Chiaki-ng + Fluxa additions) on Windows 11 with
MSVC + clang-cl. It follows Chiaki-ng's own CI workflow (`.github/workflows/build-windows-x86.yml`)
with the differences listed under "Deviations". Tested: November 2026, Visual Studio 2022 17.14.

All commands are PowerShell. The scripts live in `fluxa/scripts/windows/`. Build output goes into
folders that are not tracked by git: `vcpkg/`, `deps/`, `libplacebo/`, `SPIRV-Cross/`, `build/`.
Add them to `.git/info/exclude` (local ignore list) if your `.gitignore` does not cover them.

## 1. One-time tool install

| Tool | How |
| --- | --- |
| Visual Studio 2022 Community, workload "Desktop development with C++" **plus** the components "C++ Clang compiler for Windows" and "C++ Clang-cl for v143" | Visual Studio Installer |
| Ninja | `winget install Ninja-build.Ninja` |
| Vulkan SDK (includes shaderc) | `winget install KhronosGroup.VulkanSDK` (then check the version in `env.ps1`) |
| CMake, Git, 7-Zip | any normal install; `7z` must be on PATH |
| Python **3.12** (not 3.14) | `winget install Python.Python.3.12` |

Create the Python environment (outside the repo, default `%USERPROFILE%\fluxa-tools\venv312`,
or set `$env:FLUXA_VENV`):

```powershell
python3.12 -m venv $env:USERPROFILE\fluxa-tools\venv312
& $env:USERPROFILE\fluxa-tools\venv312\Scripts\python.exe -m pip install --upgrade pip setuptools wheel scons protobuf grpcio-tools meson
```

Check the paths at the top of `fluxa/scripts/windows/env.ps1` (Visual Studio edition, Vulkan SDK version).

## 2. Qt 6.12.1

`aqtinstall` cannot read the Qt 6.12 repository layout yet, so a small script downloads the
packages from `download.qt.io`, checks every SHA-256 against Qt's published checksum, and unpacks
them. After running it, move the result into the usual folder layout:

```powershell
& $env:USERPROFILE\fluxa-tools\venv312\Scripts\python.exe -I fluxa\scripts\windows\install_qt.py
$dst = "C:\Qt\6.12.1\msvc2022_64"; New-Item -ItemType Directory -Force $dst | Out-Null
Get-ChildItem C:\Qt -Force | ? { $_.Name -ne '6.12.1' } | Move-Item -Destination $dst
```

## 3. Dependencies and build

Run from the repo root, in this order (each step is a script in `fluxa/scripts/windows/`):

```powershell
git submodule update --init --recursive
git apply --ignore-whitespace --directory=third-party/gf-complete/ scripts/windows-vc/gf-complete.patch

fluxa\scripts\windows\step_vcpkg.ps1        # ~10 min: OpenSSL, SDL2, protobuf, Opus, json-c, ...
```

Prebuilt packages, unpacked into `deps/` (same files the upstream CI uses):

- FFmpeg 9.0: `https://github.com/streetpea/FFmpeg-Builds/releases/download/latest/ffmpeg-n9.0-latest-win64-gpl-shared-9.0.zip`
  (unzip, the folder becomes `deps/`)
- sdl2-compat 2.32.74: `https://github.com/libsdl-org/sdl2-compat/releases/download/release-2.32.74/sdl2-compat-2.32.74-win32-x64.zip`
  (copy `SDL2.dll` and `SDL3.dll` into `deps/bin`)

```powershell
fluxa\scripts\windows\step_spirvcross.ps1   # SPIRV-Cross into deps/
```

shaderc comes from the Vulkan SDK. libplacebo's Meson build needs a `shaderc.pc` file to detect it.
Create `deps/lib/pkgconfig/shaderc.pc`:

```
prefix=C:/VulkanSDK/<your version>
libdir=${prefix}/Lib
includedir=${prefix}/Include

Name: shaderc
Description: Vulkan SDK shaderc (shared)
Version: 2025.1
Libs: -L${libdir} -lshaderc_shared
Cflags: -I${includedir}
```

(The version is declared, not read from the SDK. libplacebo only needs 2019.1 or newer.)

```powershell
fluxa\scripts\windows\step_libplacebo.ps1  # check deps/include/libplacebo/config.h: PL_HAVE_SHADERC and PL_HAVE_VULKAN must be 1
fluxa\scripts\windows\fetch_ncnn.ps1       # optional (M2b frame generation): ncnn + a small clang-cl patch into <repo>\ncnn
fluxa\scripts\windows\step_build.ps1 -Configure -Build
fluxa\scripts\windows\step_deploy.ps1      # collects DLLs and Qt files into build\Fluxa-run (-Dest <folder> for another one)
```

Without `<repo>\ncnn` Fluxa still builds; it just has no frame generation. With it, frame generation is
switched on per run by the environment variable `FLUXA_FRAMEGEN=2x` (off by default).

Offline test of the frame generator, no PS5 needed (copy the exe next to the app's DLLs first):

```powershell
cmake --build build --target fluxa-framegen-test
copy build\gui\fluxa-framegen-test.exe build\Fluxa-run\
$env:QT_FORCE_STDERR_LOGGING=1   # Qt hides its log lines on Windows otherwise
build\Fluxa-run\fluxa-framegen-test.exe build\Fluxa-run\fluxa\models\rife-v4.6
```

Run `build\Fluxa-run\chiaki.exe`. Logs are in `%APPDATA%\Chiaki\Chiaki\log\`.

## Deviations from the upstream CI recipe

1. **vcpkg is the current master**, not the Feb 2024 commit the CI pins. That old vcpkg tool does not
   recognise Visual Studio 17.14 ("Unable to find a valid Visual Studio instance"), and the
   current tool needs a current ports tree. The commit used for the first build was `ba33ef1a`.
2. **shaderc from the Vulkan SDK**, because Google's prebuilt-download link used by the CI is gone.
3. **Qt installed by script** (step 2) because `aqtinstall` 3.3.0 cannot list or install Qt 6.12.
4. Qt's optional `TaskTree` module is not installed. CMake prints a harmless warning about it.
5. **ncnn (frame generation) is built with clang-cl**, which the 2022 ncnn does not fully support. Two
   workarounds: a one-line patch (`fluxa/third-party/rife/ncnn-clang-cl.patch`, applied by `fetch_ncnn.ps1`)
   for the `__cpuid` macro clash, and ncnn's CPU SIMD variants (XOP, AVX-512, runtime dispatch) switched off in
   `fluxa/third-party/rife/CMakeLists.txt`. RIFE runs on the GPU, so the CPU kernels are never used.

## While streaming

`Ctrl+Q` quits cleanly, `Ctrl+O` opens the stream menu, `F11` toggles fullscreen. `Esc` is the PS
button (sent to the console), it does not close the app.

Fluxa additions: `Ctrl+G` turns frame generation on/off live (the AI model loads the first time).
The stats overlay (stream menu) shows the state ("off", "2x", "2x paused (too slow)", "not available")
and the fps going in and out. Frame generation also starts on if `FLUXA_FRAMEGEN=2x` is set.
Scene cuts are detected automatically (threshold: env var `FLUXA_SCENECUT`, 0..1, default 0.45), and
if generation cannot keep up with the stream it switches itself off for 10 s, then 20, 40, 80 s.

## Fluxa UI (M6)

The Fluxa screens live in `fluxa/ui/` (own resource file, `import "qrc:/fluxa/ui"`): theme
(`FluxaTheme`), presets (`FluxaPresets`), the Home screen (`FluxaHome`, replaces upstream's `MainView`
by one line in `gui/src/qml/Main.qml`), the stream menu (`FluxaStreamMenu`, used by both upstream menu
hosts), and the settings panel (`FluxaSettings`). Upstream's other dialogs are untouched and pick up the
new palette from `qtquickcontrols2.conf`.

Settings and per-game profiles are saved as JSON in `%LOCALAPPDATA%\Fluxa\settings.json`.
Sharpening is a libplacebo shader hook (`fluxa/shaders/Sharpen.glsl`); check that it compiles without
running the app: `fluxa\tests\shader_check.ps1 -Shader fluxa\shaders\Sharpen.glsl`.

Checking QML without a PS5:
- Lint (no app needed): `C:\Qt\6.12.1\msvc2022_64\bin\qmllint.exe -I C:\Qt\6.12.1\msvc2022_64\qml -I fluxa\ui fluxa\ui\FluxaHome.qml`
  (warnings about `org.streetpea.chiaking` are expected: that module only exists inside the app).
- Screenshots of the running app: `fluxa\scripts\windows\screenshot.ps1 -Out shot.png -ProcessId <id>`;
  `fluxa\scripts\windows\click.ps1 -ProcessId <id> -X <x> -Y <y>` clicks at a position of such a screenshot.
- The stream menu only exists while streaming; it was previewed with mock data in Qt's `qml.exe`.

## Network test and controls (M7, M10)

**Network tile** (Fluxa settings): tests this PC against a console in about 4 seconds, without a stream:
which connection reaches it (cable or Wi-Fi, link speed), latency, jitter and packet loss from 20 pings,
and an estimate of the path speed from small versus large pings (the console's own port is often the
limit, which this PC's network card cannot show). It then suggests resolution, frame rate and bitrate for
streaming at home; "Use these settings" writes them to Chiaki-ng's local-network settings.
Windows only for now (the system ICMP API); other systems come with M11. Code: `fluxa/src/network_test.cpp`.

A console in rest mode answers pings slowly and unevenly (a real PS5 measured 3 to 105 ms). The test notices
this, skips the speed estimate, caps the bitrate at 30 Mbps and tells the user to wake the console and test
again. Measure any address from the command line (no app needed):
`$env:FLUXA_NET_TEST_ADDRESS='192.168.1.50'; build\Fluxa-m2\fluxa-framegen-test.exe build\Fluxa-m2\fluxa\models\rife-v4.6`

Playing away from home already works in Chiaki-ng through the PSN connection (Config section of its
settings), without opening router ports. The Network tile only points to it.

**Controls tile**: switches for keyboard as controller, mouse as touchpad, start with mic on, microphone
choice, and a button that opens Chiaki-ng's existing controller mapping dialog. The mapping itself is
upstream's; nothing was rebuilt.
