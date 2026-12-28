# Building sfizz-plugins

This document describes how to build the sfizz plugins (CLAP, VST3, AU, LV2, PureData) and the standalone application.

---

## 1. Baseline Requirements

| Requirement | Minimum Supported | Notes |
| :--- | :--- | :--- |
| **CMake** | **3.27+** | clap-wrapper needs it. Only **3.21** without the CLAP, VST3 and AU plugins and the standalone application. |
| **C++ Standard** | **C++20** | Only **C++17**, with GCC 9 or later, for the LV2 plugin without its UI, since this is what the toolchain of MOD devices has. The CI uses the compilers of Ubuntu 26.04, Xcode 26 and Visual Studio 2026. |
| **Linux** | | See the packages below. The UI needs a Vulkan driver to run. |
| **macOS** | **10.15 (Catalina)+** | Supports native and single-pass Universal Binaries (`arm64;x86_64`). The UI needs the Metal compiler. |
| **Windows** | **Windows 10+ (MSVC x64)** | Ninja Multi-Config generator recommended. |

### Dependency Management (`CPM.cmake`)

All external dependencies are managed through [`cmake/CPM.cmake`](cmake/CPM.cmake). No Git submodules are required.

Dependencies fetched via CPM:
- **sfizz** (library, pinned to a commit of `main`)
- **CLAP** and **clap-helpers**
- **clap-wrapper**, with the patches of `cmake/patches`, which makes the VST3 and AU plugins from the CLAP one
- **VST3 SDK** and **AudioUnitSDK**, for clap-wrapper
- **Visage**, with a patch too, and **FreeType** (UI), and **glslang**, **SPIRV-Cross** and the **Vulkan headers**
  (on Linux, unless they are installed), which Visage downloads itself
- **miniaudio** and **libremidi** (audio and MIDI devices of the standalone application)
- **LV2 headers** (plugin specification)
- **PureData headers** (m_pd.h)

Dependencies kept vendored in-tree:
- **ardour and MOD LV2 extensions** (lv2_extensions.h, mod-hmi.h)
- **pd.def** (Windows PureData export definitions)

Set `CPM_SOURCE_CACHE` in your environment so dependencies are downloaded once and shared across all build directories:

```bash
export CPM_SOURCE_CACHE="${HOME}/.cache/CPM"
```

### Building without a network

The archives `sfizz-<version>-source.tar.gz` of the releases have the dependencies in the
folder `external`, and use them by default: nothing is downloaded. The archives that GitHub
makes ("Source code") don't have them. Two cases still need a network:

- GCC 9, for which another version of Abseil is downloaded.
- Cross-compiling with the UI, where Visage builds its shader compiler apart. Set
  `VISAGE_SHADER_COMPILER` to one which is already built.

`scripts/package-source.sh` makes this archive from the last commit, and the CI builds it
without a network.

---

## 2. Standard Development (`CMakePresets.json`)

Presets use `Ninja Multi-Config`, allowing `Release`, `Debug`, and `RelWithDebInfo` builds to coexist in a single build directory.

### Linux
```bash
cmake --preset linux
cmake --build --preset linux-release -j
```

### macOS (Native or Universal Binary `arm64;x86_64`)
```bash
# Universal Binary
cmake --preset macos-universal
cmake --build --preset macos-universal-release -j

# Host-arch only
cmake --preset macos
cmake --build --preset macos-release -j
```

### Windows (MSVC + Ninja, x64)
Run from a Visual Studio Developer Prompt (or after `vcvarsall.bat`):
```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64-release --parallel
```

---

## 3. CMake Options

