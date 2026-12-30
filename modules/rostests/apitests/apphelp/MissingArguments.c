/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application compatibility functions without a file or an output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <pseh/pseh2.h>
#include <wine/test.h>

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x5555)

typedef BOOL (WINAPI *GET_FILE_ATTRIBUTES)(LPCWSTR, PVOID *, LPDWORD);
typedef BOOL (WINAPI *FREE_FILE_ATTRIBUTES)(PVOID);
typedef BOOL (WINAPI *GET_MATCHING_EXE)(PVOID, LPCWSTR, LPCWSTR, LPCWSTR, DWORD, PVOID);
typedef BOOL (WINAPI *CHECK_RUN_APP)(HANDLE, PVOID, PVOID, PCWSTR, PVOID, PVOID, USHORT, PULONG, PVOID *, PULONG, PVOID *,
                                     PULONG, PULONG, PULONG64, PULONG);

static VOID CheckRunApp(CHECK_RUN_APP RunApp, PCWSTR Path, BOOL WantData, BOOL WantSize)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    PVOID Data = UNTOUCHED, SxsData = NULL;
    ULONG Size = 0x5555, SxsSize = 0, Fusion = 0, Flag2 = 0, Reason = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Flag1 = 0;
    BOOL Result = FALSE;

    _SEH2_TRY
    {
        Result = RunApp(File, NULL, NULL, Path, NULL, NULL, 0, &Reason, WantData ? &Data : NULL, WantSize ? &Size : NULL,
                        &SxsData, &SxsSize, &Fusion, &Flag1, &Flag2);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CloseHandle(File);

    ok(Status == STATUS_SUCCESS && Result, "Data %d, size %d: exception 0x%lx, result %d\n", WantData, WantSize, Status, Result);
    if (WantData && WantSize)
    {
        ok(Data != NULL && Data != UNTOUCHED && Size != 0 && Size != 0x5555, "Data %p of %lu bytes\n", Data, Size);
        if (Data != UNTOUCHED)
            HeapFree(GetProcessHeap(), 0, Data);
    }
    else
    {
        ok(Data == UNTOUCHED && Size == 0x5555, "Data %d, size %d: %p of %lu bytes\n", WantData, WantSize, Data, Size);
    }
}

START_TEST(MissingArguments)
{
    HMODULE Library = LoadLibraryW(L"apphelp.dll");
    GET_FILE_ATTRIBUTES GetAttributes = (GET_FILE_ATTRIBUTES)GetProcAddress(Library, "SdbGetFileAttributes");
    FREE_FILE_ATTRIBUTES FreeAttributes = (FREE_FILE_ATTRIBUTES)GetProcAddress(Library, "SdbFreeFileAttributes");
    GET_MATCHING_EXE GetMatchingExe = (GET_MATCHING_EXE)GetProcAddress(Library, "SdbGetMatchingExe");
    CHECK_RUN_APP RunApp = (CHECK_RUN_APP)GetProcAddress(Library, "ApphelpCheckRunAppEx");
    static ULONG64 Result[1024];
    WCHAR Path[MAX_PATH];
    PVOID Attributes;
    DWORD Count;

    if (!GetAttributes || !FreeAttributes || !GetMatchingExe)
    {
        skip("The functions are missing\n");
        return;
    }
    GetModuleFileNameW(NULL, Path, _countof(Path));

    Attributes = UNTOUCHED;
    Count = 0;
    ok_int(GetAttributes(Path, &Attributes, &Count), TRUE);
    ok(Attributes != NULL && Attributes != UNTOUCHED, "Attributes %p\n", Attributes);
    ok(Count != 0, "No attributes\n");
    ok_int(FreeAttributes(Attributes), TRUE);

    Attributes = UNTOUCHED;
    Count = 0x5555;
    ok_int(GetAttributes(L"C:\\missing directory\\missing.exe", &Attributes, &Count), FALSE);
    ok_ptr(Attributes, NULL);
    ok_int(Count, 0);

    ok_int(GetAttributes(Path, NULL, &Count), FALSE);
    ok_int(GetAttributes(Path, &Attributes, NULL), FALSE);
    ok_int(FreeAttributes(NULL), TRUE);

    ok_int(GetMatchingExe(NULL, NULL, NULL, NULL, 0, Result), FALSE);

    if (!RunApp)
    {
        skip("ApphelpCheckRunAppEx is missing\n");
        return;
    }
    CheckRunApp(RunApp, Path, TRUE, TRUE);
    CheckRunApp(RunApp, Path, FALSE, TRUE);
    CheckRunApp(RunApp, Path, TRUE, FALSE);
    CheckRunApp(RunApp, Path, FALSE, FALSE);
}
