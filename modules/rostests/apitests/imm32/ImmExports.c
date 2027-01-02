/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the names and numbers imm32.dll exports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "exporttable.h"

static const char *const Names[] =
{
    "CtfImmAppCompatEnableIMEonProtectedCode", "CtfImmCoUninitialize", "CtfImmDispatchDefImeMessage",
    "CtfImmEnterCoInitCountSkipMode", "CtfImmGenerateMessage", "CtfImmGetCompatibleKeyboardLayout",
    "CtfImmGetGlobalIMEStatus", "CtfImmGetGuidAtom", "CtfImmGetIMEFileName", "CtfImmGetTMAEFlags",
    "CtfImmHideToolbarWnd", "CtfImmIsCiceroEnabled", "CtfImmIsCiceroStartedInThread",
    "CtfImmIsComStartedInThread", "CtfImmIsGuidMapEnable", "CtfImmIsTextFrameServiceDisabled",
    "CtfImmLastEnabledWndDestroy", "CtfImmLeaveCoInitCountSkipMode", "CtfImmNotify",
    "CtfImmRestoreToolbarWnd", "CtfImmSetAppCompatFlags", "CtfImmSetCiceroStartInThread",
    "CtfImmSetDefaultRemoteKeyboardLayout", "CtfImmTIMActivate", "GetKeyboardLayoutCP", "ImmActivateLayout",
    "ImmAssociateContext", "ImmAssociateContextEx", "ImmCallImeConsoleIME", "ImmConfigureIMEA",
    "ImmConfigureIMEW", "ImmCreateContext", "ImmCreateIMCC", "ImmCreateSoftKeyboard", "ImmDestroyContext",
    "ImmDestroyIMCC", "ImmDestroySoftKeyboard", "ImmDisableIME", "ImmDisableIme", "ImmDisableLegacyIME",
    "ImmDisableTextFrameService", "ImmEnumInputContext", "ImmEnumRegisterWordA", "ImmEnumRegisterWordW",
    "ImmEscapeA", "ImmEscapeW", "ImmFreeLayout", "ImmGenerateMessage", "ImmGetAppCompatFlags",
    "ImmGetCandidateListA", "ImmGetCandidateListCountA", "ImmGetCandidateListCountW", "ImmGetCandidateListW",
    "ImmGetCandidateWindow", "ImmGetCompositionFontA", "ImmGetCompositionFontW", "ImmGetCompositionStringA",
    "ImmGetCompositionStringW", "ImmGetCompositionWindow", "ImmGetContext", "ImmGetConversionListA",
    "ImmGetConversionListW", "ImmGetConversionStatus", "ImmGetDefaultIMEWnd", "ImmGetDescriptionA",
    "ImmGetDescriptionW", "ImmGetGuideLineA", "ImmGetGuideLineW", "ImmGetHotKey", "ImmGetIMCCLockCount",
    "ImmGetIMCCSize", "ImmGetIMCLockCount", "ImmGetIMEFileNameA", "ImmGetIMEFileNameW", "ImmGetImeInfoEx",
    "ImmGetImeMenuItemsA", "ImmGetImeMenuItemsW", "ImmGetOpenStatus", "ImmGetProperty",
    "ImmGetRegisterWordStyleA", "ImmGetRegisterWordStyleW", "ImmGetStatusWindowPos", "ImmGetVirtualKey",
    "ImmIMPGetIMEA", "ImmIMPGetIMEW", "ImmIMPQueryIMEA", "ImmIMPQueryIMEW", "ImmIMPSetIMEA", "ImmIMPSetIMEW",
    "ImmInstallIMEA", "ImmInstallIMEW", "ImmIsIME", "ImmIsUIMessageA", "ImmIsUIMessageW", "ImmLoadIME",
    "ImmLoadLayout", "ImmLockClientImc", "ImmLockIMC", "ImmLockIMCC", "ImmLockImeDpi", "ImmNotifyIME",
    "ImmProcessKey", "ImmPutImeMenuItemsIntoMappedFile", "ImmReSizeIMCC", "ImmRegisterClient",
    "ImmRegisterWordA", "ImmRegisterWordW", "ImmReleaseContext", "ImmRequestMessageA", "ImmRequestMessageW",
    "ImmSendIMEMessageExA", "ImmSendIMEMessageExW", "ImmSetActiveContext", "ImmSetActiveContextConsoleIME",
    "ImmSetCandidateWindow", "ImmSetCompositionFontA", "ImmSetCompositionFontW", "ImmSetCompositionStringA",
    "ImmSetCompositionStringW", "ImmSetCompositionWindow", "ImmSetConversionStatus", "ImmSetHotKey",
    "ImmSetOpenStatus", "ImmSetStatusWindowPos", "ImmShowSoftKeyboard", "ImmSimulateHotKey",
    "ImmSystemHandler", "ImmTranslateMessage", "ImmUnlockClientImc", "ImmUnlockIMC", "ImmUnlockIMCC",
    "ImmUnlockImeDpi", "ImmUnregisterWordA", "ImmUnregisterWordW", "ImmWINNLSEnableIME",
    "ImmWINNLSGetEnableStatus", "ImmWINNLSGetIMEHotkey"
};

static const EXPORT_ORDINAL Ordinals[] =
{
    { 1, "ImmCallImeConsoleIME" }, { 2, "ImmIMPGetIMEA" }, { 3, "ImmIMPGetIMEW" }, { 4, "ImmIMPQueryIMEA" },
    { 5, "ImmIMPQueryIMEW" }, { 6, "ImmIMPSetIMEA" }, { 7, "ImmIMPSetIMEW" },
    { 8, "ImmPutImeMenuItemsIntoMappedFile" }, { 9, "ImmRegisterClient" }, { 10, "ImmSendIMEMessageExA" },
    { 11, "ImmSendIMEMessageExW" }, { 12, "ImmSetActiveContextConsoleIME" }, { 13, "ImmSystemHandler" },
    { 14, "ImmWINNLSEnableIME" }, { 15, "ImmWINNLSGetEnableStatus" }, { 16, "ImmWINNLSGetIMEHotkey" }
};

static const char *const Absent[] =
{
    "CtfAImmActivate", "CtfAImmDeactivate", "CtfAImmIsIME"
};

START_TEST(ImmExports)
{
    HMODULE Module = LoadLibraryW(L"imm32.dll");

    ok(Module != NULL, "imm32.dll is not loaded\n");
    if (!Module)
        return;

    CheckNamedExports(Module, Names, _countof(Names));
    CheckOrdinalExports(Module, Ordinals, _countof(Ordinals));
    CheckAbsentExports(Module, Absent, _countof(Absent));
    FreeLibrary(Module);
}
