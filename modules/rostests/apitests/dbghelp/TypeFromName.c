/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for SymGetTypeFromNameW
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>

int extract_msvc_dll(char szFile[MAX_PATH], char szPath[MAX_PATH]);
void cleanup_msvc_dll(void);

typedef BOOL (WINAPI *TYPE_FROM_NAME_W)(HANDLE, ULONG64, PCWSTR, PSYMBOL_INFOW);

static const struct
{
    PCSTR Name;
    ULONG Size;
    ULONG Tag;
} Types[] =
{
    { "wchar_t", 2, 17 },
    { "LONG64", 8, 17 },
    { "NTSTATUS", 4, 17 },
    { "CHAR", 1, 17 },
    { "_UNICODE_STRING", 8, 11 },
    { "FMIFS_MEDIA_FLAG", 4, 12 },
};

START_TEST(TypeFromName)
{
    TYPE_FROM_NAME_W TypeFromNameW = (TYPE_FROM_NAME_W)GetProcAddress(LoadLibraryW(L"dbghelp.dll"),
                                                                      "SymGetTypeFromNameW");
    char File[MAX_PATH], Path[MAX_PATH];
    HANDLE Process = GetCurrentProcess();
    DWORD64 Base;
    ULONG i;

    ok(TypeFromNameW != NULL, "SymGetTypeFromNameW missing\n");
    if (!TypeFromNameW || !extract_msvc_dll(File, Path))
        return;
    ok(SymInitialize(Process, Path, FALSE), "SymInitialize failed\n");
    Base = SymLoadModule64(Process, NULL, File, NULL, 0x600000, 0);
    ok(Base == 0x600000, "SymLoadModule64: %I64x\n", Base);
    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        BYTE Buffer[sizeof(SYMBOL_INFO) + 256], WideBuffer[sizeof(SYMBOL_INFOW) + 512];
        PSYMBOL_INFO Info = (PSYMBOL_INFO)Buffer;
        PSYMBOL_INFOW Wide = (PSYMBOL_INFOW)WideBuffer;
        WCHAR Name[64], Converted[64];
        BOOL Ret, RetW;

        memset(Buffer, 0, sizeof(Buffer));
        memset(WideBuffer, 0, sizeof(WideBuffer));
        Info->SizeOfStruct = sizeof(*Info);
        Info->MaxNameLen = 256;
        Wide->SizeOfStruct = sizeof(*Wide);
        Wide->MaxNameLen = 256;
        MultiByteToWideChar(CP_ACP, 0, Types[i].Name, -1, Name, ARRAYSIZE(Name));
        Ret = SymGetTypeFromName(Process, Base, Types[i].Name, Info);
        RetW = TypeFromNameW(Process, Base, Name, Wide);
        ok(Ret && RetW, "%s: %d %d\n", Types[i].Name, Ret, RetW);
        if (!Ret || !RetW)
            continue;
        MultiByteToWideChar(CP_ACP, 0, Info->Name, -1, Converted, ARRAYSIZE(Converted));
        ok(Wide->Index == Info->Index && Wide->TypeIndex == Info->TypeIndex && Wide->Size == Info->Size &&
           Wide->Tag == Info->Tag && Wide->NameLen == Info->NameLen && Wide->ModBase == Info->ModBase &&
           Wide->Flags == Info->Flags && !wcscmp(Wide->Name, Converted), "%s: W differs from A\n", Types[i].Name);
        ok(!wcscmp(Wide->Name, Name) && Wide->NameLen == wcslen(Name) && Wide->Size == Types[i].Size &&
           Wide->Tag == Types[i].Tag && Wide->ModBase == Base, "%s: [%ls] size %lu tag %lu\n", Types[i].Name, Wide->Name,
           Wide->Size, Wide->Tag);
    }
    {
        BYTE WideBuffer[sizeof(SYMBOL_INFOW) + 512];
        PSYMBOL_INFOW Wide = (PSYMBOL_INFOW)WideBuffer;

        memset(WideBuffer, 0, sizeof(WideBuffer));
        Wide->SizeOfStruct = sizeof(*Wide);
        Wide->MaxNameLen = 256;
        ok(!TypeFromNameW(Process, Base, L"NoSuchTypeAnywhere", Wide), "missing type found\n");
    }
    SymCleanup(Process);
    cleanup_msvc_dll();
}
