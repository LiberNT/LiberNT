#!/bin/sh
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Stage the pinned OBS installer and recording test.
# COPYRIGHT:   Copyright 2026 LiberNT

set -eu

installer=${1:?usage: prepare.sh OBS-Studio-33.0.3-Windows-x64-Installer.exe staging-directory}
stage=${2:?missing staging directory}
digest=700be33c01468c2a1e43820bbcc49ba914f570f0f82250022bb680fba43b2a67
actual=$(sha256sum < "$installer")
[ "${actual%% *}" = "$digest" ] || { echo "OBS Studio 33.0.3 x64 installer hash mismatch" >&2; exit 1; }

mkdir -p "$stage"
cp "$installer" "$stage/obs.exe"
dir=$(dirname "$0")
cp "$dir"/launcher.cmd "$dir"/scene.json "$dir"/finish.lua "$stage/"
