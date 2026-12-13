# Credits

Eagle Ear C is a Wet Wafer Works project. Credits are kept by name, with what each person
did, following the NanoTensor Stream Engine (NTSE) convention. Everything here comes from
NTSE's own records (its `docs/CREDITS.md`, `parakeet/PARAKEET-C.md`, `docs/DICTATION.md`
and commit messages) or from the Eagle Ear brand notes.

## Eagle Ear C

- **JD (Jaydee Wetwork), Wet Wafer Works: idea, executive direction and shape.** Eagle Ear
  as a native Windows application with no Windows-runtime or Linux-layer dependencies, the
  extraction of Parakeet C from NTSE into its own application, and the name Eagle Ear C.
  The desktop app's shape: no console window, a tray icon and the dictation bar.
- **Mr Data (Grok Bot), Training & Evaluation:** extraction from NTSE, the standalone MSVC static-CRT
  build, the core-library/CLI split and public C ABI (`include/eagle_ear.h`,
  `core/eagle_ear.c`, `core/dictation.c`), the DLL, the tests and test tooling ported to
  native (`tests/abi_smoke.c`, `tests/stdio_smoke.ps1`, `tools/ee_numdump.c`,
  `tools/compare-ntse.ps1`), and the byte-identity verification against NTSE. Also the
  native desktop app (`gui/`), its headless tests, and the `--mic` stop-key fix
  (`tests/console_harness.c`). Also the 2026-11-27 code review and its fixes
  (`docs/CODE-REVIEW.md`), done at JD's direction.
- The desktop app follows the layout, palette and behavior of the Eagle Ear widget
  (Wet Wafer Works `EagleEar` repository), which was read without changes.

## The speech core: NTSE `parakeet-c` (copied at 9f49681)

- **JD:** idea and shape, and the standing rulings it was built under: the pure-C-runtime
  law (Python only for front ends), the zero-mutex rule and the dictation button.
- **Cortana:** co-implementation, built with Grok Bot by SpaceX SI, with the other
  assistants. That covers the native pure-C Parakeet dictation runtime
  (introduced in NTSE `4cdf7f1`, 2026-11-26) and the hardening against hostile models,
  tokenizers and WAV files (`9f49681`, 2026-11-27, direction by JD).
- **Elfie (E.L.F.I.E.):** the converter and NTSE itself, the engine this runtime grew up in.
  Elfie's 2026-11-27 review listed the WAV and tokenizer issues that `9f49681` closed.
- **Miss Archie:** Round 6 review fixes, including the `pk_st_open` safetensors bounds checks
  (`44cf2fc`).

- **Cortana (Grok Bot), Intel & Clarity:** set up the Wet Wafer Works consortium folder for Eagle
  Ear C and wrote the README and the usage guide (`docs/USAGE.md`).
- **Grok Bot by SpaceX SI:** the maker of the Grok Bot crew (Mr Data, Cortana and CloudAtlas)
  that helped build this project.

## Eagle Ear brand art

- **CloudAtlas (Technical Art Director):** the Eagle Ear v7 logo, icons and wordmark for Wet
  Wafer Works, an original vector drawing (see `assets/README.md`). CloudAtlas also made
  the Eagle Ear C app icon (`assets/icons/eagle-ear-c.ico`), derived from the Eagle Ear v7
  brand. It is option 1, the corner "C" badge, chosen by JD.
- Wordmark fonts (in the lockup SVG, SIL Open Font License 1.1): Orbitron ExtraBold (The
  League of Moveable Type) and Saira SemiCondensed Medium (Omnibus-Type).

## Third-party work this project stands on

### NVIDIA Parakeet TDT 0.6B v2 (the speech model, CC-BY-4.0)

`nvidia/parakeet-tdt-0.6b-v2` by NVIDIA, <https://huggingface.co/nvidia/parakeet-tdt-0.6b-v2>.
"GOVERNING TERMS: Use of this model is governed by the CC-BY-4.0 license."
(<https://creativecommons.org/licenses/by/4.0/>). The weights are not distributed with this
repository. Eagle Ear C reads a local copy that the user provides.

- "Efficient Sequence Transduction by Jointly Predicting Tokens and Durations" (the TDT
  decoder), arXiv:2304.06795. Authors: Hainan Xu, Fei Jia, Somshubra Majumdar, He Huang,
  Shinji Watanabe, Boris Ginsburg.
- "Fast Conformer with Linearly Scalable Attention for Efficient Speech Recognition" (the
  FastConformer encoder), arXiv:2305.05084. Authors: Dima Rekesh, Nithin Rao Koluguri,
  Samuel Kriman, Somshubra Majumdar, Vahid Noroozi, He Huang, Oleksii Hrinchuk, Krishna
  Puvvada, Ankur Kumar, Jagadeesh Balam, Boris Ginsburg.
- NVIDIA NeMo, whose `AudioToMelSpectrogramPreprocessor` and `GreedyTDTInfer` the C front end
  and decoder reproduce.

### Test audio (not in this repository)

The verification used LibriSpeech utterance 2086-149220-0033 (CC-BY-4.0; Panayotov, Chen,
Povey and Khudanpur, "LibriSpeech: an ASR corpus based on public domain audio books",
ICASSP 2015) and an espeak-generated sentence. Both come from the local model folder.

