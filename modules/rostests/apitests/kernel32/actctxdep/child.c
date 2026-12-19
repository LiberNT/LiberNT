/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Report whether the process activation context holds the private assembly dependency
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

int main(void)
{
    ACTCTX_SECTION_KEYED_DATA Data;

    ZeroMemory(&Data, sizeof(Data));
    Data.cbSize = sizeof(Data);
    if (!FindActCtxSectionStringW(0, NULL, ACTIVATION_CONTEXT_SECTION_DLL_REDIRECTION, L"kernel32_actctxdep.dll", &Data))
        return 1;
    return 0;
}
