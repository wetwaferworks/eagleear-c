# GUI feature target (on hold)

The GUI isn't built yet. JD is choosing the front end, and a native Win32 C GUI linking
`eagle_ear_core.lib` is the leading option because it adds no download. This file lists
what the current Eagle Ear widget does, so a native rewrite can match it. Sources, read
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

## What the C core already provides for it
`ee_mic_*` (WASAPI capture, device pick via `PARAKEET_MIC`), `ee_dictation_*` (PARTIAL and
FINAL events, level meter), `ee_transcribe_*`, and `ee_warm` (pre-warm, so the first click
is instant). The GUI side still needs: the window and its paint, the tray icon, the global
hotkey (RegisterHotKey), the clipboard, config load/save, the Ctrl+V check, styling toggles,
single-instance handling and training-data saving.
