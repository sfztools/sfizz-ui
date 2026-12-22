# Visage trial

A small CLAP and LV2 instrument to judge [Visage](https://github.com/VitalAudio/visage)
as the toolkit of the sfizz 2 UI. It is temporary, and separate from the main build.

It has a title bar, two output sliders, 12 controls and a keyboard, and plays
sounds built into sfizz, so it needs no SFZ file. **Dropping an SFZ file only
shows its name.**

## Building

```bash
cmake -S trial/visage -B build/visage-trial -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/visage-trial --target trial_clap trial_lv2 trial_lv2_ui
```

The plugins are in `build/visage-trial/dist`. The "Visage trial" workflow also
builds them for Linux, macOS and Windows.

## Installing

| | CLAP | LV2 |
| :--- | :--- | :--- |
| Linux | `~/.clap` | `~/.lv2` |
| macOS | `~/Library/Audio/Plug-Ins/CLAP` | `~/Library/Audio/Plug-Ins/LV2` |
| Windows | `%LOCALAPPDATA%\Programs\Common\CLAP` | `%APPDATA%\LV2` |

The macOS plugins are not notarized. After copying them, run
`xattr -dr com.apple.quarantine` on both.

## What to try in each host

- Open and close the window several times, and open two instances.
- Resize the window. The layout follows, down to 600 × 400.
- Drag a slider, double-click it to reset it, and record the move as automation.
- Right-click a slider and type a value, then check that the space bar still
  starts the transport of the host.
- Open the menu beside the instrument name.
- Play the keyboard with the mouse, and drag along it.
- Drop an SFZ file on the window.
- Use a high-resolution screen, or two screens with different scales.

## Without Vulkan

Visage needs Vulkan on Linux. Without it, the plugins don't offer a window and
the host shows its own controls. To try it, start the host with
`VK_DRIVER_FILES=/none VK_ICD_FILENAMES=/none`.
