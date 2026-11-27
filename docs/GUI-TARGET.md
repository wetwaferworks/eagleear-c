# GUI feature target

The desktop app is a native Win32 C program, `gui\eagle_ear_gui.c`, built as
`bin\EagleEar-C.exe` and linking `eagle_ear_core.lib`. What is built and what isn't is in
**Implementation status** at the end; it has not been play-tested yet. This file lists
what the current Eagle Ear widget does, so the native app can match it. Sources, read
without changes: `C:\Users\jdwetwork\.aaa.www.inc\EagleEar` (`README.md`,
`widget\eagle_ear.pyw`, `widget\eagle_core.py`, `docs\screenshots\`) and the older
`R:\repos\ParakeetLive`.

## Layout (from docs\screenshots)
- A borderless, always-on-top tool window, about 800x165 at 100% scale, with a dark
  rounded frame. It has no taskbar button and lives in the tray.
- Left: a big round mic button (red disc with a white mic glyph, on a dark ring). While
  recording it shows a white stop square with a pulsing red ring.
- Top bar: a status dot and text (`Ready · Ctrl+Alt+Space to talk`, `Listening · <mic>`),
  then icon buttons: save/training indicator, copy all, clear, gear (settings), minimize,
  and close. The glyphs are Segoe Fluent/MDL2: copy E8C8, clear E74D, gear E713, close
  E8BB, minimize E921, save E74E.
- Below: an editable text box (Segoe UI, size 11 by default) with the placeholder
  "Click the mic or press Ctrl+Alt+Space and talk." and a resize grip at the bottom right.
- Title-bar styling toggles: "No punct" (strip punctuation, keeping don't/it's), "Leet"
  and "aLtCaPs", applied in that order.

## Palette
- Widget UI (`eagle_ear.pyw`): BG `#171a21`, TEXT_BG `#1f232d`, BORDER `#2a2f3c`,
  FG `#e6e8ee`, MUTED `#8a90a0`, DIM `#5d6375`, HOVER_BG `#262b37`, ACCENT `#7aa2f7`,
  GREEN `#8bd5a0`, AMBER `#f2c46d`, RED `#f7606c`, RED_HOVER `#ff7883`, RED_REC `#ef4b5a`,
  GRAY_DISC `#454c5e`, MENU_BG `#20242e`, SEL_BG `#34405e`.
- Brand v7 (`assets/brand/*.svg`, brand README): eagle head `#F7F5EF`, feathers `#D9D4C7`,
  body `#4A2E1A` and `#2B1A0F`, beak `#F5B921` and `#D9940E`, eye `#F2B705`, flag red `#B22234`,
  white `#FFFFFF`, navy `#3C3B6E`, rings orange `#FF8A00` and navy `#1E2A78`, background
  Void `#090724`.

## Behaviour
- **Record:** click the mic to start and click again to stop. Push-to-talk works too:
  hold the button and release (`preview-ptt-button.png`). The global hotkey
  **Ctrl+Alt+Space** starts or stops from any app. If the widget is hidden when the hotkey
  starts a recording, it is shown on top *without taking focus*. The setting for this is
  `show_on_hotkey`.
- **Live text:** partials stream in (`live_partials`, about every 0.8 s), and each pause
  (`silence_s` 0.5 s, adjustable from 0.3 to 1.5 s) finalizes a phrase that is appended to
  the box. Utterances are capped (`max_utterance_s` 10, `soft_cut_s` 4, `micro_pause_s` 0.2).
- **Auto-copy:** the whole box is copied to the clipboard after every new piece of text, and
  0.4 s after typing stops, with a small "Copied" flash. "Not copied" in red means the
  clipboard was busy.
- **Fresh message after pasting (`clear_on_return`):** once the text was copied and another
  window got focus, the next recording start clears the box first. **Ctrl+V counts as
  pasting** (`paste_detect`), using only GetAsyncKeyState on Ctrl and V, only while copied
  text is waiting, and with no keyboard hook. Ctrl+V while recording stops the recording.
  **Undo:** Ctrl+Z, or "Restore last message", brings cleared text back.
- **Text box:** fully editable. Right-click gives Cut, Copy, Paste, Select all, Copy all,
  Clear and Restore last message. Esc, minimize and X hide to the tray. Win+D doesn't
  minimize it. Always-on-top is re-applied every time the window is shown. You can drag it
  by the frame or the mic button. Position, size, mic and settings are saved to the config.
- **Gear menu:** microphone, pause before sending, opacity, auto-copy, fresh message after
  pasting, Ctrl+V counts as pasting, show widget on hotkey, save training data (local
  only), always on top, load/unload model, copy all, clear, restore last message, open the
  training data, README and logs folders, hotkey label, hide to tray, Quit, and Quit (stop
  model too).
  GPU-only items (keep model on GPU/auto-park, free VRAM when idle, RAM standby, pre-load at
  login) relate to the old WSL/CUDA engine. A CPU-only C engine needs at most "Pre-load at
  login" and "Unload model when idle".
- **Tray:** left-click shows or hides the widget. Right-click offers Show/Hide, Start/Stop
  recording, the model item, Save training data, Settings and Quit. State icons:
  `assets/tray/eagle-unloaded.ico` (gray, not loaded), `eagle-standby.ico` (standby),
  `eagle-ready.ico` (ready) and `eagle-recording.ico` (recording badge). The tooltip names
  the state.
- **Single instance:** launching it again shows the existing window. It also has command
  forwarding (`--cmd show|hide|toggle|record|quit ...`).
- **Training data (opt-in, local only):** saves utterance WAVs plus `manifest.jsonl` to the
  private data folder.
- **Errors:** messages for mic permission, wrong input, an engine that stopped, and
  "Transcription failed ... kept" (the audio is retried later).

## Implementation status (2026-11-27, built and checked headless; not play-tested)

Built:
- No console window: `/SUBSYSTEM:WINDOWS`. The tray icon and the bar appear at once, and
  the model loads on a background engine thread (`ee_open` + `ee_warm`). The tray icon and
  status line show loading, then ready.
- The bar: borderless, dark (the widget palette), always on top (re-applied on show),
  rounded corners on Windows 11, layered opacity, resizable from the edges and the grip,
  dragged by the frame or the mic button. Position and size are saved.
- Mic button: anti-aliased (GDI+), red when ready, gray while the model isn't loaded, with
  a pulsing ring that follows the input level while listening and an amber ring while
  loading or finishing. Click to start/stop; holding it 0.4 s or more is push-to-talk.
- Status line with a colored dot: Ready / Listening · mic name / Finishing / Loading /
  errors (model not found, microphone, hotkey taken, no sound from the mic after 3 s).
- Toggles: No punct, Leet, aLtCaPs (the widget's `style_text` rules, ported to C and
  checked against them in `tests\test_gui_logic.c`). Buttons: copy, clear, settings,
  minimize, close.
- Global hotkey Ctrl+Alt+Space (RegisterHotKey). If the bar is hidden, it is shown
  without taking focus (`show_on_hotkey`). If another app holds the hotkey, the status line
  says so.
- Live partials in gray, replaced by the final phrase at each pause. The pause is
  0.3/0.5/0.7/1.0/1.5 s; the default is 0.7 s, the core default.
- Auto-copy after each phrase and 0.4 s after typing stops, with a Copied / Not copied
  flash.
- Fresh message after pasting elsewhere. The Ctrl+V check (GetAsyncKeyState, 48 ms, no
  hook) runs only while copied text is waiting. Ctrl+V while listening stops the take.
  Restore last message and Ctrl+Z bring cleared text back.
- Text box (RichEdit): editable, plain-text paste, right-click Cut / Copy / Paste /
  Select all / Copy message / Clear / Restore. Esc, minimize and X hide to the tray.
- Gear menu: Microphone (WASAPI list or Windows default), pause, opacity, auto-copy, fresh
  message, Ctrl+V counts, show on hotkey, live text, always on top, load/unload model,
  model folder, copy, clear, restore, open settings folder, open README, hotkey label,
  About, hide, quit. There are no GPU or WSL items.
- Tray: state icons (ready = the Eagle Ear C corner-badge icon, plus recording, loading and
  not loaded). The tooltip names the state. Left-click shows or hides; right-click opens
  Show/Hide, Start/Stop listening and the settings. The icon is re-added if Explorer
  restarts.
- Single instance (a named event): a second launch shows the running one. Also
  `--cmd show|hide|toggle|record|quit` and `--tray`.
- Config is in `%APPDATA%\EagleEarC\config.ini`; a log with no transcripts is
  `eagle-ear-c.log`.

Not built:
- Saving training data (left out on purpose; the private data folder isn't touched).
- GPU and WSL items (they don't apply to the CPU engine).
- Start with Windows / pre-load at login, and unload when idle.
- Dark-themed menus: the menus use the standard Windows style.
- "Quit (stop model too)": there is one process, so Quit always frees the model.
- Font size is only in config.ini (`font_size`), not in the menu.
- Partials come at the core's 0.4 s hop, not the widget's 0.8 s.

Not yet verified (needs JD's play-test): everything visual, the real microphone path in the
app, hotkey and tray behavior, Win+D, multi-monitor and high-DPI placement.

## What the C core provides for it
`ee_mic_*` (WASAPI capture, device pick via `PARAKEET_MIC`), `ee_dictation_*` (PARTIAL and
FINAL events, level meter), `ee_transcribe_*`, and `ee_warm` (pre-warm, so the first click
is instant).
