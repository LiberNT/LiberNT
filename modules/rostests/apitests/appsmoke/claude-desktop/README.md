<!--
PROJECT:     LiberNT API tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Run the Claude Desktop install and launch test.
COPYRIGHT:   Copyright 2026 LiberNT
-->

# Claude Desktop 6.28899.6

Run this opt-in test with a fresh English-language user profile on x64 Windows 11 or LiberNT. On LiberNT, install the Wine Mono runtime offered by first-boot setup before running the installer. The Windows 11 reference uses its built-in .NET Framework.

Download the [pinned x64 EXE installer](https://downloads.claude.ai/releases/win32/x64/6.28899.6/Claude-2f5fc59b2d1c672dd9dced86720c50f48cca0cf9.exe). Place it on the payload as `ClaudeSetup.exe`, alongside `launcher.cmd` and the window probe. Build the probe from this directory with MinGW-w64.

```sh
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -Werror -municode ../launch-window.c -o launch-window.exe -luser32
```

Run `launcher.cmd` from the signed-in desktop. It verifies the installer SHA-256, requires a fresh installation, checks the registered version and launcher, then opens the installed versioned executable. The probe prints the title and executable path when the application shows a matching top-level window. Exit code zero covers installation and startup. Sending a message requires an authenticated account and is outside this test.
