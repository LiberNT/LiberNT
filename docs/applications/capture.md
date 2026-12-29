# Capture

How the windows of `capture.exe` draw, when they may open a dialog, and where recordings and their edits are kept.

## One frame draws and handles input

Every window derives from `Window` and draws all of its controls in `Draw`. A control such as `UI::Button` draws itself and returns whether it was used, so the code that reacts to a click runs while the frame is still being drawn.

A dialog, a menu or a message box has its own message loop, which can paint the window again. **Never open one from `Draw`.** Call `Later` with an action, and `Window` calls `Act` with it as soon as the frame is complete. The same holds for anything that closes or replaces windows, such as starting a recording or opening a film.

`Window::Frame` ignores a paint that arrives while a frame is being drawn.

## One process

The first `capture.exe` owns a hidden window. Later starts hand their command line to it and exit, so the keyboard shortcuts reach the recording that is running.

## Recordings and edits

- A recording is an ordinary MP4 file. A `uuid` box at its end holds the pointer and the separate sound sources, so that they stay editable. Other players skip it.
- An edit never changes the recording. It is kept in an `.edit` file under `%LOCALAPPDATA%\LiberNT\Capture`, and Export writes a new file.
- A film is at least 64 pixels wide and high, because the Windows 11 H.264 encoder refuses very small ones. A smaller region is padded with black.
