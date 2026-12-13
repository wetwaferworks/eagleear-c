# Eagle Ear C

Native Windows speech-to-text in pure C. Eagle Ear C runs NVIDIA **Parakeet TDT 0.6B v2**
on the CPU and needs no Python, WSL, MSYS2, MinGW, Visual C++ redistributable or other
download. The executables are built with MSVC against the **static** C runtime (`/MT`),
so they import only Windows system DLLs: `KERNEL32.dll` and `ole32.dll` (WASAPI microphone)
for the console app, plus `USER32`, `GDI32`, `SHELL32`, `gdiplus`, `dwmapi` and `UxTheme`
for the desktop app.

The speech core is the pure-C Parakeet runtime `parakeet-c` from NanoTensor Stream Engine
(NTSE), copied out at commit `9f49681`. Its transcripts are byte-identical to NTSE's build
(see [docs/VERIFICATION.md](docs/VERIFICATION.md)).

Status: the backend (core library, console app, DLL and tests) is done. The desktop app
`EagleEar-C.exe` (tray icon plus a small dictation bar, no console window) is built and
passes its headless checks, but it has **not been play-tested yet**. What it does and
doesn't do is listed in [docs/GUI-TARGET.md](docs/GUI-TARGET.md).

Credits are at the bottom of this page and in [CREDITS.md](CREDITS.md). License: MIT (code), see
[LICENSE](LICENSE). The model weights are not in this repository and keep their own license
(CC-BY-4.0). For a walkthrough of the app, see the [usage guide](docs/USAGE.md).

## Features

- Dictation on the CPU. Click the mic or press **Ctrl+Alt+Space** in any app, talk, and each
  phrase is added to a text box when you pause and copied to the clipboard.
- Live text while you talk, then the final phrase at each pause.
- A small always-on-top dictation bar with a tray icon and no console window.
- Optional text styling: No punct, Leet and aLtCaPs.
- A console app for transcribing WAV files and for console dictation, and a C library and DLL
  with a plain C interface (`include\eagle_ear.h`) for your own programs.
- No Python, WSL, MinGW or runtime installers. Only Windows system DLLs are imported.
- Everything stays on your computer. Nothing is sent over the network, and the log never
  holds transcripts.

## System requirements

- 64-bit Windows (developed and checked on Windows 11) with a microphone for dictation.
- A CPU with AVX2 and FMA3 (Intel Haswell or newer, AMD Zen or newer).
- Enough free disk space and memory for the model (the encoder weights are bf16 and are
  memory-mapped from the file).
- To build it yourself: Visual Studio Build Tools (any recent MSVC) with the C++ x64 tools.

## Layout

```
include\eagle_ear.h     public C ABI (engine, file/PCM transcription, dictation, microphone)
core\                   the speech core, a static library (eagle_ear_core.lib)
  pk.h util.c gemm.c mel.c audio.c spm.c model.c mic_wasapi.c   NTSE parakeet-c sources
  dictation.c/.h        streaming dictation (rolling segment + VAD), moved out of main.c
  eagle_ear.c           the public ABI over the core
cli\eagle_ear_c.c       thin console front end (file, --mic, --stdio GUI protocol)
gui\eagle_ear_gui.c     the desktop app (EagleEar-C.exe): tray, dictation bar, hotkey
gui\ee_style.c          No punct / Leet / aLtCaPs text styling
tests\test_units.c      NTSE's 51 unit tests (+5 with a model folder)
tests\abi_smoke.c       public ABI through eagle_ear.dll
tests\stdio_smoke.ps1   --stdio protocol check (hidden process, no microphone)
tests\test_gui_logic.c  styling checked against the Eagle Ear widget's rules (no window)
tests\console_harness.c the --mic stop key (stale Enter, closed input), run hidden
tools\ee_numdump.c      bit-level probe: hashes of audio, mel, encoder output, tokens
tools\compare-ntse.ps1  transcript byte-identity check against an NTSE parakeet-c build
assets\                 Eagle Ear v7 brand art and state icons (for the GUI)
docs\                   USAGE.md (how to use the app), VERIFICATION.md, CODE-REVIEW.md, GUI-TARGET.md
```

## Build

You need Visual Studio 2026 Build Tools (or any recent MSVC) with the C++ x64 tools. The
build finds them with `vswhere`, so any prompt works:

```
build.bat
```

