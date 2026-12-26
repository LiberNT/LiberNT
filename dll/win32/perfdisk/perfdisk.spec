# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports of the perfdisk counter library
# COPYRIGHT:   Copyright 2026 LiberNT

@ stdcall OpenDiskObject(wstr)
@ stdcall CollectDiskObjectData(wstr ptr ptr ptr)
@ stdcall CloseDiskObject()
