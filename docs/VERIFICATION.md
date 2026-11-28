# Verification, 2026-11-27

Machine: the development workstation, 12th Gen Intel Core i5-12450H (8 cores / 12 threads), Windows,
CPU only (no GPU). Every run was BelowNormal priority and pinned to 4 logical CPUs (affinity
0xF00, the E-cores). Other BelowNormal jobs held the machine at 90-100 % CPU throughout,
so the **timings below are contention-bound and not a clean speed baseline**. Correctness
results don't depend on load.

Toolchain: MSVC 14.51.36231 (Visual Studio 18 Build Tools), static CRT. Reference: NTSE
`parakeet/` at `9f49681`, built here with MSYS2 UCRT64 gcc 16.2.0 using NTSE's own flags
(`-O3 -march=native -mavx2 -mfma -std=c11 -static`). Elfie's NTSE build was
cross-checked as well.

## Third run, 2026-11-27 night: code-review fixes
Build: MSVC 14.51.36231, Release, `/MT /Brepro /fp:precise /arch:AVX2`, 0 warnings. CPU only,
2 E-cores of an i5-12450H at BelowNormal priority on a heavily loaded machine, so timings
below are not a speed measure.

| Check | Result |
|---|---|
| Unit tests, no model | 62 pass, 0 fail (all 51 NTSE reference lines present, same order) |
| Unit tests, with model | 68 pass, 0 fail (all 56 NTSE reference lines present, same order) |
| New tests | 4 malformed safetensors headers via `pk_st_open` and `pk_model_load`, OOM unwind, thread default, model reload |
| NTSE reference units (NTSE build, same machine) | 51/0 and 56/0 |
| Desktop app tests | 42 pass, 0 fail |
| Console harness | 5 pass, 0 fail |
| compare-ntse, 8 WAVs x 1 and 4 threads | 16/16 byte-identical, all exits 0 |
| Encoder dump, 1 vs 4 threads | identical |
| ABI test | exit 0, same texts, 0 events on silence |
| `--stdio` smoke | PASS (PING, FILE equals reference, SIMFILE partials and finals, QUIT) |
| Final CLI rebuild, both samples | byte-identical to reference (`BB81C7FC...18DD9A`, `A4AF25E3...7CAFAA`) |

Imports are unchanged and Windows-only, with no CRT DLLs: the desktop app uses KERNEL32,
ole32, USER32, GDI32, SHELL32, gdiplus, dwmapi and UxTheme; the CLI and DLL use KERNEL32
and ole32; the tests use KERNEL32 (plus USER32 for the desktop tests and harness).

| File | Bytes | SHA-256 |
|---|---|---|
| `EagleEar-C.exe` | 642,560 | `033D8752EC60B3D91B0A570D92CCE6B33745AF7B68CCE5AEB648823A4FB6148C` |
| `eagle_ear_c.exe` | 379,392 | `E3614A54E62E32E2365CC0D8919DD2BBF44D676B538593661F14363873971AC5` |
| `eagle_ear.dll` | 262,144 | `32C16FEB71BDC00B15068086E151BC0E4A913330B93436235578D82EBBAC389D` |
| `eagle_ear_tests.exe` | 256,512 | `9C6F0142B6E9EF0BDA4BF6CD2C60EE959440EBD2EA1DDB05815E12CCFF66CE23` |
| `eagle_ear_abi_test.exe` | 144,384 | `189D85D136A65257D40C9BDD82B3DF1E788983464C9A97D2C8C0FCB83D539CB1` |
| `eagle_ear_gui_tests.exe` | 147,456 | `49BE9B6A1768C688D312E87A029403D8E02DF13214CBF6218DA5AD4963F792A9` |
| `eagle_ear_console_harness.exe` | 171,520 | `E2B1772C30799321C8BF615CF9750F6E559F35D37A8EA25DF8BF367670C8B563` |
| `ee_numdump.exe` | 246,272 | `1E08521BCB8143B4E4AD8A93C75660DD29D816F93CEC98400CFD3BE8A36F56C8` |

Not yet tested: the desktop app by hand, and `--mic` with a real microphone.

## Second run, 2026-11-27 evening: desktop app and `--mic` fix

Same machine, toolchain and conditions as below (BelowNormal, affinity 0xF00, CPU only,
machine heavily loaded by other jobs). Nothing that opens a window was started: the
desktop app was built and inspected but **not launched**, so it still needs JD's play-test.

