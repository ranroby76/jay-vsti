# Jay

**Jay** is Fanan's capture sampler: it hosts up to 8 instrument plugins, captures them key by key
(and velocity layer by velocity layer) into one multisampled instrument, and plays the result with
its sampler engine: filters, envelopes, an LFO modulation matrix, unison, and its effects (drive,
chorus with a SUPER supersaw mode, wah, delay, Grex's reverb and more). Captures are saved as `.frb`
and can be exported as SFZ.

**VST3** and **CLAP** on Windows (x64 and ARM64), macOS (universal) and Linux (x86_64 and
aarch64), and **AU** on macOS.

## Folders

- Settings, the registration and the MIDI LINK map: `%APPDATA%\Fanan\Jay`
  (`~/Library/Fanan/Jay` on a Mac, `~/.config/Fanan/Jay` on Linux).
- Captures, presets and saved MIDI maps: `Documents\Jay`.

## Building

JUCE 9.0.5. JUCE 9 has no CLAP of its own, so CLAP comes from
[clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions).

The CMake file looks for each one in this order: the `-D` flag, then the folder the GitHub workflows
clone into (`libs/`), then the development machine's folder:

- JUCE: `-DJUCE_DIR`, then `libs/JUCE`, then `D:/workspace/JUCE`
- clap-juce-extensions: `-DCLAP_EXTENSIONS_DIR`, then `D:/workspace/clap-juce-extensions-main`, then `libs/CLAP_Extensions`

Jay loads VST 2 instruments as well when the VST 2 SDK is found at `-DJAY_VST2_SDK_PATH`
(default `D:/workspace/vst2sdk`); without it, it loads VST3 (and AU on a Mac) only.

The version is set in one place: `src/Version.h` (`JAY_VERSION`). CMake and the installer read it there;
the workflows' `PLUGIN_VERSION` is kept in step with it by hand.

### Windows

```
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --target Jay_VST3 Jay_CLAP

cmake -B build-arm64 -G "Visual Studio 18 2026" -A ARM64
cmake --build build-arm64 --config Release --target Jay_VST3 Jay_CLAP
```

The output is `build\Jay_artefacts\Release\VST3\Jay.vst3` and `build\Jay_artefacts\Release\CLAP\Jay.clap`
(`build-arm64\...` for ARM64). Nothing is copied into the system's plugin folders.

### Installer (Windows)

`wix\Jay.wixproj` (WiX 5) makes an MSI that puts `Jay.vst3` in `Common Files\VST3` and `Jay.clap` in
`Common Files\CLAP`; the user can leave either one out. Build the plugins first, then:

```
dotnet build wix\Jay.wixproj -c Release -p:Platform=x64
dotnet build wix\Jay.wixproj -c Release -p:Platform=ARM64
```

The installers are `wix\bin\x64\Release\Jay-Setup-x64.msi` and `wix\bin\ARM64\Release\Jay-Setup-ARM64.msi`.
The wizard's pictures (`wix\art\JayDialog.bmp`, `JayBanner.bmp`) are drawn from Jay's and Fanan's logos
by `wix\art\make_art.ps1`; run it again after changing a logo.

### Tests (Windows)

`tests/JayTests.cpp` loads the built `Jay.vst3` through JUCE's VST3 host and `Jay.clap` through CLAP's
own interface, captures a VSTi inside Jay, plays the result, and checks the engine, the effects, the
state and the editor:

```
cmake -B build -DJAY_BUILD_TESTS=ON
cmake --build build --config Release --target JayTests
build\JayTests_artefacts\Release\JayTests.exe <Jay.vst3> <a VSTi to capture> <temp folder> [Jay.clap]
```

### macOS and Linux

These are built on GitHub Actions:

- `.github/workflows/build_mac.yml`: one universal build (Apple Silicon and Intel) of the VST3, AU and
  CLAP. It runs `auval`, then signs, notarizes and staples each bundle when the signing secrets are set,
  and packs a DMG. Without the secrets, it signs ad hoc. The secrets are `MACOS_CERTIFICATE`,
  `MACOS_CERTIFICATE_PASSWORD`, `MACOS_NOTARIZATION_USERNAME`, `MACOS_NOTARIZATION_PASSWORD` and
  `MACOS_NOTARIZATION_TEAM_ID`.
- `.github/workflows/build_linux.yml`: VST3 and CLAP on Ubuntu 24.04, x86_64 and aarch64, packed as a
  `.tar.gz`.

## Plugin identity

The bundle ID is `com.fanan.jay`, the manufacturer code is `Fnan`, the plugin code is `Jayy`, and the
CLAP ID is `com.fanan.jay`.
