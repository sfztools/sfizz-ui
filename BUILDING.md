# Building sfizz-ui

This document describes how to build the sfizz UI plugins (LV2, VST3, AU, PureData).

---

## 1. Baseline Requirements

| Requirement | Minimum Supported | Notes |
| :--- | :--- | :--- |
| **CMake** | **3.19+** (`3.21+` for `CMakePresets.json`) | |
| **C++ Standard** | **C++17** | Required by VSTGUI. GCC 9+, Clang 10+, Apple Clang 12+, MSVC 2019 (16.x)+. |
| **Linux** | glibc / musl with C++17 toolchain | X11, cairo, pango, xcb development packages required for UI. |
| **macOS** | **10.15 (Catalina)+** | Supports native and single-pass Universal Binaries (`arm64;x86_64`). |
| **Windows** | **Windows 10+ (MSVC x64 & x86)** | Ninja Multi-Config generator recommended. |

### Dependency Management (`CPM.cmake`)

All external dependencies are managed through [`cmake/CPM.cmake`](cmake/CPM.cmake). No Git submodules are required.

Dependencies fetched via CPM:
- **sfizz** (library, pinned to a commit of `develop`)
- **VSTGUI** (sfztools fork)
- **VST3 SDK** (base, pluginterfaces, public.sdk from steinbergmedia)
- **sfzt_auwrapper** (AU wrapper)
- **stb_image** (image loading)
- **LV2 headers** (plugin specification)
- **PureData headers** (m_pd.h)

Dependencies kept vendored in-tree:
- **color-spaces** (C++ port of GLSL color space functions)
- **ring_buffer** (C++17 ring buffer)
- **ardour LV2 extensions** (lv2_extensions.h)
- **pd.def** (Windows PureData export definitions)

Set `CPM_SOURCE_CACHE` in your environment so dependencies are downloaded once and shared across all build directories:

```bash
export CPM_SOURCE_CACHE="${HOME}/.cache/CPM"
```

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

### Windows (MSVC + Ninja, x64 or x86)
Run from a Visual Studio Developer Prompt (or after `vcvarsall.bat`):
```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64-release --parallel
```
*(Use `windows-x86` for 32-bit Win32 builds.)*

---

## 3. CMake Options

| Option | Default | Description |
| :--- | :--- | :--- |
| `PLUGIN_AU` | `ON` (macOS) | Build Audio Unit plugin |
| `PLUGIN_LV2` | `ON` | Build LV2 plugin |
| `PLUGIN_LV2_UI` | `ON` | Build LV2 plugin UI |
| `PLUGIN_SFIZZ2_LV2` | `OFF` | Build the LV2 plugin of sfizz 2 (in development) in `<build>/sfizz-2/sfizz.lv2` |
| `SFIZZ2_LV2_MOD` | `OFF` | Build it for MOD devices: only the stereo plugin, without the parameters of the controllers |
| `PLUGIN_PUREDATA` | `OFF` | Build PureData external |
| `PLUGIN_VST2` | `OFF` | Build VST2 plugin (unsupported, requires manual VST2 SDK) |
| `PLUGIN_VST3` | `ON` | Build VST3 plugin |
| `SFIZZ_USE_SYSTEM_LV2` | `OFF` | Use system-installed LV2 headers instead of CPM |
| `SFIZZ_USE_SYSTEM_VST3SDK` | `OFF` | Use system-installed VST3 SDK instead of CPM |
| `SFIZZ_USE_SYSTEM_DEPS` | `OFF` | Prefer system packages for CPM dependencies |
| `SFIZZ_UI_TESTS` | `OFF` | Build the tests, see [tests/README.md](tests/README.md) |
| `ENABLE_LTO` | `ON` | Enable Link Time Optimization for Release builds |

---

## 4. Manual Configuration (without presets)

```bash
cmake -S . -B build -G "Ninja Multi-Config" \
    -DPLUGIN_LV2=ON \
    -DPLUGIN_LV2_UI=ON \
    -DPLUGIN_VST3=ON \
    -DPLUGIN_PUREDATA=OFF
cmake --build build --config Release --parallel
```

---

## 5. Platform-Specific Notes

### Linux
Required development packages (Debian/Ubuntu):
```bash
sudo apt-get install \
    libcairo2-dev libfontconfig1-dev libpango1.0-dev \
    libx11-xcb-dev libxcb-cursor-dev libxcb-keysyms1-dev \
    libxcb-util-dev libxcb-xkb-dev libxkbcommon-dev libxkbcommon-x11-dev \
    ninja-build
```

### macOS
The AU plugin requires the CoreAudioUtilityClasses, which are downloaded automatically
at configure time if not present locally.

### Windows
The PureData external requires `pd.def` (provided in-tree) to generate the import library.
The VST2 plugin (unsupported) requires a manual download of the VST2 SDK 2.4.
