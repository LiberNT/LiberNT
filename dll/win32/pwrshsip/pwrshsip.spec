# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports of the PowerShell signature provider
# COPYRIGHT:   Copyright 2026 LiberNT

@ stdcall -private DllRegisterServer()
@ stdcall -private DllUnregisterServer()
@ stdcall PsCreateHash(ptr ptr ptr)
@ stdcall PsDelSignature(ptr long)
@ stdcall PsGetSignature(ptr ptr long ptr ptr)
@ stdcall PsIsMyFileType(wstr ptr)
@ stdcall PsPutSignature(ptr long ptr long ptr)
@ stdcall PsVerifyHash(ptr ptr)
