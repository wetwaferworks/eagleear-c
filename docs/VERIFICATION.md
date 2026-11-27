# Verification, 2026-11-27 (first baseline)

Machine: TheWorkstation, 12th Gen Intel Core i5-12450H (8 cores / 12 threads), Windows,
CPU only (no GPU). Every run was BelowNormal priority and pinned to 4 logical CPUs (affinity
0xF00, the E-cores). Other BelowNormal jobs held the machine at 90-100 % CPU throughout,
so the **timings below are contention-bound and not a clean speed baseline**. Correctness
results don't depend on load.

Toolchain: MSVC 14.51.36231 (Visual Studio 18 Build Tools), static CRT. Reference: NTSE
`parakeet/` at `9f49681`, built here with MSYS2 UCRT64 gcc 16.2.0 using NTSE's own flags
(`-O3 -march=native -mavx2 -mfma -std=c11 -static`). Elfie's NTSE build
(`build\elfie\pk\parakeet-c.exe`) was cross-checked as well.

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
| `eagle_ear_c.exe` (with the Eagle Ear C icon and version resource) | `B5B210F590A4472D1DFC252763817C1A8CFBB43F43D11764FA934E21BB44125B` |
| `eagle_ear.dll` | `D686F507A88C3D08C02426C053C0C1DC0BBDCF63381376C0FCE22EBA8E4ADAE6` |
| `eagle_ear_tests.exe` | `7C348E284F67988030441F65F930AE68B5160E2BF98087C357409FD4F600D7D7` |
| `eagle_ear_abi_test.exe` | `AA4F484CCBC30A8A6EE4009474F8A1D69D543B16DE5F6DE5F70498F740F006E7` |
| `ee_numdump.exe` | `DE2A8609C3B8C610AFF9CF68A903A5307329719E8C7A1E469A5CC36F0EDF6984` |

The full 16-run and bit-level comparison ran on the build just before the icon resource
was added (`eagle_ear_c.exe` `30756C5F...8688E49`, same sources apart from `.rc`). The icon
build was then re-checked: unit tests, the ABI test, and the 8-input byte-identity run at
4 threads.
