# Agent Guidelines for `sfizz-plugins`

Read [`plugins/README.md`](plugins/README.md) before changing the plugins: it has the
structure and the rules on threads, compatibility and C++ versions. Read
[`BUILDING.md`](BUILDING.md) before changing the build, and
[`CONTRIBUTING.md`](CONTRIBUTING.md) for the style. Update them when they are no
longer true.

**Stop and ask first** if a change would:

- stop an existing project from opening, or change how it sounds. This includes
  every ID, URI, port and parameter which a host may have saved.
- change or remove a file of `tests/sessions`, or expect another result from it.
- drop a plugin format, a platform or a compiler which `BUILDING.md` lists.

Otherwise:

- Put what all the formats need in `plugins/core` or `plugins/ui`, not in one format.
  `ui` must not use the synth: it goes through `EditorHost`.
- VST3 and AU come from the CLAP plugin. Don't write code for them, except as a patch
  of clap-wrapper in `cmake/patches`.
- Fix the engine in the [sfizz](https://github.com/sfztools/sfizz) repository, not
  around it here.
- Run `ctest` with `-DSFIZZ_PLUGINS_TESTS=ON`, and add a test for each bug fixed.
- Do not put links to agent sessions (such as `https://claude.ai/code/session_…` or a
  `Claude-Session` trailer) in commit messages, pull requests or comments.
