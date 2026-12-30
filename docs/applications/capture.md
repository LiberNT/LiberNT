# Capture

How the windows of `capture.exe` draw, when they may open a dialog, and where recordings and their edits are kept.

## One frame draws and handles input

Every window derives from `Window` and draws all of its controls in `Draw`. A control such as `UI::Button` draws itself and returns whether it was used, so the code that reacts to a click runs while the frame is still being drawn.

A dialog, a menu or a message box has its own message loop, which can paint the window again. **Never open one from `Draw`.** Call `Later` with an action, and `Window` calls `Act` with it as soon as the frame is complete. The same holds for anything that closes or replaces windows, such as starting a recording or opening a film.

`Window::Frame` ignores a paint that arrives while a frame is being drawn.

## One process

The first `capture.exe` owns a hidden window. Later starts hand their command line to it and exit, so the keyboard shortcuts reach the recording that is running.

## Command line

`capture.exe /photo` and `capture.exe /record` alone open the windows to choose with, as the keyboard shortcuts do. With at least one option they are an order from a script: `CarryOut` in `command.cpp` does the work in the new process, opens no window, prints the path of the file and returns 0. It returns 1 when the capture failed and 2 when an option is wrong. `capture.exe /?` lists the options.

A recording from the command line owns a mutex for as long as it runs and listens to an event. `capture.exe /stop` sets the event and waits for the mutex, so the film is complete when it returns. Without such a recording it stops the one that was started from a window.

## Recordings and edits

- A recording is an ordinary MP4 file. A `uuid` box at its end holds the pointer, the pressed keys and the separate sound sources, so that they stay editable. Other players skip it.
- The pointer and the pressed keys are part of the picture, for players that skip the box. The box keeps the clean pixels under each of them. `Recorder` stores the pixels under the pointer first and those under the keys second, so `Renderer` restores the keys first and the pointer second.
- The recorder reads the keyboard and the mouse buttons as raw input. `GetAsyncKeyState` reports a short press only once for the whole desktop, so another program can take it away.
- An edit never changes the recording. It is kept in an `.edit` file under `%LOCALAPPDATA%\LiberNT\Capture`, and Export writes a new file.
- A film is at least 64 pixels wide and high, because the Windows 11 H.264 encoder refuses very small ones. A smaller region is padded with black.
