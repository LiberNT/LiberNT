# PROJECT:     LiberNT Previous Versions Shell Extension
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports of twext
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

@ stdcall -private DllCanUnloadNow()
@ stdcall -private DllGetClassObject(ptr ptr ptr)
@ stdcall -private DllRegisterServer()
@ stdcall -private DllUnregisterServer()
