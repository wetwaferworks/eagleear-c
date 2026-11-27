# Eagle Ear C

Native Windows speech-to-text in pure C. Eagle Ear C runs NVIDIA **Parakeet TDT 0.6B v2**
on the CPU and needs no Python, WSL, MSYS2, MinGW, Visual C++ redistributable or other
download. The executables are built with MSVC against the **static** C runtime (`/MT`),
so they import only Windows system DLLs (`KERNEL32.dll`, plus `ole32.dll` for the WASAPI
microphone).

The speech core is the pure-C Parakeet runtime `parakeet-c` from NanoTensor Stream Engine
(NTSE), copied out at commit `9f49681`. Its transcripts are byte-identical to NTSE's build
(see [docs/VERIFICATION.md](docs/VERIFICATION.md)).

Status: the backend (core library, console app, DLL and tests) is done. The GUI front end
is on hold until JD decides on it. The feature target is in [docs/GUI-TARGET.md](docs/GUI-TARGET.md).

Credits are in [CREDITS.md](CREDITS.md). License: MIT (code). The model weights are not in
this repository and keep their own license (CC-BY-4.0).

## Layout

```
include\eagle_ear.h     public C ABI (engine, file/PCM transcription, dictation, microphone)
core\                   the speech core, a static library (eagle_ear_core.lib)
  pk.h util.c gemm.c mel.c audio.c spm.c model.c mic_wasapi.c   NTSE parakeet-c sources
  dictation.c/.h        streaming dictation (rolling segment + VAD), moved out of main.c
  eagle_ear.c           the public ABI over the core
cli\eagle_ear_c.c       thin console front end (file, --mic, --stdio GUI protocol)
tests\test_units.c      NTSE's 51 unit tests (+5 with a model folder)
tests\abi_smoke.c       public ABI through eagle_ear.dll
tests\stdio_smoke.ps1   --stdio protocol check (hidden process, no microphone)
tools\ee_numdump.c      bit-level probe: hashes of audio, mel, encoder output, tokens
tools\compare-ntse.ps1  transcript byte-identity check against an NTSE parakeet-c build
assets\                 Eagle Ear v7 brand art and state icons (for the GUI)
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
| `eagle_ear_c.exe` | the console app |
| `eagle_ear_core.lib` | static core library; a native GUI links this |
| `eagle_ear.dll` + `eagle_ear_dll.lib` | the same core as a DLL with the C ABI in `include\eagle_ear.h` |
| `eagle_ear_tests.exe`, `eagle_ear_abi_test.exe`, `ee_numdump.exe` | tests and test tooling |

Flags: `/std:c17 /experimental:c11atomics /O2 /Oi /Gy /GS /arch:AVX2 /fp:precise /MT /utf-8 /Brepro`,
linked with `/OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /DEBUG:NONE`. Intermediates (`obj\`)
are deleted after the build unless `KEEP_OBJ=1` is set. The CPU needs AVX2 and FMA3 (Intel
Haswell or newer, AMD Zen or newer).

## Model

The weights are not in this repository. You need a Parakeet TDT 0.6B v2 folder with
`model_weights.safetensors` (encoder bf16, decoder and joint f32) and `*_tokenizer.model`,
which is the same extract NTSE uses. Upstream: <https://huggingface.co/nvidia/parakeet-tdt-0.6b-v2>
(CC-BY-4.0).

Eagle Ear C looks for the model folder in this order:
1. `--model DIR`
2. `EAGLE_EAR_MODEL`, then `PARAKEET_MODEL` (the environment variable NTSE uses)
3. the first line of `eagle-ear-model.txt` next to the exe (machine-local, ignored by git)
4. `models\parakeet-tdt-0.6b-v2` under the current folder

On TheWorkstation, the model is at `D:\models\parakeet-tdt-0.6b-v2`.

## Run

```
eagle_ear_c.exe --model D:\models\parakeet-tdt-0.6b-v2 clip.wav           transcript on stdout
eagle_ear_c.exe --timing --threads 4 a.wav b.wav                           per-file timing on stderr
eagle_ear_c.exe --mic                       console dictation: partials on stderr, finals on stdout, Enter stops
eagle_ear_c.exe --mic-list                  microphones (* = Windows default)
eagle_ear_c.exe --mic-test 5 [--save]       level meter (no model needed)
eagle_ear_c.exe --stream-test clip.wav      replay a WAV through the live path in real time
eagle_ear_c.exe --stdio                     line protocol for a GUI (below)
eagle_ear_c.exe --version | --help
```

Input: WAV PCM 8/16/24/32-bit or float, any sample rate, any channel count (resampled to
16 kHz mono inside). For other formats, convert to WAV first.

Threads: `--threads N`, else `EAGLE_EAR_THREADS` or `PARAKEET_THREADS`, else min(8, CPUs). Dictation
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
`ee_dictation_step` from one thread (events: `PARTIAL`, `FINAL`, `STAT`), and
`ee_dictation_level` for a level meter. Strings returned by the library are freed with `ee_free`.
Call the library from one thread. The math pool lives only inside a call and is joined
before the call returns.

## Tests

```
bin\eagle_ear_tests.exe                                   51 unit tests (no weights)
bin\eagle_ear_tests.exe D:\models\parakeet-tdt-0.6b-v2    56 (adds checkpoint fb/window/dims/vocab)
bin\eagle_ear_abi_test.exe <model> 4 a.wav b.wav          DLL ABI, prints transcripts like the CLI
powershell -File tests\stdio_smoke.ps1 -Model <model> -Wav <wav> -Expect <ref.txt>
powershell -File tools\compare-ntse.ps1 -Ref <ntse parakeet-c.exe> -Model <model> -Wav <wavs> -Threads 1,4 -OutDir <dir>
```

The results of the first verification run are in [docs/VERIFICATION.md](docs/VERIFICATION.md).

## Keeping in step with NTSE

`core\` keeps NTSE's files as they are, apart from three marked MSVC changes: the AVX2
guard in `gemm.c` (MSVC never defines `__FMA__`), the WASAPI COM ids in `mic_wasapi.c`
(MSVC's `uuid.lib` doesn't define them), and the include path in `tests\test_units.c`.
`dictation.c` is NTSE's `main.c` dictation code, moved into the library. To pick up a later
NTSE fix, diff `core\` against NTSE's `parakeet\src\`.