- **`--mic` stopped at once (cause and fix).** NTSE's `--mic` loop ended on the first
  `poll_line() != 0`. That means a key already waiting in the console (read with
  `_kbhit` + `fgets`, for example the Enter that started the program) or an input that
  isn't a console and is at its end (EOF returns -1) stopped dictation before a word was
  spoken, and nothing was printed. Fix, in `cli/eagle_ear_c.c` only (the core is
  unchanged): the console input buffer is flushed when listening starts; only a fresh
  Enter key-down, read as a raw key event, stops; end of input no longer stops; and
  Ctrl+C, Ctrl+Break or closing the console finish the open phrase. `tests/console_harness.c`
  runs the stop logic (`--enter-test`, with no microphone or model) in a hidden console:
  5/5 PASS. With a stale Enter, the old logic stopped at 0.00 s and the new logic kept
  listening (3.02 s). A fresh Enter 1 s later stopped it at 0.99 s. With a closed input
  pipe, the old logic stopped at 0.00 s and the new logic kept listening (3.01 s).
- **Desktop app `EagleEar-C.exe`:** subsystem 2 (Windows GUI), so there's no console
  window. Imports: `KERNEL32`, `ole32`, `USER32`, `GDI32`, `SHELL32`, `gdiplus`, `dwmapi`,
  `UxTheme`, all part of Windows. No CRT or redistributable DLLs.
- `eagle_ear_gui_tests.exe`: 42/0. These are the No punct / Leet / aLtCaPs cases, with the
  expected strings produced by the widget's Python rules.
- Unit tests: 51/0 without the model and 56/0 with it. The output is line-for-line
  identical to NTSE's gcc build (which is also 56/0).
- Byte-identity at 4 threads: 6/6 inputs identical, covering both model samples, the 8 kHz
  8-bit, 44.1 kHz stereo 24-bit, quiet padded and 77 s inputs. Transcript SHAs are
  unchanged from the first run. The numdump probe is bit-identical (audio, mel, encoder,
  tokens, frame stamps).
- ABI test: the same SHA as the CLI (`BB81C7FC...D18DD9A`). Dictation on silence gives 0
  events. stdio smoke: PASS.
- The core library and every binary built from it alone (`eagle_ear.dll`, the tests,
  `ee_numdump.exe`) have the same SHA-256 as in the first run.

## Imports (dumpbin /dependents)
| Binary | Imports |
|---|---|
| `eagle_ear_c.exe` | `KERNEL32.dll`, `ole32.dll` |
| `eagle_ear.dll` | `KERNEL32.dll`, `ole32.dll` |
| `eagle_ear_abi_test.exe` | `eagle_ear.dll`, `KERNEL32.dll` |
| `eagle_ear_tests.exe`, `ee_numdump.exe` | `KERNEL32.dll` |

They import no `VCRUNTIME*.dll`, `ucrtbase.dll`, `api-ms-win-crt-*.dll` or `msvcp*`.
`ole32.dll` is only for the WASAPI microphone (`CoInitializeEx`, `CoCreateInstance`,
`CoTaskMemFree`, `PropVariantClear`). For comparison, NTSE's gcc build imports `KERNEL32`,
`ole32` and nine `api-ms-win-crt-*` UCRT DLLs.

## Unit tests
| Build | No model | With model folder |
|---|---|---|
| Eagle Ear C (MSVC /MT) | 51 PASS / 0 FAIL | 56 PASS / 0 FAIL |
| NTSE reference (gcc) | 51 PASS / 0 FAIL | 56 PASS / 0 FAIL |

The two outputs are line-for-line identical, including every measured error value and
return code. The 5 extra checks are model dims, the slaney mel fb matching the checkpoint
(3.73e-09), Hann matching the checkpoint (2.38e-07), 1024 tokenizer pieces, and real-vocab
detok.

## Transcript byte-identity (tools/compare-ntse.ps1)
There are 8 inputs, each at 4 threads and 1 thread, so 16 runs. All **16 are byte-identical**
(raw stdout bytes, SHA-256), and every exit code is 0.