| Option | Default | Description |
| :--- | :--- | :--- |
| `PLUGIN_AU` | `ON` (macOS) | Build Audio Unit plugin |
| `PLUGIN_CLAP` | `ON` | Build CLAP plugin |
| `PLUGIN_LV2` | `ON` | Build LV2 plugin |
| `PLUGIN_LV2_UI` | `ON` | Build LV2 plugin UI |
| `PLUGIN_LV2_MOD` | `OFF` | Build the LV2 plugin for MOD devices: only the stereo plugin, without its UI and the parameters of the controllers |
| `PLUGIN_PUREDATA` | `OFF` | Build PureData external |
| `PLUGIN_VST3` | `ON` | Build VST3 plugin |
| `SFIZZ_PLUGINS_STANDALONE` | `ON` | Build the standalone application (not with `PLUGIN_LV2_MOD`) |
| `SFIZZ_USE_SYSTEM_LV2` | `OFF` | Use system-installed LV2 headers instead of CPM |
| `SFIZZ_USE_SYSTEM_DEPS` | `OFF` | Prefer system packages for CPM dependencies |
| `SFIZZ_PLUGINS_TESTS` | `OFF` | Build the tests, see [tests/README.md](tests/README.md) |
| `SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY` | `OFF` | Only download the dependencies of all the plugins, to fill `CPM_SOURCE_CACHE` |
| `ENABLE_LTO` | `ON` | Enable Link Time Optimization for Release builds |

---

## 4. Manual Configuration (without presets)

```bash
cmake -S . -B build -G "Ninja Multi-Config" \
    -DPLUGIN_CLAP=ON \
    -DPLUGIN_LV2=ON \
    -DPLUGIN_LV2_UI=ON \
    -DPLUGIN_VST3=ON \
    -DPLUGIN_PUREDATA=OFF
cmake --build build --config Release --parallel
```

### Only the LV2 plugin, without a UI

Such as for a MOD device. It needs neither X11 nor Visage:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DPLUGIN_CLAP=OFF -DPLUGIN_VST3=OFF -DPLUGIN_LV2_MOD=ON
cmake --build build --parallel
```

### Installation

On Linux and macOS, `cmake --install build --config Release` installs what was built, and the
target `uninstall` removes it. The folders can be changed with `CMAKE_INSTALL_PREFIX`,
or `CLAP_PLUGIN_INSTALL_DIR`, `LV2_PLUGIN_INSTALL_DIR` and so on.

---

## 5. Platform-Specific Notes

### Linux
Required development packages (Debian/Ubuntu):
```bash
sudo apt-get install \
    build-essential cmake git ninja-build \
    libasound2-dev libdbus-1-dev libfontconfig1-dev libx11-dev libxcb1-dev \
    libxcb-present-dev libxcursor-dev libxrandr-dev
```

The tests also need `liblilv-dev`, or `lilv-devel` on Fedora.

On Fedora:
```bash
sudo dnf install \
    gcc-c++ libstdc++-static cmake git ninja-build \
    alsa-lib-devel dbus-devel fontconfig-devel libX11-devel libxcb-devel \
    libXcursor-devel libXrandr-devel
```

The binaries need the glibc of the system which builds them, or a later one. To run on
older distributions, the CI builds the ones for the users on AlmaLinux 8 (glibc 2.28) with
GCC 14, for x86_64 and arm64, see the job `build_for_linux_portable`. Leave
`SFIZZ_USE_SYSTEM_DEPS` off for such builds. `scripts/check-dependencies.sh` checks that
the plugins only need the libraries which come with the system, on the three systems.

The file dialogs are those of the desktop portal (`xdg-desktop-portal`), or else
`zenity` or `kdialog`. Without the headers of D-Bus, only the latter two are used.

The standalone application plays through PulseAudio (which PipeWire replaces), ALSA or
JACK, and receives MIDI from ALSA. It loads these libraries when it runs. Without the
headers of ALSA, it has no MIDI.

### macOS
The shaders of the UI need the Metal compiler, which recent versions of Xcode don't
include. Download it with `xcodebuild -downloadComponent MetalToolchain`.

### Windows
The runtime of Visual C++ is linked statically, so that there is nothing to install with the
plugins. Set `CMAKE_MSVC_RUNTIME_LIBRARY` for another one.

The PureData external requires `pd.def` (provided in-tree) to generate the import library.
