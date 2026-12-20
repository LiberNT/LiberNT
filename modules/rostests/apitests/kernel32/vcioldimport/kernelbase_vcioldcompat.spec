# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Historical kernelbase import surface for the VerifyConsoleIoHandle old-binding caller
# COPYRIGHT:   Copyright 2026 LiberNT

# Binaries built against pre-change LiberNT import libraries import
# VerifyConsoleIoHandle from kernelbase.dll by name. The symbol is no longer
# part of the kernelbase import library, so this single-export spec regenerates
# the historical import surface for the old-binding fixture only.
@ stdcall VerifyConsoleIoHandle(long)