| Input | Bytes | SHA-256 of transcript output |
|---|---|---|
| `2086-149220-0033.wav` (LibriSpeech, 7.43 s) | 123 | `BB81C7FC029BFAA2C7BD5596C1A00F2B8F4AECCBF403EE04CA4F19D21D18DD9A` |
| `espeak-test.wav` (7.79 s, 22.05 kHz) | 110 | `A4AF25E3B6A9CFFB79BDA962ACDE085FD046DD9FF1F68D41A8AE482EED7CAFAA` |
| ParakeetLive `libri sample 16k mono.wav` | 123 | `BB81C7FC...` (same text) |
| ParakeetLive `espeak sample 16k mono.wav` | 110 | `A4AF25E3...` (same text) |
| fixture `libri-44k1-stereo-24bit.wav` (resampler, downmix, 24-bit) | 123 | `BB81C7FC...` |
| fixture `libri-quiet-padded.wav` (2 s silence each side, -20 dB) | 123 | `BB81C7FC...` |
| fixture `espeak-slowed-8k-8bit.wav` (8-bit PCM, 8 kHz) | 110 | `181AB5F7255CA19F403D7624771BD1920EED204E8A702FDEFDC0897FA89A43F4` |
| fixture `long-concat-77s.wav` (exercises the 20-30 s chunk cut) | 929 | `2A139432A3E23055164FD041C0606FB79DB79C5C7D01B6E19DC67F68968C5813` |

Both sample transcripts also equal NTSE's NeMo reference texts (`samples\ref\*.txt`), the
same as in NTSE. The ABI test through `eagle_ear.dll`, the CLI, and Elfie's NTSE exe gave
identical output on the two samples
(`AA38F0312030F3EDF4BCCB7960B3D99FAEC89D34FCCE69C2551C27631FEDF0DC`).

**Bit level (tools/ee_numdump.c):** for all 8 inputs at 1 and 4 threads, the decoded audio,
the mel features, the full encoder output, the token ids and the frame stamps hash the same
in the MSVC build and the gcc build. So the two compilers produce bit-identical numerics,
not just the same text.

## Protocol and ABI
- `tests/stdio_smoke.ps1`: READY, PING/PONG, a FILE result equal to the reference, SIMFILE
  live replay giving PARTIALs then a FINAL equal to the reference, STOP/DONE, and QUIT with
  exit 0. **PASS**.
- `eagle_ear_abi_test.exe`: DLL load, `ee_open`, `ee_transcribe_wav` ×2, and a dictation
  object on silence (0 events, level 0.000, speaking 0). **PASS** (exit 0).

## Speed (contention-bound, 4 threads on 4 E-cores, BelowNormal, machine at ~100 %)
`--bench 5` × 2 rounds, ref and Eagle Ear C interleaved:

| Clip | NTSE gcc median / best | Eagle Ear C MSVC median / best |
|---|---|---|
| LibriSpeech 7.43 s | 4.69 s / 1.32 s | 3.61 s / 2.06 s |
| espeak 7.79 s | 4.32 s / 1.69 s | 3.99 s / 2.38 s |

Within this noise the two are at parity. NTSE's published 0.45 s (RTF 0.06) was measured
with 8 threads on an idle machine. A clean speed baseline needs an idle machine and all
cores, which this run did not have.

## Reproducibility
`/Brepro` makes the exe, DLL and import library identical across rebuilds (checked by
building twice). The static `eagle_ear_core.lib` archive is not byte-reproducible because it
stores member timestamps. That doesn't affect the binaries.

## Binaries verified (bin\, /Brepro, MSVC 14.51.36231)
| File | SHA-256 |
|---|---|
| `EagleEar-C.exe` (desktop app, 633,344 bytes) | `9A4B6576BE884FC55E1F0E1A06573DF13C6DCA38B16625FFB210571D51FEC45D` |
| `eagle_ear_c.exe` (with the `--mic` fix) | `8B1C90D6B1420AA2DEFF1926B71C0AE4391975F1B299B4943B60C75B577F1062` |
| `eagle_ear.dll` | `D686F507A88C3D08C02426C053C0C1DC0BBDCF63381376C0FCE22EBA8E4ADAE6` |
| `eagle_ear_tests.exe` | `7C348E284F67988030441F65F930AE68B5160E2BF98087C357409FD4F600D7D7` |
| `eagle_ear_abi_test.exe` | `AA4F484CCBC30A8A6EE4009474F8A1D69D543B16DE5F6DE5F70498F740F006E7` |
| `eagle_ear_gui_tests.exe` | `49BE9B6A1768C688D312E87A029403D8E02DF13214CBF6218DA5AD4963F792A9` |
| `eagle_ear_console_harness.exe` | `E2B1772C30799321C8BF615CF9750F6E559F35D37A8EA25DF8BF367670C8B563` |
| `ee_numdump.exe` | `DE2A8609C3B8C610AFF9CF68A903A5307329719E8C7A1E469A5CC36F0EDF6984` |

The first run's `eagle_ear_c.exe` (before the `--mic` fix) was
`B5B210F590A4472D1DFC252763817C1A8CFBB43F43D11764FA934E21BB44125B`. The full 16-run and
bit-level comparison in the first run used the build just before the icon resource was
added (`30756C5F...8688E49`).
