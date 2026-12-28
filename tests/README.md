# Tests

Configure with `-DSFIZZ_PLUGINS_TESTS=ON`, build, then run for example:

```bash
ctest --test-dir build/linux -C Release --output-on-failure
```

## Plugins

`lv2_plugin_test` checks what the LV2 plugin does in a small host, and
`lv2_stress_test` uses it from several threads at once. The latter is also
meant to be run with `-fsanitize=thread` and `-fsanitize=address`.

`clap_plugin_test` does both for the CLAP plugin, from which the VST3 and AU
plugins are made.

`load_problems` checks what the core tells the UI about an instrument with missing
samples, mistakes or unsupported opcodes.

`session_loading` checks what the audio thread does while another one loads a session:
it waits for it offline, and what it receives in the meantime wins.

`standalone_test` runs the standalone application without its window, on an audio
device which makes no sound. `midi_test` sends messages to it from a virtual MIDI
device, so it is skipped on Windows, and where there is no MIDI.
`scripts/check-standalone.sh` opens the window.
`x11_event_race` does it on Linux where `xvfb-run` is installed, as if another thread
took the events of the window, as those of the Vulkan driver can.

`key_map` checks what the core tells the UI about the samples on the keyboard: their
keys, velocity layers and round robins. `keyboard_layout` checks that the keys are
drawn with even gaps, at all the zooms. `computer_keyboard` checks the notes that the
letters of the computer keyboard play. `instrument_library` checks how the list of
instruments shows the folders, and its search.

`file_dialog` checks on macOS that the file dialogs open above the window of the
plugin, also when the host keeps it above the others. It needs a screen, and is
skipped without one.

## Saved sessions

These tests check that projects saved with released plugins still open. They
only use the plugins as a host does, so that they keep working when the
implementation behind them is replaced. All the sessions hold the same settings
and refer to `sessions/session.sfz` and `sessions/session.scl`.

| Test | Runs on | Sessions | Checks |
| :--- | :--- | :--- | :--- |
| `vst3_sessions` | all | `sessions/vst3`, one for each version of the state | plugin IDs, parameters (`.params`), session saved again (`.resaved`) |
| `lv2_sessions` | Linux, needs lilv | `sessions/lv2` | plugin URIs, session saved again |
| `au_sessions` | macOS, skipped if the plugin is not installed | `sessions/au` | plugin codes, session saved again |

The VST3 and AU sessions are written by `sessions/make_sessions.py`, following
the layout of the released plugins. **Don't change or remove existing sessions**:
if one doesn't load anymore, neither do the projects of the users.

`vst3_sessions` also checks what the host knows of an instrument: which
controllers are hidden, and the names of the key switches. It then plays
`sessions/program.sfz`, to check that MIDI controllers and program changes, which
are parameters in VST3, reach the instrument.

What the plugins save is allowed to change. In that case, look carefully at the
differences and update the expected VST3 results with:

```bash
build/linux/tests/Release/vst3_sessions_test build/linux/sfizz.vst3 tests/sessions --update
```

`patches` has a fix for clap-validator, which only accepts the locations of
presets that start with `/`, so not those of Windows. The CI builds it with this.
