# Windows 11 accessibility probes

Black-box probes that measure keyboard accessibility behavior on Windows 11: StickyKeys, FilterKeys (Repeat Keys), ToggleKeys, MouseKeys and how `sethc.exe` is started. The placeholder values marked `INFO_NEEDED` in LiberNT/LiberNT#1014 and LiberNT/LiberNT#1015 come from these measurements. Each probe is a single C file that builds on its own with MSVC or MinGW-w64 and runs on a throwaway Windows 11 VM overlay. Run the same binary on LiberNT afterwards and compare the logs.

They only observe and use public APIs. Settings are changed without writing the registry and are restored on exit. They are not part of the LiberNT build.

| Probe | Measures |
|---|---|
| `filterkeys_probe.c` | `SPI_SETFILTERKEYS` validation and Repeat Keys timing |
| `togglekeys_probe.c` | The sound ToggleKeys plays |
| `stickykeys_gap_probe.c` | What counts as "Shift pressed five times" |
| `sethc_cmdline_probe.c` | How `sethc.exe` is started, and as which account |
| `mousekeys_probe.c` | MouseKeys tick period, speed ramp and modifiers |

---

# FilterKeys probe

Black-box probe for Repeat Keys behavior on Windows 11, used to settle what a zero repeat rate means (LiberNT/LiberNT#1014 assumes "no repeats").

## What it does

1. **SPI phase:** for 11 cases (C0–C10), it calls `SPI_SETFILTERKEYS` and logs the return value and `GetLastError`, then logs what `SPI_GETFILTERKEYS` reads back. The cases include the combinations the documentation calls invalid: all zero (the CPL's "No repeat"), wait/delay/repeat zero one at a time, Bounce Keys plus repeat values, and a delay above 20,000 ms.
2. **Hold phase:** for every case Windows accepted, it asks you to hold **A** for about 7 s. It logs every key-down/key-up seen by a low-level keyboard hook (the physical stream) and every `WM_KEYDOWN`/`WM_KEYUP` the window receives (after FilterKeys), with timestamps and the repeat-count and previous-state bits.

   During this phase the hardware typematic is set to its slowest (about 1 s delay, then about 400 ms between repeats). A Repeat Keys rate faster than that (C1, 200 ms) shows whether Windows generates repeats itself; a slower one (C2, 800 ms) shows whether it thins the hardware stream.

Settings are changed with `fWinIni = 0`, so nothing is written to the registry. The original FilterKeys and keyboard repeat settings are restored before each case, on exit and on Ctrl+C. If the probe crashes, signing out and back in also restores them.

## Build (on Windows)

MSVC, from a Developer Command Prompt:

```
cl /nologo /W4 /O2 /D_CRT_SECURE_NO_WARNINGS filterkeys_probe.c user32.lib
```

MinGW-w64:

```
x86_64-w64-mingw32-gcc -O2 -Wall -o filterkeys_probe.exe filterkeys_probe.c -luser32
```

None of these probes has been compiled yet: they were written without Windows headers at hand. Expect to fix small compile errors the first time.

## Run

Use a clean Windows 11 VM snapshot (the project rules say to use a throwaway overlay). Use a **physical keyboard**, or a VM keyboard that reaches Windows as hardware input:
- do not use RDP or the on-screen keyboard;
- the log flags `INJECTED` input, and those results don't count.

```
filterkeys_probe.exe              SPI checks, then the interactive hold tests (~2–3 min)
filterkeys_probe.exe --spi-only   SPI checks only
```

Windows may show a FilterKeys notification or play a sound when a case turns it on. Ignore it and keep following the window's prompts.

The results go to `filterkeys_probe_log.txt` in the current directory. Each case ends with a `SUMMARY` line:
- the number of hook downs (physical presses and repeats);
- the number of `WM_KEYDOWN` messages delivered;
- the accept latency (Slow Keys);
- the first-repeat delay;
- the average, minimum and maximum repeat intervals.

## Reading the result for "No repeat" (case C3)

| Result | Meaning | Fix in LiberNT |
|---|---|---|
| C3: SET returns 0, or the read-back differs from the request | Win11 rejects or normalises the invalid state | Mirror the check in `sysparams.c` `SPI_SETFILTERKEYS`; make the CPL's "No repeat" write what Win11's UI writes |
| C3 accepted, `WM_KEYDOWN=1` | Zero means "no repeat" | Consume repeats in `access.c` `FilterProcess()` |
| C3 accepted, `WM_KEYDOWN` ≈ hook downs | Zero means "no repeat control" | LiberNT is already right; only the CPL label is misleading |

Cases C4–C7 and C9–C10 settle the neighbouring combinations the same way. C1/C2 answer whether Repeat Keys needs its own timer, as LiberNT/LiberNT#1014 assumes.

Run the same binary on LiberNT afterwards and compare the two logs case by case.

---

# ToggleKeys probe

`togglekeys_probe.c` records the sound ToggleKeys plays, to settle the ToggleKeys tones placeholders in LiberNT/LiberNT#1015. Today LiberNT plays the user's **SystemAsterisk** scheme sound when a lock key turns on and **SystemDefault** when it turns off (win32k `access.c` → winlogon `HandleMessageBeep`). Windows 11 probably plays fixed high/low tones instead, but that has to be measured.

## What it does

It records everything the default playback device plays (WASAPI loopback) while a low-level keyboard hook timestamps each lock-key press on the same clock. It runs three phases:
- **A:** ToggleKeys on; you press Caps Lock ×4, Num Lock ×2 and Scroll Lock ×2 on the physical keyboard.
- **B:** ToggleKeys off; you press Caps Lock ×2. This is the control, and should be silent.
- **C:** ToggleKeys on; the probe sends Caps Lock ×2 itself with `SendInput`, to see whether injected input beeps.

After each press it reports:
- whether there was sound, and how long after the press it started;
- how long it lasted, and its peak level;
- its dominant frequency every 10 ms, so a sweep shows up;
- a start/end/min/max frequency summary.

It also logs which files your SystemAsterisk and SystemDefault sounds point to, and saves the whole recording as `togglekeys_probe.wav`.

ToggleKeys is changed without writing the registry. It and the lock-key states are restored on exit and on Ctrl+C.

## Build

```
cl /nologo /W4 /O2 /D_CRT_SECURE_NO_WARNINGS togglekeys_probe.c user32.lib ole32.lib advapi32.lib
```

```
x86_64-w64-mingw32-gcc -O2 -Wall -o togglekeys_probe.exe togglekeys_probe.c -luser32 -lole32 -ladvapi32 -lm
```

It hasn't been compiled either, for the same reason as the FilterKeys probe.

## Run

- The VM needs a sound card / playback device. You don't need to hear it, but it has to exist.
- Keep everything else quiet: close media apps and turn on Focus / Do Not Disturb.
- Use the physical keyboard for phases A and B.

```
togglekeys_probe.exe
```

Outputs: `togglekeys_probe_log.txt` and `togglekeys_probe.wav`.

## Reading the result

| Result in phase A | Meaning | Fix in LiberNT |
|---|---|---|
| A steady single frequency (e.g. high for ON, low for OFF), the same on every press | Fixed tones | Play tones with those frequencies and durations, not scheme sounds; decide whether winlogon or the audio service generates them |
| The waveform matches the scheme's SystemAsterisk / SystemDefault files | Scheme sounds | LiberNT is already close; check that the event names match |
| Something else (a sweep, a different scheme event) | Another mapping | Report it and pick the matching source |

Phase C answers whether injected input beeps: if injected Caps Lock is silent on Win11, LiberNT already matches, because `access.c` only sees hardware input.

Send back both files. The `.wav` lets the tones be checked by ear and re-measured precisely.

---

# StickyKeys Shift x5 gap probe

`stickykeys_gap_probe.c` measures what counts as "Shift pressed five times". LiberNT's placeholders are:
- a pause longer than **1000 ms** between presses starts the count again (`STICKY_HOTKEY_GAP_MS` in win32k `access.c`);
- any other key starts the count again;
- left and right Shift both count.

## What it does

Nine trials. In each, the probe plays five clicks and you press the keys it names on each click:
- left Shift at 0.3, 0.6, 0.9, 1.2, 1.5, 2.0 and 3.0 s apart;
- left and right Shift in turn;
- four Shift presses, then the A key, then Shift.

A low-level hook records when your presses actually happened, so you don't need perfect timing. After each trial the probe reports the longest gap between your Shift presses and whether Sticky Keys turned on, then turns it off again.

Sticky Keys is set up without saving anything, with the shortcut on and its confirmation dialog and sound off. Your original settings come back on exit and on Ctrl+C.

## Build and run

```
cl /nologo /W4 /O2 /D_CRT_SECURE_NO_WARNINGS stickykeys_gap_probe.c user32.lib
```

```
x86_64-w64-mingw32-gcc -O2 -Wall -o stickykeys_gap_probe.exe stickykeys_gap_probe.c -luser32
```

Run it with a physical keyboard and the console window focused, pressing Enter before each trial. It hasn't been compiled either. The output is `stickykeys_gap_probe_log.txt`.

## Reading the result

The gap limit lies between the longest gap that turned Sticky Keys on and the shortest that didn't. Put that value in `STICKY_HOTKEY_GAP_MS`. If the mixed or "A key" trials disagree with LiberNT's rules, adjust `StickyHotkeyProcess` and the matching checks in the `KbdAccess` test.

---

# sethc.exe command-line probe

`sethc_cmdline_probe.c` records how Windows 11 starts `sethc.exe` for the accessibility shortcuts. LiberNT currently uses its own command line, `sethc.exe confirm|save|secure <SPI_SET* code>`.

For every `sethc.exe` that starts while the probe runs, it logs:
- the command line;
- the account it runs as, and its integrity level (`S-1-16-8192` is medium, `S-1-16-16384` is system);
- its session;
- the process that started it.

It only watches and changes no setting.

## Build and run

```
cl /nologo /W4 /O2 /D_CRT_SECURE_NO_WARNINGS sethc_cmdline_probe.c advapi32.lib
```

```
x86_64-w64-mingw32-gcc -O2 -Wall -o sethc_cmdline_probe.exe sethc_cmdline_probe.c -ladvapi32
```

Run it **elevated**, because on the lock screen `sethc.exe` runs as a system account. Enable each keyboard shortcut in Settings first, then follow the checklist it prints:
- each shortcut with its feature off (answer No in the dialog), then on;
- Shift ×5 again on the lock screen.

Stop it with Ctrl+C. The output is `sethc_cmdline_probe_log.txt`. It polls every 20 ms, so a `sethc.exe` that exits faster than that can be missed; repeat the step if one is missing. It hasn't been compiled either.

## Reading the result

- **The command line** shows whether LiberNT should mirror Windows' arguments. Then `sas.c` `StartAccessibilityHelper` / `StartSecureAccessibilityHelper` and `sethc.cpp` `wWinMain` would change together.
- **The account and integrity level on the lock screen** answer the open security question in LiberNT/LiberNT#1015: today LiberNT uses a privilege-stripped SYSTEM token.
- **Not measured here: the `LN_ACCESSIBILITY` value.** It's private between LiberNT's win32k and winlogon, so no Windows value is needed.

---

# Mouse Keys motion probe

`mousekeys_probe.c` measures how Mouse Keys moves the pointer while a keypad key is held. LiberNT's placeholders, in LiberNT/LiberNT#1014, are:
- motion driven by a **20 ms** timer (`MOUSEKEYS_TICK_MS`), not by the keyboard's repeats;
- a speed ramp from 10 px/s up to `iMaxSpeed` over `iTimeToMaxSpeed`;
- Ctrl multiplying the speed by **8** (`iCtrlSpeed`), and Shift moving **1 pixel per tick**;
- a tap moving **1 pixel**.

A low-level mouse hook records every pointer move with its timestamp. The log gives the time between moves (the tick period), the pixels per move, and how far the pointer went in each second.

## Trials

| Trial | What you do | What it settles |
|---|---|---|
| M1 | Tap keypad 6 | Size of the first step |
| M2 | Hold keypad 6 for 4 s, fast keyboard repeats | Tick period, ramp, top speed in px/s, i.e. `iMaxSpeed`'s unit |
| M3 | Same with the slowest keyboard repeats | Whether speed depends on the keyboard's repeat rate |
| M4 | Hold Ctrl, then hold keypad 6 for 2 s | The real `iCtrlSpeed` multiplier |
| M5 | Hold Shift, then hold keypad 6 for 4 s | The real slow-mode rate |

Mouse Keys is set up without saving anything: on, with the Ctrl/Shift modifiers, a maximum speed of 200 and a 2 s time to maximum speed. Pointer acceleration is turned off while it runs, so it can't distort the moves, and the keyboard repeat rate is set for each trial. Everything is restored on exit and on Ctrl+C.

## Build and run

```
cl /nologo /W4 /O2 /D_CRT_SECURE_NO_WARNINGS mousekeys_probe.c user32.lib
```

```
x86_64-w64-mingw32-gcc -O2 -Wall -o mousekeys_probe.exe mousekeys_probe.c -luser32
```

Use a physical keyboard with a numeric keypad, with **Num Lock off**. Press Enter, do the action, then press Enter again. It hasn't been compiled either. The output is `mousekeys_probe_log.txt`.

## Reading the result

- **M2's average time between moves** → `MOUSEKEYS_TICK_MS`.
- **M2's last seconds in px/s** compared with 200 → whether `iMaxSpeed` is in pixels per second, as LiberNT assumes.
- **M3 against M2** → whether the timer design is right. Similar distances mean timer-driven; a much smaller M3 means Windows follows the keyboard's repeats.
- **M4 / M2** → `iCtrlSpeed`. The probe also logs the `iCtrlSpeed` value Windows reports, which can replace the hard-coded 8 in `sysparams.c`.
- **M5** → the Shift rate. **M1** → the tap step.

These numbers also tighten the relative checks in `KbdAccess`'s acceleration test.
