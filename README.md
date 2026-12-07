# Deep Field — free deep space reverb (VST3 / AU / CLAP / LV2)

![Deep Field](docs/deep-field.png)

Deep Field is a free reverb by EtherLiminal for vast, slowly moving ambient spaces: tails from 1.5 seconds to two
minutes, a slow bloom, an octave shimmer that stays on clean octaves, twinkling "star glints" and a freeze. It is
built with [DPF](https://github.com/DISTRHO/DPF) (the `dpf` submodule) for:
- **Windows** (64-bit): VST3. Developed and tested in FL Studio; cross-compiled from Linux or WSL with MinGW.
- **macOS** 10.15 or later, Apple Silicon and Intel in one build: VST3, Audio Unit and CLAP.
- **Linux** (x86_64): VST3, CLAP and LV2.

The Mac and Linux versions are new: GitHub builds and checks them automatically (see [Build](#build)), but they
have not been tried in a DAW yet. The Mac version is not signed by Apple, so macOS blocks it until you allow it (the
README in the download explains how).

**[Download the latest version](https://github.com/etherliminal/deep-field-free-reverb-vst/releases/latest)**:
pick the zip for your system, unzip it and follow the README inside.

Follow EtherLiminal on [YouTube](https://www.youtube.com/@etherliminal) and
[Spotify](https://open.spotify.com/artist/16GgH5ESvGMWz34Mm7M5hu).

Version 1.3.1 (1.3.1: first macOS and Linux versions, no sound changes; 1.3.0: much stronger Movement and Bloom, an
ADSR envelope for the twinkle glints, no stars touching the lettering; 1.2.1: moving Bloom while sound plays no
longer bends the pitch).

| Control | Range | What it does |
|---|---|---|
| Depth | 1.5 s – 120 s (host sees 0–100 %) | Decay time (log). Deeper also sounds more distant. |
| Bloom | 0 – 100 % | How slowly the reverb swells in. The swell: 32 fixed taps (70 ms – 6 s) on the input line feed the diffuser, with an energy spread that rises as u·√(1−u) up to the swell time T = 6 s · bloom² (≈1 s at 40 %, capped at 0.6 × decay), so each sound keeps flowing in, louder and louder; normalised, so the sustained level holds. Also pre-delay 20–300 ms, fewer early reflections, and two cascaded "cloud" FDNs that smooth the swell. The taps never move and a pre-delay change crossfades to a new read tap (80 ms), so moving the knob never bends pitch. After a pluck the tail peaks at 0.3 / 1.7 / 4.4 s for bloom 0 / 40 / 100 % (v1.2.1: 0.3 / 1.1 / 2.0 s). |
| Movement | 0 – 100 % | Pitch-neutral morphing and motion, all on filters and gains: three formant peaks per side sweep (5–7 dB at 100 %), the low / mid / high bands each swell and ebb (up to 8 dB) and wander across the stereo field on their own 4–11 s cycles, the top end's decay breathes, the FDN feedback matrix slowly rotates. Delay modulation is tiny, so no detune. At 100 % the bands swing ~12 dB and the L/R balance ~16 dB over a sustained tail (v1.2.1: 3 and 4 dB). |
| Shimmer | 0 – 100 % | Phase-vocoder octave feedback (phase-locked, so it stays on exact octaves). |
| Shimmer Mode | up / down / up + sub | "Up + sub" keeps the octave up in the loop and adds the octave down as an output layer (see below). |
| Twinkle | 0 – 100 % | Star glints: short pitched grains from the tail, scattered in stereo (density + level). |
| Twinkle Reverb | 0 – 100 % | Sends the glints and their echoes back into the reverb. |
| Twinkle Delay | 60 ms – 1.5 s | Ping-pong echo time for the glints (log). |
| Twinkle Echoes | 0 – 100 % | Echo level and feedback. 0 = no echoes. |
| Twinkle Cutoff | 1.2 – 18 kHz | Low-pass on the glints and echoes (log). |
| Twinkle Interval | octaves / fifths / fourths / thirds | Interval of the glints above the tail (thirds = major third). |
| Twinkle Attack / Decay / Sustain / Release | 1 ms – 2 s / 10 ms – 4 s / 0 – 100 % / 10 ms – 6 s | Each glint's envelope (times log; each glint varies them ±25 % and holds its sustain 30–120 ms). Loudness is normalised for the envelope's length (exponent 0.45), so the knobs shape the glints rather than the layer's level. Glints read up to 8 s of tail; very long envelopes on high glints are squeezed to fit. |
| Freeze | on / off | Holds the tail indefinitely (T60 glides to an hour, all bands flat); the input line is closed at its write end, and shimmer and twinkle sends are muted. Sound already in the line still blooms in. |

The output is 100 % wet. Use your DAW's mix control on an insert (in FL Studio, the per-slot Mix knob), or put it
on a send track.

Parameters 0–3 (Depth, Movement, Shimmer, Twinkle) keep their v1.0/1.1 indexes, so older FL projects reload with the
same knob values; new parameters only ever go on the end (12–15: the twinkle envelope) and start at their defaults.

Why "up + sub" is not up and down both inside the loop: the two paths land back on the same pitch in phase
(f -> 2f -> f), so their gains add coherently, and the energy can circulate inside the band without ever leaving it.
In tests that ran away at high Depth even at a much lower per-path gain. Up-only and down-only chains leave the
band after a few generations and stay stable.

## Build

    git clone --recursive https://github.com/etherliminal/deep-field-free-reverb-vst.git
    cd deep-field-free-reverb-vst

Cloned without `--recursive`? Run `git submodule update --init --recursive` to fetch DPF. Then, in that folder:

| For | Build on | Command | Output in `bin/` |
|---|---|---|---|
| Windows | Linux or WSL, with MinGW-w64 (Debian/Ubuntu: `sudo apt install make g++-mingw-w64-x86-64-win32`) | `make win` | `DeepField.vst3`, `DeepField.clap`, `DeepField.exe` (standalone) |
| Linux | Linux, with g++ and the X11 and OpenGL headers (Debian/Ubuntu: `sudo apt install make g++ pkg-config libgl-dev libx11-dev libxext-dev libxcursor-dev libxrandr-dev`) | `make` | `DeepField.vst3`, `DeepField.clap`, `DeepField.lv2` |
| macOS | A Mac with Xcode or its command line tools (`xcode-select --install`) | `make macos-universal-10.15` | `DeepField.vst3`, `DeepField.component` (AU), `DeepField.clap`, each for Apple Silicon and Intel |

Tests, with the native g++ or clang:

    tests/run_tests.sh [dir] [n]  # offline DSP tests (optionally only section n): levels, RT60, pitch purity,
                                  # shimmer and twinkle modes, freeze, stress, sample rates, automation, CPU, demo WAVs,
                                  # pitch while Bloom moves, 13 Movement depth, 14 Bloom swell timing, 15 twinkle ADSR
    tests/load_test.py bin        # Linux and macOS: loads the built VST3 and CLAP the way a host does
    tests/vst3_validate.sh bin/DeepField.vst3  # Linux and macOS: Steinberg's VST3 validator (the first run fetches
                                               # the VST 3 SDK and builds the validator, which needs CMake)

The Windows build keeps its object files apart from native ones (`build-win/`, and `dpf/build-win/` for DPF's own
library), so Windows and Linux builds can share a checkout. Both write to `bin/`, though, and a Linux build there
replaces the Windows `DeepField.clap`: build one of them elsewhere with `DPF_TARGET_DIR`, e.g.
`make DPF_TARGET_DIR=bin-linux`. `release/make_release.sh` refuses to package a binary built for another platform.

GitHub builds all three on every push (`.github/workflows/build.yml`) and keeps each release zip as a download on
the run's page (Actions tab):
- Linux: built inside an Ubuntu 22.04 container. The plugins need glibc 2.34 or later (the build fails if a newer
  glibc symbol creeps in), and they carry the C++ runtime.
  The zip is then checked on Ubuntu 24.04: load test and Steinberg's validator.
- macOS: built on macOS 15 for Apple Silicon and Intel, and signed ad hoc only, not by Apple. The zip is checked on
  an Apple Silicon and an Intel Mac: signatures, load test, Apple's `auval` on the Audio Unit, Steinberg's
  validator and the DSP tests.
- Windows: cross-compiled with MinGW on Ubuntu 24.04, as above. The zip is checked on Windows Server 2025: load test
  and Steinberg's validator.

To install on Windows, copy the whole `bin/DeepField.vst3` folder into `C:\Program Files\Common Files\VST3\`.
`Install Deep Field.cmd` does that when it sits next to the `DeepField.vst3` folder, and asks for administrator
rights. It works even while FL has the plugin loaded: it renames the in-use binary out of the way. Restart FL to pick
up the new one. The README in each release zip says where the plugins go on macOS and Linux.

## Files

- `DeepFieldDSP.hpp`: the engine. Input line (pre-delay + Bloom swell taps) -> 16-ch diffuser -> two cloud FDNs
  (Bloom) -> 16-line FDN with Hadamard + Givens rotations and 3-band decay -> Movement (formant EQ, then three bands
  with their own swells and pans). Shimmer is `SpectralShifter` (stereo phase
  vocoder, both channels in one complex FFT), Twinkle is the `Twinkle` class. No framework code.
- `DeepFieldPlugin.hpp`: DPF wrapper, parameters (enums for the two modes, boolean Freeze). It flushes denormals
  to zero while processing (SSE on x86, FPCR on 64-bit ARM).
- `DeepFieldUI.cpp`: NanoVG UI (5 orbit knobs, shimmer mode buttons, the twinkle panel with the glint envelope's
  small knobs and curve, freeze, level aura).
- `DeepFieldArt.hpp`: layout constants shared with the UI, and the procedural deep-field background
  (`tests/art_preview.cpp` renders it to an image).
- `Fonts.hpp`: Montserrat (OFL), embedded.
- `macos/Info.plist`: the template for the Mac VST3 and CLAP bundles' Info.plist (identifier and version).
- `dpf/`: DPF, as a git submodule pinned to the commit Deep Field is built and tested with.

## Changing what a control does

Engine mappings live in `Engine::updateBlockCoefs` (e.g. `shimGain`, `twDensity`, `injCloud`, `rotAmt`) and the
per-sample flow in `processBlock`. On the UI side, knobs are `kBig` / `kMini` / `kEnv` and buttons `kPills` in
`DeepFieldUI.cpp`; positions come from `DeepFieldArt.hpp` (`kMainX`, `kMiniX`, ...), which also keeps bright stars
out of those areas. Host-facing names and descriptions are in `initParameter`.

UI note: DPF passes the top-level UI raw window pixels, so the input handlers divide by `inputScale()`.
Without that, knobs can't be grabbed on Windows displays scaled above 100 %.

Dev build for screenshots (Linux or WSLg). It needs pkg-config and the X11 and OpenGL development packages
(Debian/Ubuntu: `pkg-config libgl-dev libx11-dev libxext-dev libxcursor-dev libxrandr-dev`):

    make BUILD_DIR_SUFFIX=-linux DPF_TARGET_DIR=bin-linux CXXFLAGS=-DDEEPFIELD_DEV jack

Then `DEEPFIELD_UI_TEST="60,40,0,0,40,0,0,35,57,30,80,0,30,45,25,53" ./bin-linux/DeepField` sets all 16 values
(parameter order), and `DEEPFIELD_UI_HOVER=<id>` fakes a hover (ids: big knobs 0–4, twinkle knobs 10–13, buttons
20–26, freeze 30, envelope knobs 40–43).

## Demo video

`demo/make_video.sh <sample> <workdir> [out.mp4]` renders the walkthrough video (needs the dev build above and a
display). `demo/demo_video.cpp` holds the whole timeline: which sections play, every knob move, camera move and
caption. It renders the soundtrack through the real engine (a fresh engine per section, crossfaded) and writes a
per-frame script. The dev UI then draws the real plugin face for every frame offscreen at 1920x1080
(`demo/DemoRender.inc`, compiled only with `DEEPFIELD_DEV`). `DEEPFIELD_DEMO_STILLS="f1,f2"` previews single frames.

## Release package

`release/make_release.sh [out-dir] [windows|macos|linux]` zips the plugins in `bin/` for one platform (build them
first; `DEEPFIELD_BIN_DIR` points it at another folder). Each zip holds a "Deep Field <version>" folder with the
plugins, the end-user `release/README.txt` (manual install instructions; there is no installer),
`release/LICENSE.txt` (the MIT License with the experimental, use-at-your-own-risk warning) and
`release/THIRD-PARTY-NOTICES.txt`. The Windows zip has only the VST3, and Windows line endings in its text files.
The script reads the version from `d_version()` and refuses to run unless README.txt names the same version.

README.txt and THIRD-PARTY-NOTICES.txt are templates: lines between `@if windows`, `@if mac`, `@if linux` (or a list,
such as `@if mac linux`) and `@endif` go only into those platforms' zips. Blocks can nest.

THIRD-PARTY-NOTICES.txt holds the exact license texts of everything compiled into the binary. The runtime parts
come from the static link, so check the linker map after toolchain changes. The map needs a relink of the
`build-win` objects with the exact relative `-o` path, because the DLL image base is hashed from that path; that
relink comes out byte-identical to `bin/` apart from three timestamps and the checksum. The Windows binary contains:
- DPF (ISC);
- Pugl (ISC);
- NanoVG and fontstash (zlib);
- stb_truetype and stb_image (public domain / MIT);
- Montserrat (OFL 1.1);
- DPF's built-in DejaVu Sans (Bitstream Vera / Arev). It is linked in even though the UI never draws with it.
- The MinGW-w64 runtime: public domain, ZPL 2.1, and Lucent for gdtoa, which `mingw_pformat`/`snprintf` pull in.
- GCC's libstdc++/libgcc (GPL 3 with the Runtime Library Exception; listed for completeness).

The Mac binaries have the same parts apart from the runtime (Apple's libc++, a system library), plus the CLAP
headers (MIT). The Linux binaries add the CLAP and LV2 headers (MIT; ISC and public domain), DPF's X11 file dialog,
libSOFD (MIT; compiled in, never opened by Deep Field), and the statically linked libstdc++/libgcc.

Update the file if DPF's bundled code changes.

## Store page

`release/store/` holds the store-page files:
- `Store description.txt` has every field: name, one-line summary, description, details and tags. Each paragraph is
  a single line, so it pastes cleanly into web forms.
- `Store description.html` is the same description, formatted, for copying from a browser.
- The cover (1280x720) and thumbnail (600x600).
- Two YouTube thumbnails for an A/B test of the demo video (1280x720). A is the whole plugin under a big title; B
  is the Depth knob at 120 s beside "2-MINUTE REVERB TAILS". Their titles use Montserrat SemiBold, because the UI's
  weights are too thin at thumbnail size: set `DEEPFIELD_FONT_DIR` to a folder that holds
  `montserrat-latin-600-normal.ttf` (not in this repo; the default is `../../assets/fonts`).

The images come from the real UI drawing code:
- In a dev build, `DEEPFIELD_ASSETS=<dir> ./bin-linux/DeepField` writes `<dir>/cover.png` and `<dir>/thumbnail.png`.
  It also writes `youtube_a.png` and `youtube_b.png`. All are rendered at twice the size and scaled down.
  `DEEPFIELD_ASSETS_T` sets the animation time (default 14 s).
- The cover keeps stars off the lettering. Below 100 % size, a faint star about one unit from the "r" of "star
  glints" made it read "stat".
- To do that, the renderer notes the bounds of every text the UI draws (`noteText()`). It then builds the sky
  again with `renderBackground(..., clearText)`, which only skips drawing those stars and never skips a random draw,
  so the rest of the sky is unchanged.
- Since 1.3.0 the plugin does the same: before it first builds its sky it draws the face once just to note where the
  lettering sits (`ensureImages()`), with room for readouts that change length.
- The cover and thumbnail were remade with 1.3.1, and the cover's caption names Windows, Mac and Linux. The YouTube
  thumbnails were made with 1.2.1, like the demo video, and still show its Twinkle panel.

## License

Deep Field's code is released under the [MIT License](LICENSE), © 2026 EtherLiminal. It is experimental software,
provided as is and without warranty: use it at your own risk, and back up your projects.

Third-party parts keep their own licenses: DPF and Pugl (ISC, in the `dpf` submodule), NanoVG and fontstash (zlib),
stb (public domain / MIT), the CLAP and LV2 headers (MIT; ISC), and the Montserrat font embedded in `Fonts.hpp`
(SIL Open Font License 1.1). `release/THIRD-PARTY-NOTICES.txt` has the full license texts of everything compiled
into the plugin.

VST is a trademark of Steinberg Media Technologies GmbH. Mac and macOS are trademarks of Apple Inc.
