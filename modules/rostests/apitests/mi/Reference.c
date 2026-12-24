/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests references to other instances
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

static
VOID
CheckReference(const MI_Instance *Instance, const WCHAR *Name, const WCHAR *ClassName)
{
    const MI_Char *NameSpace = NULL, *Server = NULL;
    MI_Uint32 Flags = 0, Count = 0;
    MI_Type Type = MI_BOOLEAN;
    MI_Value Value, Text;

    memset(&Value, 0, sizeof(Value));
    ok_long(Instance->ft->GetElement(Instance, Name, &Value, &Type, &Flags, NULL), MI_RESULT_OK);
    ok(Type == MI_REFERENCE, "%ls: type %d\n", Name, Type);
    ok(!(Flags & MI_FLAG_NULL), "%ls: flags %x\n", Name, Flags);
    if (Type != MI_REFERENCE || (Flags & MI_FLAG_NULL))
        return;
    MiTestClassName(Value.reference, ClassName);
    ok_long(Value.reference->ft->GetNameSpace(Value.reference, &NameSpace), MI_RESULT_OK);
    ok(NameSpace != NULL, "%ls: no namespace\n", Name);
    ok_long(Value.reference->ft->GetServerName(Value.reference, &Server), MI_RESULT_OK);
    ok_long(Value.reference->ft->GetElementCount(Value.reference, &Count), MI_RESULT_OK);
    ok(Count > 1, "%ls: %u elements\n", Name, Count);
    MiTestNull(Value.reference, L"Caption", MI_STRING);
    memset(&Text, 0, sizeof(Text));
    ok_long(Value.reference->ft->GetElement(Value.reference, L"DeviceID", &Text, &Type, &Flags, NULL), MI_RESULT_OK);
    ok_long(Type, MI_STRING);
    ok((Flags & MI_FLAG_KEY) != 0, "%ls: key flags %x\n", Name, Flags);
    ok(!(Flags & MI_FLAG_NULL), "%ls: key flags %x\n", Name, Flags);
    ok(Text.string && Text.string[0], "%ls: empty key\n", Name);
    if (Text.string && !_wcsicmp(ClassName, L"Win32_DiskDrive"))
        ok(!wcsncmp(Text.string, L"\\\\.\\PHYSICALDRIVE", 17), "Key '%ls'\n", Text.string);
}

START_TEST(Reference)
{
    MI_Application Application;
    MI_Operation Operation;
    MI_TEST_RESULT Result;
    MI_Session Session;

    if (!MiTestOpen(&Application, &Session))
        return;
    Session.ft->QueryInstances(&Session, 0, NULL, L"root/cimv2", L"WQL",
                               L"SELECT * FROM Win32_DiskDriveToDiskPartition", NULL, &Operation);
    MiTestPull(&Operation, &Result);
    ok_long(Result.Result, MI_RESULT_OK);
    ok(Result.Count > 0, "No partition\n");
    if (Result.Instance)
    {
        CheckReference(Result.Instance, L"Antecedent", L"Win32_DiskDrive");
        CheckReference(Result.Instance, L"Dependent", L"Win32_DiskPartition");
    }
    MiTestFree(&Result);
    MiTestClose(&Application, &Session);
}
