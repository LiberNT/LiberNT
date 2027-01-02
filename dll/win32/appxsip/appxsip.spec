# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exports of the app package signature provider
# COPYRIGHT:   Copyright 2026 LiberNT

@ stdcall AppxBundleSipCreateIndirectData(ptr ptr ptr)
@ stdcall AppxBundleSipGetSignedDataMsg(ptr ptr long ptr ptr)
@ stdcall AppxBundleSipIsFileSupportedName(wstr ptr)
@ stdcall AppxBundleSipPutSignedDataMsg(ptr long ptr long ptr)
@ stdcall AppxBundleSipRemoveSignedDataMsg(ptr long)
@ stdcall AppxBundleSipVerifyIndirectData(ptr ptr)
@ stdcall AppxSipCreateIndirectData(ptr ptr ptr)
@ stdcall AppxSipGetSignedDataMsg(ptr ptr long ptr ptr)
@ stdcall AppxSipIsFileSupportedName(wstr ptr)
@ stdcall AppxSipPutSignedDataMsg(ptr long ptr long ptr)
@ stdcall AppxSipRemoveSignedDataMsg(ptr long)
@ stdcall AppxSipVerifyIndirectData(ptr ptr)
@ stdcall -private DllRegisterServer()
@ stdcall -private DllUnregisterServer()
