# The code of the plugins

| Folder | Contents |
| :--- | :--- |
| `core` | The sampler behind all the formats: threads, files, controls, sessions |
| `clap` | The CLAP plugin. clap-wrapper makes the VST3 and AU plugins from it |
| `lv2` | The LV2 plugin, and its UI which hosts run apart from it |
| `standalone` | The application, a small host for `ClapPlugin` with the audio and MIDI devices |
| `ui` | The window, drawn with Visage. The same for all the formats |
| `platform` | Settings, folders, file dialogs, search for missing files |
| `puredata` | The Pure Data external. It uses the sfizz library directly |

A plugin format translates between its host and two interfaces:

```
host  <->  ClapPlugin or Lv2Plugin  <->  Core        (core/Core.h, calls back core/Host.h)
           ClapPlugin or Lv2Ui      <->  Editor      (ui/Editor.h, calls back ui/EditorHost.h)
```

The core and the UI don't know which format they are in, nor each other: they
only share the types of `sfizz2::model` (`core/Types.h` and
`core/InstrumentDescription.h`), and the UI is built without the synth. In
CLAP, `ClapPlugin` is between them. In LV2, `Lv2Plugin` and `Lv2Ui` only exchange
messages through the host (see `lv2/Lv2Ids.h`).

## Where to start

1. `core/Types.h`, `core/Host.h` and `core/Core.h`: what the core does, and
   which thread may call each function.
2. `core/Core.cpp`: the audio thread, from `beginCycle` to `schedulePendingWork`.
   Mistakes here give dropouts or notes which don't stop.
3. `core/CoreLoading.cpp`: the other threads, from `work` to `setState`. Mistakes
   here give crashes or lost settings.
4. `clap/Session.cpp`: what the CLAP, VST3 and AU plugins save in projects. The
   projects of the users depend on it. `lv2/Lv2State.cpp` does it for LV2.
5. `clap/ClapPlugin.cpp`: `process`, `handleEvent`, `stateSave` and `stateLoad`.
   Most of the rest answers questions of the host. `clap/ClapPluginUi.cpp` and
   `clap/UiQueue.h` link the UI to the audio thread.
6. `lv2/Lv2Plugin.cpp`: `run` and `handleEvent`, then `writeChanges` in
   `lv2/Lv2Output.cpp`.
7. `standalone/App.cpp`: `renderAudio` on the audio thread, `update` on the main one.
8. `ui/EditorHost.h` and `ui/Editor.cpp`, for the UI. Each panel is then a file
   of its own.

## Rules

- The audio thread doesn't allocate, use files, or wait. It only tries to take a
  lock, and does without it if it fails. Offline rendering is the exception.
- Of the functions of `sfizz.h`, those marked RT are for the audio thread, and those
  marked CT for the thread which holds `Core::loadMutex_`. The two can run at the same
  time. The sample rate and the block size only need the audio thread to be stopped.
- The main thread of a host must not wait for files: `ClapPlugin` opens sessions and
  presets in its `Worker`, and `Lv2Plugin` in the worker of the host.
- Never change the parameter IDs, the LV2 port order, the plugin IDs, or how an
  existing version of a session is read. `tests/README.md` tells how this is checked.
- The core and the LV2 plugin stay in C++17, for the toolchain of MOD devices. The
  rest is in C++20.
