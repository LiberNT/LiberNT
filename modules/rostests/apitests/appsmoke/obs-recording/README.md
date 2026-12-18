<!--
PROJECT:     LiberNT API tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Run the OBS Studio install and recording test.
COPYRIGHT:   Copyright 2026 LiberNT
-->

# OBS Studio install and recording test

This opt-in test installs OBS Studio 33.0.3 x64 in a disposable amd64 guest. It starts the installed executable with a 640×360 green scene and stops recording after the encoder produces at least 20 frames. The host checks the installer exit code, the recording completion marker, the H.264 stream and the decoded color of every frame.

Download the [OBS Studio 33.0.3 Windows x64 installer](https://github.com/obsproject/obs-studio/releases/download/33.0.3/OBS-Studio-33.0.3-Windows-x64-Installer.exe). Prepare the root of the guest payload with the following command. The script checks the installer SHA-256 before copying it.

```sh
./prepare.sh OBS-Studio-33.0.3-Windows-x64-Installer.exe "$stage"
```

Use a writable payload with these files in its root and a fresh guest without OBS. LiberNT's app launcher runs `launcher.cmd` from the attached disk. On Windows 11 run the same file from the payload and approve the OBS Project installer at the elevation prompt. After recording stops, close OBS and shut down the guest. Copy the `obs-result` directory from the payload and run the verifier with FFmpeg and ffprobe on the host.

```sh
./verify.sh /path/to/obs-result
```
