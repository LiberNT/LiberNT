#!/bin/sh
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the encoded stream and the color of each decoded frame.
# COPYRIGHT:   Copyright 2026 LiberNT

set -eu
out=${1:?usage: verify.sh extracted-obs-result-directory}
test ! -e "$out/failed.txt"
grep -q '^installer_exit=0[[:space:]]*$' "$out/install.txt"
grep -Fq 'RecordingParity.mkv' "$out/finished.txt"
video="$out/RecordingParity.mkv"
stream=$(ffprobe -v error -select_streams v:0 -show_entries stream=codec_name,width,height -of csv=p=0 "$video")
test "$stream" = h264,640,360
frames=$(ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames -of csv=p=0 "$video")
test "$frames" -ge 20
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
ffmpeg -v error -xerror -i "$video" -an -vf 'scale=1:1:flags=area,format=rgb24' -fps_mode passthrough -f rawvideo "$scratch/pixels"
od -An -v -tu1 "$scratch/pixels" | awk -v frames="$frames" '
    { for (i = 1; i <= NF; i++) {
        channel = n++ % 3
        if ((channel == 1 && $i < 245) || (channel != 1 && $i > 10)) bad = 1
    } }
    END { exit (bad || n != 3 * frames) }'
echo "OBS recorded $frames green H.264 frames at 640x360"
