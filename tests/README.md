# Tests

Configure with `-DSFIZZ_UI_TESTS=ON`, build, then run for example:

```bash
ctest --test-dir build/linux -C Release --output-on-failure
```

## Plugins of sfizz 2

`sfizz2_lv2_plugin_test` checks what the LV2 plugin does in a small host, and
`sfizz2_lv2_stress_test` uses it from several threads at once. The latter is also
meant to be run with `-fsanitize=thread` and `-fsanitize=address`. The sessions
below are opened with this plugin too, by `sfizz2_lv2_sessions`.

`sfizz2_clap_plugin_test` does both for the CLAP plugin, from which the VST3 and AU
plugins are made. These open the sessions of sfizz 1 in `sfizz2_vst3_sessions` and
`sfizz2_au_sessions`. What they save, a newer version of the same format, is
compared to `sessions/vst3-sfizz2`. The AU plugins of sfizz 1 and 2 have the same
codes, so each AU test is only meaningful when the matching plugin is installed.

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

What the plugins save is allowed to change. In that case, look carefully at the
differences and update the expected VST3 results with:

```bash
build/linux/tests/Release/vst3_sessions_test build/linux/sfizz.vst3 tests/sessions tests/sessions/vst3 --update
build/linux/tests/Release/sfizz2_vst3_sessions_test build/linux/sfizz-2/sfizz.vst3 tests/sessions tests/sessions/vst3-sfizz2 --update
```

`patches` has a fix for clap-validator, which only accepts the locations of
presets that start with `/`, so not those of Windows. The CI builds it with this.
