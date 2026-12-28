# Contributing to sfizz

Thanks for considering contributing!
There are actually many things anyone can do, programming-related or music-related.

## Using the software for your projects

One of the best and probably simplest things to do is simply to use sfizz in a number of situations.
There is only so much we can test as far as sfz libraries go, or different hosts for the plugin versions.
If during the course of your usage you find out that sfizz does not behave as it should with respect to what the SFZ spec dictates, or what other players do, please file a bug report.
If there is some feature that would be fantastic for you, feel free to post a feature request in the issues.
This will help us track and remember everything.
Refer to [Filing bugs and feature requests](#filing-bugs-and-feature-requests) for more details.

### Filing bugs and feature requests

When filing a bug, try to be as precise as possible.
Obviously bugs that are easily reproducible are easier to solve.
Tell us your system, your host, and the version of sfizz, which you get by clicking on its logo.

- If sfizz fails to play a library correctly, please give us a link to the library and ideally an example of what you expect. It helps **tremendously** if you can provide a *minimal* example in the form of a simple custom sfz library that pinpoints the problem exactly, along with instruction or midi files to render.
- If the plugin crashes, please try to reproduce and detail everything you did up to the crash, as well as the host and sfz library. It can be really helpful to provide session files, again with a minimal example.
- If the behavior of sfizz is clumsy and annoying, and the user experience feels subpar, please tell us and try to propose some solutions on how it could be improved. As developers, we are viewing and using sfizz in specific ways which may actually be quite far from what users would like, but we're all ears :)

For feature requests, provide details about the expected behavior and possibly example sfz files that will benefit from the new feature.
Note that we aim at implementing the sfz spec as a whole, and possibly some extensions by e.g. ARIA so normally all sfz features should come at some point.

### Using the C or C++ library

Sfizz is liberally licensed and you can freely use it in any project under the term of its license and its dependencies.
We provide a somewhat simple C and C++ API that covers our use cases within plugins mostly, and should be useful.
The API is documented over at the [api] page.
You can find examples of using the C API in the `plugins/puredata` directory, which contains sfizz's Pure Data external,
and in the `plugins/core` directory, which the CLAP and LV2 plugins use.
The code of the plugins is described in [plugins/README.md](plugins/README.md).
In both cases sfizz is built in the plugins as a static library.
The project [sfizz-render] illustrates how one might use sfizz as a shared library through a `make`- and `pkg-config`-based process.

If you use the library, maybe you will have specific needs and requests that could be useful to you.
Be sure to post an issue for this so we can improve the API, especially because we have to queue API changes so it stays a bit stable over time.

## Developing for sfizz

We welcome all code contributions to sfizz, whatever your coding level.
If there is a specific feature you would like, and you are willing to put in the time (and have some form of initial background in modern C++ code), we can mentor you and provide breadcrumbs through the codebase.
We try to keep the public API documented, and most of the internal APIs are also documented, but this can be in flux from time to time.
If you want to add things we encourage you to ask around through an issue, on [Discord], or by email, so that we may be able to guide you and discuss about how and what to implement.

### Handling the repository and its dependencies

Sfizz-plugins uses [CPM.cmake](https://github.com/cpm-cmake/CPM.cmake) to manage external dependencies.
No Git submodules are required — a plain clone is sufficient:

```bash
git clone https://github.com/sfztools/sfizz-plugins.git
cd sfizz-plugins
```

Dependencies (the sfizz library, Visage, clap-wrapper, and others) are downloaded automatically
at CMake configure time. To speed up repeated builds, set the `CPM_SOURCE_CACHE` environment
variable so dependencies are shared across build directories:

```bash
export CPM_SOURCE_CACHE="${HOME}/.cache/CPM"
```

See [BUILDING.md](BUILDING.md) for detailed build instructions and CMake presets.

### Building sfizz from source

[BUILDING.md](BUILDING.md) lists the packages that the plugins need.
The library and its tests, benchmarks and tools are in the [sfizz](https://github.com/sfztools/sfizz) repository.
To try your changes of the library in the plugins, configure them with `-DCPM_sfizz_SOURCE=/path/to/sfizz`.

### Forking and creating pull requests

We do development on the git `main` branch, and the releases are tags of this branch. The version of such a tag must be the one of `CMakeLists.txt`, with a suffix such as `-rc1` for a version before the release.
We mostly avoid directly committing to the `main` branch and go through pull requests and issues for development-related discussion and choices.
Try to have public and private discussion about development, and if such discussions happen on Discord, try to sum them up in a pull request or an issue that we can then refer to.
Obviously, light technical questions can be asked freely in private, but the goal is to open the discussion for everyone to see.

To start contributing, we encourage you to fork this repository on your personal account and clone it locally on your machine
In the clone of your fork, and add the `sfztools` repository as a remote as follows
```bash
# Clone your own fork in a specific directory
git clone https://github.com/MY_GITHUB_NAME/sfizz-plugins.git sfizz-plugins-fork
cd sfizz-plugins-fork
# Add the upstream sfztools remote
git remote add upstream https://github.com/sfztools/sfizz-plugins.git
```
Once done, the contribution process is as follows:

1. Fetch the latest changes from the `upstream` remote, in particular the `main` branch.
2. Checkout the `upstream/main` branch, and immediately checkout to a new local branch to start adding changes
3. Add commits to your local branch
4. Push the local branch to your own fork
5. Go back to Github web interface and create a pull request

In command language, this translates to
```bash
# Fetch the latest status from upstrea
git fetch upstream
# Checkout the upstream main branch
git checkout upstream/main
# Create a new local branch
git checkout -b my-new-contribution
# Do things as usual for git: git add, git commit
# ...
# Once ready, push the branch to your fork. Github will tell you where to go for a pull request from there.
git push --set-upstream origin my-new-contribution
```

### Adding files to the build system

We use CMake for the build system.
Each folder of `plugins/` has its `CMakeLists.txt`, with the list of its files:

- `core`: the synth, and what all the plugins share
- `platform`: settings, folders and dialogs of the system
- `ui`: the user interface, with Visage
- `clap`: the CLAP plugin, from which clap-wrapper makes the VST3 and AU plugins
- `standalone`: the standalone application, which is a host for the CLAP plugin
- `lv2`: the LV2 plugin and the window of its UI. The plugin and `core` stay compatible with C++17.
- `puredata`: the Pure Data external

The dependencies are in `cmake/SfizzPluginsDeps.cmake`.

### Coding style and guidelines

[BUILDING.md](BUILDING.md) gives the C++ standard and the compilers that we support.
All modern C++ guidelines apply, as well as rules related to audio programming:

- Raw pointers are non-owning observers; use `unique_ptr` and `shared_ptr` for owning references, and `std::optional` for nullable/optional/maybe values returned from functions.
- Use move semantics when appropriate.
- Try to use [RAII] wrappers and write them if necessary.
- Avoid allocating memory, calling functions that throw, using system calls, or launching any blocking operation in the audio thread; for sfizz, that means anything that the plugins call when they process the audio and the events.
- Most things in the [CppCoreGuidelines] are good to take, although be careful as many proposed things may break the *no allocation* rule.

You can check the code of the plugins with `scripts/run_clang_tidy.sh`.

We have a `clang-format` coding style that is loosely based on the WebKit style.
We encourage you to use it, as well as `git-clang-format` to format your PR.
If possible, find a plugin for your text editor that handles `.editorconfig` files. Most editors have one.
Some notes :

- Class and type names start by a capital letter and follow the `PascalCase`, function names and variables in the C++ part follow the `camelCase`, and function names and variables in the C part follows a `snake_case` to blend with the surroundings.
- Try to keep names meaningful, and code clear if possible.
- Comment your classes APIs, in a terse and clear way. Comments inside the code are usually not needed *if the code is written clearly with meaningful names*, but if you feel that it's needed please do.
- You can use `_` in front of private variables, but we do not have a consistent naming for these yet.

All these rules are subject to change upon discussion and integration.

### Testing your changes

To build the tests, configure with the `-DSFIZZ_PLUGINS_TESTS=ON` option, and run them with `ctest` in the build directory.
[tests/README.md](tests/README.md) describes them.
If you write anything testable, we encourage you to write the tests.

To actually try your changes in a host, you can make it look for the plugins in your build directory, such as
```bash
env LV2_PATH=$PWD jalv.gtk3 https://sfztools.github.io/plugins/sfizz-2
env CLAP_PATH=$PWD reaper
```
On Linux, you can also link the plugins to the folders which the hosts look into, so that they follow
your builds. Remove the installed ones first, then from the root of the repository:
```bash
mkdir -p ~/.clap ~/.lv2 ~/.vst3
for format in clap lv2 vst3; do
    ln -sfn "$PWD/build/linux/sfizz.$format" ~/.$format/sfizz.$format
done
```

[sfizz-render]: https://github.com/sfztools/sfizz-render
[Discord]: https://discord.gg/3ArE9Mw
[api]: https://sfztools.github.io/sfizz/api/
[RAII]: https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#S-resource
[CppCoreGuidelines]: https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines
