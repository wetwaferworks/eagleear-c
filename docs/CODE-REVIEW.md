# Code review, 2026-11-27

A read-only review of the GUI, the CLI, the core and the dictation glue, followed by the
fixes below. None of the fixes changes the transcript of a file: they touch memory,
ownership, scheduling, input checks and the live (microphone) path only. Byte-identity
against NTSE `parakeet-c` was re-checked after the fixes (see
[VERIFICATION.md](VERIFICATION.md)). Core changes are marked `Eagle Ear C:` in comments.

## Fixed

### High
- **Live audio was lost during decodes** (desktop app and `--mic` / `--stdio`). The mic was
  read between decodes and WASAPI holds 2 s; a decode of a long phrase on a busy machine
  takes longer, so words vanished and phrases were stitched together. The mic is now read
  by a capture thread into a 30 s ring (`gui/eagle_ear_gui.c`; `pk_cap` in
  `core/mic_wasapi.c` for the CLI). WASAPI discontinuities and ring overflows are counted
  and reported.
- **Safetensors header parser** (`core/util.c` `pk_st_open`): a truncated dtype string
  dereferenced NULL, and `"shape":[x]`, a truncated shape and a shape without brackets
  looped forever. The parser is bounded now. A rejected file is unmapped and closed at once.
  Four regression tests cover these headers through `pk_st_open` and `pk_model_load`.
- **Model free was a stub** (`core/model.c` `pk_model_free`): unloading, reloading or a
  failed load leaked every private weight copy (tens of MB) and kept the file mapped and
  locked. Everything is freed now (idempotent; tested by a reload).

### Medium
- **Live phrase cuts depended on decode timing** (`core/dictation.c`): the pause and
  length checks ran once per pushed chunk, so a chunk holding "pause + new speech" merged
  two phrases. They run per 20 ms frame now; the cut point is unchanged for real-time
  callers.
- **Out of memory exited the process** (`pk_alloc` called `exit(3)`). Model load and
  transcription now run inside an out-of-memory scope: a failed allocation unwinds to the
  scope, frees what the scope allocated and returns an error. The desktop app shows it in
  the status line, `--stdio` prints `ERR`, the console prints a message and exits with 3,
  `ee_open` says "not enough memory to load the model", and dictation emits an `ERROR`
  event and goes on with the next phrase.
- **Decoder state was process-global** (`static lstm_state`): now per call.
- **Pool start ignored a failed CreateThread** and could wait forever: only started workers
  are counted.
- **WASAPI read dropped packets** that did not fit the caller's buffer; they stay queued
  now. A removed or disabled mic returns -1 instead of silence forever.
- **Desktop app:** a partial overwrote text typed while listening; copy produced bare CR
  line breaks; every auto-copy went into Win+V history (opt out by default,
  `clip_history=1` keeps it); quitting during a load froze the window for up to 4 s.
- **Tuning variables** `PARAKEET_HOP_MS` / `PARAKEET_PAUSE_MS` are clamped (0 and int
  overflow were possible).

### Low
- WAV: `WAVE_FORMAT_EXTENSIBLE` needs the standard sub-format GUID; NaN/Inf float samples
  become 0 (finite input is unchanged); allocation failures return an error.
- The C ABI accepts NULL handles everywhere, and `eagle_ear.h` states the threading rule:
  one engine and one transcription at a time per process.
- The desktop app no longer has a machine-specific default model path.

## Speed (all identity-safe)
- **Partials every 0.8 s** in the desktop app (`partial_ms`, default 800), as in the
  Eagle Ear widget: partials re-decode the open phrase, so this roughly halves their CPU.
- **Default thread count:** at most 8 physical cores the process may run on (the pool
  spin-waits, so threads beyond the usable cores only slow it down). Results don't depend
  on the thread count.
- **Pre-warm:** `PrefetchVirtualMemory` reads the mapped weights in large I/Os before the
  page touch.
- **Position table cache:** the relative-position sin/cos table is built once per size
  class and sliced; each row depends only on its position, so the values are the same bits.

## Not done
- **Spin-to-sleep for idle pool workers.** Workers spin during serial stretches of a
  decode. Parking them (for example with `WaitOnAddress`) would free cores on a shared
  machine without changing results, but it needs a ruling on the zero-mutex rule first.
- Changes that would break byte-identity were left out on purpose: vectorized attention
  dot products and softmax sums, vectorized `expf`, resampler coefficient caching,
  `/fp:fast` or FP contraction. A larger GEMM register tile is possible only if every
  output keeps its exact operation order, and it needs its own identity run.
- Desktop app: tray icons are not reloaded on a DPI change; the detailed reason for a
  failed model load goes to stderr only; start at login, idle unload and dark menus are
  not built; font size is set in the config file only.
- 8-bit microphone formats are not supported (rare).
