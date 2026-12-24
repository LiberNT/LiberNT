#!/bin/sh
# PROJECT:     LiberNT cppcheck hardening
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run the documented per-diff cppcheck hardening with the LiberNT library and addon
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
#
set -eu
: "${PYTHON_JIT:=1}"
export PYTHON_JIT
exec python3 -B "$(dirname "$0")/check_delta.py" "$@"
