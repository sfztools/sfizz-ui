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

The core and the UI don't know which format they are in, nor each other. In
CLAP, `ClapPlugin` is between them. In LV2, `Lv2Plugin` and `Lv2Ui` only exchange
messages through the host (see `lv2/Lv2Ids.h`).

## Where to start

1. `core/Types.h`, `core/Host.h` and `core/Core.h`: what the core does, and
   which thread may call each function.
2. `core/Core.cpp`: from `beginCycle` to `schedulePendingWork` for the audio
   thread, then from `work` to `reloadModifiedFiles` for the files. Mistakes here
   give dropouts, crashes or lost settings.
3. `clap/Session.cpp`: what the CLAP, VST3 and AU plugins save in projects. The
   projects of the users depend on it.
4. `clap/ClapPlugin.cpp`: `process`, `handleEvent`, `stateSave` and `stateLoad`.
   Most of the rest answers questions of the host.
5. `lv2/Lv2Plugin.cpp`: `run`, `handleEvent`, `writeChanges`, `save` and
   `restore`.
6. `standalone/App.cpp`: `renderAudio` on the audio thread, `update` on the main one.
7. `ui/EditorHost.h` and `ui/Editor.cpp`, for the UI. Each panel is then a file
   of its own.

## Rules

- The audio thread doesn't allocate, use files, or wait. It only tries to take a
  lock, and does without it if it fails. Offline rendering is the exception.
- `Core::loadMutex_` is taken before `Core::synthMutex_`.
- Never change the parameter IDs, the LV2 port order, the plugin IDs, or how an
  existing version of a session is read. `tests/README.md` tells how this is checked.
- The core and the LV2 plugin stay in C++17, for the toolchain of MOD devices. The
  rest is in C++20.