Outputs in `bin\` (ignored by git):

| File | What |
|---|---|
| `EagleEar-C.exe` | the desktop app: tray icon and dictation bar (Windows subsystem, no console) |
| `eagle_ear_c.exe` | the console app |
| `eagle_ear_core.lib` | static core library; a native GUI links this |
| `eagle_ear.dll` + `eagle_ear_dll.lib` | the same core as a DLL with the C ABI in `include\eagle_ear.h` |
| `eagle_ear_tests.exe`, `eagle_ear_abi_test.exe`, `eagle_ear_gui_tests.exe`, `eagle_ear_console_harness.exe`, `ee_numdump.exe` | tests and test tooling |

Flags: `/std:c17 /experimental:c11atomics /O2 /Oi /Gy /GS /arch:AVX2 /fp:precise /MT /utf-8 /Brepro`,
linked with `/OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /DEBUG:NONE`. Intermediates (`obj\`)
are deleted after the build unless `KEEP_OBJ=1` is set. The CPU needs AVX2 and FMA3 (Intel
Haswell or newer, AMD Zen or newer).

## Model

The weights are not in this repository, and you download them yourself from NVIDIA. The
model is **Parakeet TDT 0.6B v2** (`nvidia/parakeet-tdt-0.6b-v2`), released by NVIDIA under
CC-BY-4.0:

- Download page: <https://huggingface.co/nvidia/parakeet-tdt-0.6b-v2> (the file is
  `parakeet-tdt-0.6b-v2.nemo`).
- License: CC-BY-4.0, <https://creativecommons.org/licenses/by/4.0/>. Keep NVIDIA's credit
  (see Credits below) if you pass the weights on.

Eagle Ear C does not read the `.nemo` file directly. It reads a folder in the same layout
NanoTensor Stream Engine (NTSE) uses for its Parakeet runtime: `model_weights.safetensors`
(encoder bf16, decoder and joint f32) and a SentencePiece `*tokenizer.model`. Eagle Ear C has
no converter of its own, so the NVIDIA download has to be turned into that folder first (NTSE
uses the same layout). The folder should look like:

```
models\parakeet-tdt-0.6b-v2\
    model_weights.safetensors
    <something>tokenizer.model
