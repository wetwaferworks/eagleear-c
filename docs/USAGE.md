# Eagle Ear C usage guide

This guide covers the desktop app, `EagleEar-C.exe`, the console app `eagle_ear_c.exe`, and
where things are stored. For what the project is and how to build it, see the
[README](../README.md).

## Before you start

1. Build the app with `build.bat` (see the README). The programs land in `bin\`.
2. Get the Parakeet model folder (see **Model** in the README). It must hold
   `model_weights.safetensors` and a `tokenizer.model` file.
3. Tell the app where the folder is. Any one of these works, checked in this order:
   1. the gear menu, **Model folder...** (the app checks that `model_weights.safetensors` is there,
      saves the choice and loads the model)
   2. the `EAGLE_EAR_MODEL` or `PARAKEET_MODEL` environment variable
   3. a text file named `eagle-ear-model.txt` next to the exe, with the folder path on the
      first line
   4. a `models\parakeet-tdt-0.6b-v2` folder under the folder you start the app from

## The desktop app

### Starting it

Run `bin\EagleEar-C.exe`. No console window opens. The tray icon and the dictation bar appear
at once while the model loads in the background. The first start takes a little while, and the
status line says **Loading** until it turns to **Ready**.

```
EagleEar-C.exe                    start, or show the one that is already running
EagleEar-C.exe --tray             start hidden in the tray
EagleEar-C.exe --cmd show|hide|toggle|record|quit    control the running copy
```

Only one copy runs at a time. Starting it again shows the one that is running.

### The dictation bar

A small dark, borderless bar that stays on top of other windows. It is about 800 x 165 pixels
at 100% scale. You can move it by dragging the frame or the mic button, and resize it from the
edges or the grip at the bottom right. Its position and size are remembered.

- **Mic button (left):** red when ready, gray while the model isn't loaded. A ring pulses with
  your voice while it listens and turns amber while it loads or finishes.
- **Status line (top):** a colored dot and text such as `Ready · Ctrl+Alt+Space to talk`,
  `Listening · <microphone name>`, `Loading` or `Finishing`.
- **Style toggles:** **No punct**, **Leet** and **aLtCaPs** (see below).
- **Buttons:** copy, clear, settings (gear), minimize and close.
- **Text box:** where your words appear. It is a normal editable box, so you can fix a word by
  typing. Until there is text it shows "Click the mic or press Ctrl+Alt+Space and talk."

### Dictating

1. Click the mic, or press **Ctrl+Alt+Space** from any program.
2. Talk. Gray live text shows what is being heard.
3. When you pause, the phrase is finalized and added to the box.
4. Click the mic or press the hotkey again to stop.

**Push-to-talk:** press and hold the mic button for 0.4 seconds or longer and release it to
stop. A quick click toggles listening instead.

If the bar is hidden when you press the hotkey, it appears on top without taking the keyboard
focus away from the app you are typing in (you can turn this off, see Settings).

If the model is still loading when you start, the bar says it will load and then start
listening.

### Copying and pasting

- **Auto-copy** (on by default): the whole box is copied to the clipboard after each phrase and
  shortly after you stop typing in it. A small **Copied** note flashes. **Not copied (clipboard
  busy)** means another program had the clipboard, so try the copy button.
- **Fresh message after pasting elsewhere** (on by default): once the text was copied and you
  have switched to another window, the next time you start listening the box is cleared first,
  so each message starts empty. **Ctrl+V counts as pasting** (on by default) lets the app
  notice that you pasted. If you press Ctrl+V while it is listening, it stops that take.
- **Restore:** if the box was cleared by mistake, press **Ctrl+Z** in the empty box, or use
  **Restore last message** in the menu.

### Text styles

The toggles change how the final text looks, applied in this order: No punct, then Leet, then
aLtCaPs.

| Toggle | What it does | Default |
|---|---|---|
| No punct | removes punctuation (apostrophes in words like don't and it's stay) | on |
| Leet | swaps some letters for look-alike digits | off |
| aLtCaPs | alternates upper and lower case letters | off |

### The gear menu and right-click menus

The gear button (and the tray icon's right-click menu) opens the settings:

- **Microphone:** Windows default, or pick a device from the list.
- **Pause that ends a phrase:** 0.3, 0.5, 0.7 (default), 1.0 or 1.5 seconds of quiet. A shorter
  pause gives quicker phrases; a longer one keeps slow speakers in one phrase.
- **Opacity:** five levels.
- **Auto-copy to clipboard**, **Fresh message after pasting elsewhere**, **Ctrl+V counts as
  pasting**, **Show widget when the hotkey starts listening**, **Show live text while
  talking**, **Always on top.**
- **Load model / Unload model (free memory):** unloading frees the memory. Starting to listen
  loads it again.
- **Model folder...:** choose the model folder.
- **Copy message, Clear, Restore last message.**
- **Open settings folder**, **Open README**, **About Eagle Ear C.**
- **Hide to tray (Esc)** and **Quit Eagle Ear C.**

Right-click in the text box for Cut, Copy, Paste, Select all, Copy message, Clear and Restore.
Paste always inserts plain text.

### Tray icon

Left-click shows or hides the bar. Right-click gives Show or Hide, Start or Stop listening and
the settings above. The icon changes with the state (not loaded, loading, ready, listening),
and the tooltip names the state. Esc, minimize and the close button hide the bar to the tray
instead of quitting. Use **Quit Eagle Ear C** to close the app.

## Settings file and log

The app keeps its settings in `%APPDATA%\EagleEarC\config.ini`, in an `[EagleEarC]` section.
You rarely need to edit it by hand. Menu choices are saved as you make them. The text size is
only in the file:

```
[EagleEarC]
font_size=11
```

A short log, `eagle-ear-c.log`, is in the same folder. It records start-up, model loading and
errors. It never holds what you said. To reset everything, quit the app and delete `config.ini`.

## The console app

`eagle_ear_c.exe` transcribes files or listens to the microphone in a console.

```
eagle_ear_c.exe --model models\parakeet-tdt-0.6b-v2 clip.wav          transcript on stdout
eagle_ear_c.exe --timing --threads 4 a.wav b.wav                        timing per file on stderr
eagle_ear_c.exe --mic                  dictation: partial text on stderr, final text on stdout
eagle_ear_c.exe --mic-list             list microphones (* is the Windows default)
eagle_ear_c.exe --mic-test 5 [--save]  a level meter for 5 seconds (no model needed)
eagle_ear_c.exe --stream-test clip.wav replay a WAV as if it were live
eagle_ear_c.exe --stdio                line protocol for another program (see the README)
eagle_ear_c.exe --version | --help
```

- Input is WAV (PCM 8, 16, 24 or 32-bit, or float), any sample rate, any number of channels.
  It is converted to 16 kHz mono inside. For other formats, convert to WAV first.
- In `--mic`, press **Enter** after "Speak." to stop, or press Ctrl+C, which finishes the phrase
  being spoken before it exits.
- Threads: `--threads N`, or the `EAGLE_EAR_THREADS` / `PARAKEET_THREADS` variable. Otherwise
  it uses the smaller of 8 and the physical cores available to the process.
- Microphone choice: `PARAKEET_MIC=<part of the device name>`, and
  `PARAKEET_MIC_ROLE=communications` to use the communications device.
- Dictation tuning: `PARAKEET_HOP_MS` and `PARAKEET_PAUSE_MS`.

## Tips

- Speak in whole phrases and pause briefly between them. A pause that ends a phrase is 0.7 s
  by default; raise it if sentences are being cut in the middle.
- Use a headset or a close microphone. If the status line warns "No sound from the microphone
  (muted?)", check that the mic isn't muted and that the right device is chosen in the menu.
- If another program already uses Ctrl+Alt+Space, the status line says so. Click the mic
  instead, or close the other program.
- To free memory when you aren't dictating, use **Unload model** in the gear menu.
- Everything runs on your computer. Nothing you say is sent anywhere.

## Troubleshooting

| What you see | What to try |
|---|---|
| Status says the model was not found | Use gear menu > **Model folder...** and choose the folder that holds `model_weights.safetensors` and `tokenizer.model`. |
| "That folder has no model_weights.safetensors." | The folder you picked is wrong, or the model isn't converted yet. See **Model** in the README. |
| The app starts but nothing is on screen | It may be in the tray. Left-click the tray icon, or run `EagleEar-C.exe --cmd show`. |
| Hotkey does nothing | Another program holds Ctrl+Alt+Space. Click the mic button instead. |
| "No sound from the microphone (muted?)" | Unmute the mic, check Windows' input settings, or pick another device under **Microphone**. |
| Text isn't in the clipboard | Look for "Not copied (clipboard busy)", then press the copy button. Check that **Auto-copy** is on. |
| The box was cleared when you started talking | That is **Fresh message after pasting elsewhere**. Press Ctrl+Z in the empty box to restore it, or turn the option off. |
| Memory runs out during a phrase | The status line says so, and dictation goes on with the next phrase. Close other large programs, or use a machine with more memory. |
| It won't start on an old computer | The CPU needs AVX2 and FMA3 (Intel Haswell or newer, AMD Zen or newer). |
| `build.bat` says Visual Studio C++ build tools not found | Install Visual Studio Build Tools with the C++ x64 tools, then run it again. |

## Known limits

- The desktop app has passed its automated checks, but its screen, microphone, hotkey and tray
  behavior have not had a full hands-on test yet. If something looks wrong, please open an issue.
- Saving training data, "start with Windows" and unload-when-idle are not built.
- Menus use the standard Windows style, not the dark theme.
- Live text is refreshed about every 0.4 s.
