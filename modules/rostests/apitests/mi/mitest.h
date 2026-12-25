/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helpers shared by the tests of the Management Infrastructure client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <apitest.h>
#include "../../../../dll/win32/mi/mi_private.h"

typedef struct _MI_TEST_RESULT
{
    MI_Uint32 Count;
    MI_Uint32 Finals;
    MI_Uint32 WithMore;
    MI_Boolean LastHadInstance;
    MI_Result Result;
    WCHAR Error[128];
    MI_Instance *Instance;
    MI_Instance *Details;
    HANDLE Done;
} MI_TEST_RESULT;

BOOL MiTestOpen(MI_Application *Application, MI_Session *Session);
void MiTestClose(MI_Application *Application, MI_Session *Session);
void MiTestCallbacks(MI_TEST_RESULT *Result, MI_OperationCallbacks *Callbacks);
void MiTestPull(MI_Operation *Operation, MI_TEST_RESULT *Result);
void MiTestWait(MI_Operation *Operation, MI_TEST_RESULT *Result);
void MiTestFree(MI_TEST_RESULT *Result);
void MiTestString(const MI_Instance *Instance, const WCHAR *Name, const WCHAR *Expected);
void MiTestNumber(const MI_Instance *Instance, const WCHAR *Name, MI_Type Type, MI_Uint64 Expected);
void MiTestNull(const MI_Instance *Instance, const WCHAR *Name, MI_Type Type);
void MiTestClassName(const MI_Instance *Instance, const WCHAR *Expected);