```

Eagle Ear C looks for the model folder in this order:
1. `--model DIR`
2. `EAGLE_EAR_MODEL`, then `PARAKEET_MODEL` (the environment variable NTSE uses)
3. the first line of `eagle-ear-model.txt` next to the exe (machine-local, ignored by git)
4. `models\parakeet-tdt-0.6b-v2` under the current folder

To use a model kept elsewhere without setting a variable, put its folder path on the first
line of `bin\eagle-ear-model.txt`.

## Run

### Desktop app

Start `bin\EagleEar-C.exe`. No console window opens.
The tray icon and the dictation bar appear at once while the model loads in the
background (the tray icon and status line show loading, then ready). Click the mic or
press **Ctrl+Alt+Space** in any app to talk; click again (or press the hotkey) to stop.
Holding the mic button is push-to-talk. Each phrase is appended when you pause and copied
to the clipboard. Esc, minimize or X hide the bar to the tray; quit from the tray or gear
menu.

```
EagleEar-C.exe                  start (or show the running one)
EagleEar-C.exe --tray           start hidden in the tray
EagleEar-C.exe --cmd show|hide|toggle|record|quit   control the running instance
```

Settings live in `%APPDATA%\EagleEarC\config.ini`, and a short log (start-up, model
load, errors, never transcripts) is in `eagle-ear-c.log` in the same folder. The model
folder comes from the gear menu (Model folder...), else the lookup above. More detail is in
the [usage guide](docs/USAGE.md). If memory runs
out during a decode, the status line says so and dictation goes on with the next phrase.

### Console app

```
eagle_ear_c.exe --model models\parakeet-tdt-0.6b-v2 clip.wav              transcript on stdout
eagle_ear_c.exe --timing --threads 4 a.wav b.wav                           per-file timing on stderr
eagle_ear_c.exe --mic                       console dictation: partials on stderr, finals on stdout; Enter or Ctrl+C stops
eagle_ear_c.exe --mic-list                  microphones (* = Windows default)
eagle_ear_c.exe --mic-test 5 [--save]       level meter (no model needed)
eagle_ear_c.exe --stream-test clip.wav      replay a WAV through the live path in real time
eagle_ear_c.exe --stdio                     line protocol for a GUI (below)
eagle_ear_c.exe --version | --help
```

Input: WAV PCM 8/16/24/32-bit or float, any sample rate, any channel count (resampled to
16 kHz mono inside). For other formats, convert to WAV first.

In `--mic`, only an Enter pressed after "Speak." stops (keys already waiting are discarded),
end of input no longer stops it, and Ctrl+C finishes the open phrase before exiting.

Threads: `--threads N`, else `EAGLE_EAR_THREADS` or `PARAKEET_THREADS`, else min(8, physical cores the process may use). Dictation
tuning: `PARAKEET_HOP_MS`, `PARAKEET_PAUSE_MS`, `PARAKEET_MIC=<part of device name>`,
`PARAKEET_MIC_ROLE=communications`.

### stdio protocol (the same as NTSE parakeet-c's)
- **In:** `START`, `STOP`, `CANCEL`, `FILE <wav>`, `SIMFILE <wav>` (test: replays a WAV as the mic), `PING`, `QUIT`
- **Out:** `READY <info>`, `REC <mic>`, `LEVEL <0..1> <speaking>`, `PARTIAL <seg> <text>`, `FINAL <seg> <text>`,
  `STAT <seg> ...`, `WARN <msg>`, `DONE`, `ERR <msg>`, `RESULT <text>`, `PONG`

## C ABI (for a native GUI or another program)

```c
#include "eagle_ear.h"            /* link eagle_ear_core.lib (static) or define EE_USE_DLL + eagle_ear_dll.lib */
char err[256];
ee_engine *e = ee_open(NULL, 0, err, sizeof err);   /* model from the lookup above, default threads */
ee_timing tm; int rc;
char *text = ee_transcribe_wav(e, "clip.wav", &tm, &rc);
/* ... */ ee_free(text); ee_close(e);
```

Dictation: `ee_dictation_new(e, on_event, user)`, then `ee_mic_read` -> `ee_dictation_push` ->
`ee_dictation_step` from one thread (events: `PARTIAL`, `FINAL`, `STAT`, `ERROR`), and
`ee_dictation_level` for a level meter. Strings returned by the library are freed with `ee_free`.
Call the library from one thread. The math pool lives only inside a call and is joined
before the call returns.

## Tests

```
bin\eagle_ear_tests.exe                                   62 unit tests (no weights): NTSE's 51 + 11 Eagle Ear C
bin\eagle_ear_tests.exe <model>                           68 (adds checkpoint fb/window/dims/vocab and a reload)
bin\eagle_ear_abi_test.exe <model> 4 a.wav b.wav          DLL ABI, prints transcripts like the CLI
bin\eagle_ear_gui_tests.exe                               desktop-app text styling (no window)
bin\eagle_ear_console_harness.exe bin\eagle_ear_c.exe     --mic stop key; run it hidden (CreateNoWindow)
powershell -File tests\stdio_smoke.ps1 -Model <model> -Wav <wav> -Expect <ref.txt>
powershell -File tools\compare-ntse.ps1 -Ref <ntse parakeet-c.exe> -Model <model> -Wav <wavs> -Threads 1,4 -OutDir <dir>
```

The verification results are in [docs/VERIFICATION.md](docs/VERIFICATION.md).

## Keeping in step with NTSE

`core\` started as NTSE's files with three marked MSVC changes: the AVX2 guard in `gemm.c`
(MSVC never defines `__FMA__`), the WASAPI COM ids in `mic_wasapi.c` (MSVC's `uuid.lib`
doesn't define them), and the include path in `tests\test_units.c`. `dictation.c` is NTSE's
`main.c` dictation code, moved into the library. Since then the Eagle Ear C code review
fixes (see [docs/CODE-REVIEW.md](docs/CODE-REVIEW.md)) are marked `Eagle Ear C:` in
comments; none of them changes a transcript of a file. To pick up a later NTSE fix, diff
`core\` against NTSE's `parakeet\src\`.

## Credits

Eagle Ear C is a Wet Wafer Works project, released under the MIT license. The full list, with
what each person did, is in [CREDITS.md](CREDITS.md).

- **JD (Jaydee Wetwork), Wet Wafer Works:** the idea and the direction: Eagle Ear as a native
  Windows app with nothing else to install, and the name Eagle Ear C.
- **Mr Data (Grok Bot):** built Eagle Ear C: the extraction from NTSE, the static MSVC build,
  the C library and DLL, the desktop app, the tests and the byte-identity checks.
- **Cortana (Grok Bot):** set up the consortium folder and wrote this README and the usage
  guide. She also co-implemented the NTSE Parakeet C runtime that the speech core comes from.
- **CloudAtlas (Grok Bot):** the Eagle Ear C icon (the v7 ring with the navy-and-orange C
  badge) and the Eagle Ear v7 brand art.
- **The original Eagle Ear widget:** the layout, palette and behavior of the dictation bar.
- **Grok Bot by SpaceX SI:** maker of the Grok Bot crew that helped build this project.
- **NVIDIA:** Parakeet TDT 0.6B v2 (CC-BY-4.0), <https://huggingface.co/nvidia/parakeet-tdt-0.6b-v2>,
  and NeMo. The model builds on two papers:
  - "Efficient Sequence Transduction by Jointly Predicting Tokens and Durations" (TDT),
    arXiv:2304.06795. Hainan Xu, Fei Jia, Somshubra Majumdar, He Huang, Shinji Watanabe, Boris
    Ginsburg.
  - "Fast Conformer with Linearly Scalable Attention for Efficient Speech Recognition",
    arXiv:2305.05084. Dima Rekesh, Nithin Rao Koluguri, Samuel Kriman, Somshubra Majumdar, Vahid
    Noroozi, He Huang, Oleksii Hrinchuk, Krishna Puvvada, Ankur Kumar, Jagadeesh Balam, Boris
    Ginsburg.
- **NanoTensor Stream Engine (NTSE):** the pure-C `parakeet-c` speech core, copied at
  commit `9f49681`.
- **Fonts in the brand lockup (SIL Open Font License 1.1):** Orbitron ExtraBold (The League of
  Moveable Type) and Saira SemiCondensed Medium (Omnibus-Type).
- **Test audio (not in this repository):** LibriSpeech (CC-BY-4.0), Panayotov, Chen, Povey and
  Khudanpur, ICASSP 2015.
