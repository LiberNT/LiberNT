# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports of the perfproc counter library
# COPYRIGHT:   Copyright 2026 LiberNT

@ stdcall OpenSysProcessObject(wstr)
@ stdcall CollectSysProcessObjectData(wstr ptr ptr ptr)
@ stdcall CloseSysProcessObject()
