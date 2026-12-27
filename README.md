# sfizz

[![build actions]](https://github.com/sfztools/sfizz-ui/actions)
[![build obs]](https://build.opensuse.org/package/show/home:sfztools:sfizz:develop/sfizz)
[![Discord Badge Image]](https://discord.gg/3ArE9Mw)

CLAP, VST3, AU, LV2 and Pure Data plugins and a standalone application, using the [sfizz](https://github.com/sfztools/sfizz/) library.<br/>
Please check [our website] for more details, or [our wiki] for further information.

<img src="screenshot.png" width="775" alt="The sfizz plugin with an organ: its controls, key switches and keyboard">

## Using sfizz

Load the plugin in any host for [CLAP], VST3, AU or [LV2], such as [Ardour], [Carla] or REAPER,
or play an instrument from a MIDI keyboard, or the letters of the computer keyboard, with the standalone application.
Our [releases] have:

- **Windows** 10 or later, 64-bit only: an installer, and an archive to put the plugins where you want.
- **macOS** 10.15 or later, for Intel and Apple Silicon: an installer.
- **Linux** with glibc 2.28 or later: archives for x86_64 and for 64-bit ARM, such as on the
  Raspberry Pi 4 and 5. The window needs a Vulkan driver. There are also packages for several
  distributions over at [OBS].
- The source code with all its dependencies, in the archive which ends with `-source`.

The installers are not signed. On macOS, after trying to open it, allow it in System Settings >
Privacy & Security. On Windows, SmartScreen may warn about it.

The [nightly release] has the same for the development version.
On any operating system, you might prefer to [build from source]!

To play SFZ files in your own program, use the [sfizz library](https://github.com/sfztools/sfizz/) and its [API] for C and C++.

## Contributing to sfizz

There are actually many things anyone can do, programming-related or music-related.
Please check out the [CONTRIBUTING] document for information about filing bug reports or feature requests,
and helping the development of sfizz.

## Donating to sfizz

Sfizz and the work in the SFZ tools organization is purely driven by hobbyists
who choose to use their free time to benefit this project.
We firmly believe in the honesty and goodwill of users as a whole,
and we want to promote a healthy relationship to software and to the cost of producing quality software.

No financial return is explicitly required from using sfizz in any shape.
However, if you feel that sfizz produces value for you or your products,
and if you find that your financial situation allows for it, we put together ways to donate to the project.
You are never compelled to do so, the [CONTRIBUTING] file contains different ways to contribute.

In all of sfizz's governance model, we strive to live in the open.
Finances are no different, and we put in place a process so that the use of donations
is as transparent as possible through our [Open Collective].
We invite you to check out the [GOVERNANCE] file to see how the organization is governed and how are donations handled.

## Dependencies and licenses

sfizz is licensed under the [BSD 2-Clause license](LICENSE).
Other than the sfizz library and its dependencies, the plugins and the application use:

- [Visage] by Matt Tytel, licensed under the MIT license. It uses [glslang] and [SPIRV-Cross]
  to compile its shaders during the build.
- [FreeType], licensed under the FreeType License
- [clap-wrapper] and [CLAP] by the free-audio project, licensed under the MIT license
- [VST3 SDK] by Steinberg, licensed under the MIT license
- [AudioUnitSDK] by Apple, licensed under the Apache License 2.0
- [LV2] headers, with the extensions of Ardour and MOD, licensed under the ISC license
- [Pure Data] headers by Miller Puckette and others, licensed under the Standard Improved BSD License
- [miniaudio] by David Reid, in the public domain or licensed under the MIT No Attribution license
- [libremidi] by Jean-Michaël Celerier, licensed under the BSD 2-Clause license, with parts of
  RtMidi and ModernMidi under the MIT and BSD 2-Clause licenses
- [IBM Plex] by IBM, licensed under the SIL Open Font License 1.1


[CONTRIBUTING]:          CONTRIBUTING.md
[GOVERNANCE]:            GOVERNANCE.md
[LV2]:                   https://lv2plug.in/
[Visage]:                https://github.com/VitalAudio/visage/
[clap-wrapper]:          https://github.com/free-audio/clap-wrapper/
[CLAP]:                  https://cleveraudio.org/
[miniaudio]:             https://github.com/mackron/miniaudio/
[libremidi]:             https://github.com/celtera/libremidi/
[IBM Plex]:              https://github.com/IBM/plex/
[glslang]:               https://github.com/KhronosGroup/glslang/
[SPIRV-Cross]:           https://github.com/KhronosGroup/SPIRV-Cross/
[FreeType]:              https://freetype.org/
[VST3 SDK]:              https://github.com/steinbergmedia/vst3sdk/
[AudioUnitSDK]:          https://github.com/apple/AudioUnitSDK/
[Pure Data]:             https://puredata.info/
[our website]:           https://sfztools.github.io/sfizz/
[our wiki]:              https://sfztools.github.io/sfizz-wiki/
[releases]:              https://github.com/sfztools/sfizz-ui/releases/
[nightly release]:       https://github.com/sfztools/sfizz-ui/releases/tag/nightly
[Carla]:                 https://kx.studio/Applications:Carla
[Ardour]:                https://ardour.org/
[API]:                   https://sfztools.github.io/sfizz/api/
[Open Collective]:       https://opencollective.com/sfztools
[build from source]:     BUILDING.md
[Discord Badge Image]:   https://img.shields.io/discord/587748534321807416?label=discord&logo=discord
[build actions]:         https://github.com/sfztools/sfizz-ui/actions/workflows/build.yml/badge.svg?branch=develop
[build obs]:             https://build.opensuse.org/projects/home:sfztools:sfizz:develop/packages/sfizz/badge.svg
[OBS]:                   https://software.opensuse.org/download.html?project=home%3Asfztools%3Asfizz&package=sfizz
