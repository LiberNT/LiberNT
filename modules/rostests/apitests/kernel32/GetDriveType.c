#include "precomp.h"

#define IS_DRIVE_TYPE_VALID(type) ((type) != DRIVE_UNKNOWN && (type) != DRIVE_NO_ROOT_DIR)

static VOID
TestDriveStrings(VOID)
{
    CHAR Ansi[26 * 4 + 2], Expected[ARRAYSIZE(Ansi)];
    WCHAR Wide[ARRAYSIZE(Ansi)];
    DWORD Drives, Index, Length = 0, Size, Required, Copied, Result, Error;

    Drives = GetLogicalDrives();
    ok(Drives != 0, "Empty drive map, error %lu\n", GetLastError());
    for (Index = 0; Index < 26; ++Index)
    {
        if (Drives & (1UL << Index))
        {
            Expected[Length++] = 'A' + Index;
            Expected[Length++] = ':';
            Expected[Length++] = '\\';
            Expected[Length++] = 0;
        }
    }

    Required = Length + 1;
    ok_eq_ulong(GetLogicalDriveStringsW(0, NULL), Required);
    ok_eq_ulong(GetLogicalDriveStringsA(0, NULL), Required);
    for (Size = 0; Size <= Required + 1; ++Size)
    {
        memset(Ansi, '!', sizeof(Ansi));
        for (Index = 0; Index < ARRAYSIZE(Wide); ++Index)
            Wide[Index] = L'!';
        SetLastError(42);
        Result = GetLogicalDriveStringsW(Size, Wide);
        Error = GetLastError();
        ok_eq_ulong(Result, Size < Required ? Required : Length);
        ok_eq_ulong(Error, 42);
        SetLastError(42);
        Result = GetLogicalDriveStringsA(Size, Ansi);
        Error = GetLastError();
        ok_eq_ulong(Result, Size < Required ? Required : Length);
        ok_eq_ulong(Error, 42);

        /* The last complete drive needs room for a second terminator. */
        Copied = Size ? ((Size - 1) / 4) * 4 : 0;
        for (Index = 0; Index < Required + 1; ++Index)
        {
            CHAR Value = Index < Copied ? Expected[Index] : (Copied && Index == Copied) ? 0 : '!';
            ok(Ansi[Index] == Value && Wide[Index] == (WCHAR)Value,
               "Size %lu, index %lu: A %#x W %#x, expected %#x\n", Size, Index, Ansi[Index], Wide[Index], Value);
        }
    }
}

static VOID
TestDriveSpace(VOID)
{
    DWORD Sectors = 42, Bytes = 42, Free = 42, Total = 42, Error;
    ULARGE_INTEGER Available, Capacity, Unused;
    WCHAR Path[MAX_PATH];
    BOOL Result;

    Result = GetDiskFreeSpaceW(L"", &Sectors, &Bytes, &Free, &Total);
    Error = GetLastError();
    ok(!Result, "Empty path succeeded\n");
    ok_eq_ulong(Error, ERROR_PATH_NOT_FOUND);
    ok_eq_ulong(Sectors, 42);
    ok_eq_ulong(Bytes, 42);
    ok_eq_ulong(Total, 42);
    if (!GetTempFileNameW(L".", L"drv", 0, Path))
    {
        ok(FALSE, "Cannot create temp file, error %lu\n", GetLastError());
        return;
    }
    if (wcslen(Path) + 2 <= ARRAYSIZE(Path))
    {
        SIZE_T End = wcslen(Path);
        UINT Current = GetDriveTypeW(NULL);

        ok_eq_uint(GetDriveTypeW(Path), DRIVE_NO_ROOT_DIR);
        Path[End] = L'\\';
        Path[End + 1] = 0;
        ok_eq_uint(GetDriveTypeW(Path), Current);
        Path[End] = 0;
    }
    Result = GetDiskFreeSpaceW(Path, &Sectors, &Bytes, &Free, &Total);
    Error = GetLastError();
    ok(!Result, "Ordinary file accepted\n");
    ok_eq_ulong(Error, ERROR_DIRECTORY);
    ok_eq_ulong(Bytes, 0);
    ok_eq_ulong(Sectors, 42);
    ok_eq_ulong(Total, 42);
    ok(DeleteFileW(Path), "Cannot delete test file\n");
    Bytes = 42;
    Result = GetDiskFreeSpaceW(Path, &Sectors, &Bytes, &Free, &Total);
    Error = GetLastError();
    ok(!Result, "Missing directory accepted\n");
    ok_eq_ulong(Error, ERROR_FILE_NOT_FOUND);
    ok_eq_ulong(Bytes, 0);
    Capacity.QuadPart = 42;
    Result = GetDiskFreeSpaceExW(Path, &Available, &Capacity, &Unused);
    Error = GetLastError();
    ok(!Result, "Missing directory accepted by extended query\n");
    ok_eq_ulong(Error, ERROR_PATH_NOT_FOUND);
    ok_eq_longlong(Capacity.QuadPart, 42);
    ok(GetDiskFreeSpaceA(".", &Sectors, &Bytes, &Free, &Total), "Space query failed\n");
    ok(Bytes && Sectors && Total && Total >= Free, "Invalid disk geometry\n");
    ok(GetDiskFreeSpaceExW(L".", &Available, &Capacity, &Unused), "Extended space query failed\n");
    ok(Available.QuadPart <= Unused.QuadPart, "Caller space exceeds physical free space\n");
    if (Total != MAXDWORD)
        ok_eq_longlong(Capacity.QuadPart, (ULONGLONG)Sectors * Bytes * Total);
    ok(GetDiskFreeSpaceW(NULL, NULL, NULL, NULL, NULL), "Current drive query failed\n");
    ok(GetDiskFreeSpaceExA(NULL, NULL, NULL, NULL), "Current drive extended query failed\n");
}

START_TEST(GetDriveType)
{
    UINT Type, Type2, i;
    WCHAR Path[MAX_PATH];

    TestDriveStrings();
    TestDriveSpace();

    /* Note: Successful calls can set last error to at least ERROR_NOT_A_REPARSE_POINT, we don't test it here */
    SetLastError(0xdeadbeaf);

    Type = GetDriveTypeW(L"");
    ok(Type == DRIVE_NO_ROOT_DIR, "Expected DRIVE_NO_ROOT_DIR, got %u\n", Type);

    Type = GetDriveTypeW(L"\nC:\\");
    ok(Type == DRIVE_NO_ROOT_DIR, "Expected DRIVE_NO_ROOT_DIR, got %u\n", Type);

    Type = GetDriveTypeW(L"Q:\\");
    ok(Type == DRIVE_NO_ROOT_DIR, "Expected DRIVE_NO_ROOT_DIR, got %u\n", Type);

    ok(GetLastError() == 0xdeadbeaf, "Expected no errors, got %lu\n", GetLastError());

    /* Drive root is accepted without ending slash */
    Type = GetDriveTypeW(L"C:");
    ok(IS_DRIVE_TYPE_VALID(Type), "Expected valid drive type, got %u\n", Type);

    Type = GetDriveTypeW(L"C:\\");
    ok(IS_DRIVE_TYPE_VALID(Type), "Expected valid drive type, got %u\n", Type);

    Type = GetDriveTypeW(NULL);
    ok(IS_DRIVE_TYPE_VALID(Type), "Expected valid drive type, got %u\n", Type);

    i = GetCurrentDirectoryW(sizeof(Path)/sizeof(Path[0]), Path);
    if (i)
    {
        /* No trailing backslash returned unless we're at the drive root */
        if (Path[i - 1] != L'\\')
        {
            SetLastError(0xdeadbeaf);
            Type2 = GetDriveTypeW(Path);
            ok(Type2 == DRIVE_NO_ROOT_DIR, "Expected DRIVE_NO_ROOT_DIR, got %u\n", Type2);
            ok(GetLastError() == 0xdeadbeaf, "Expected no errors, got %lu\n", GetLastError());

            StringCchCopyW(Path + i, MAX_PATH - i, L"\\");
        }
        Type2 = GetDriveTypeW(Path);
        ok(Type == Type2, "Types are not equal: %u != %u\n", Type, Type2);
    }

    i = GetSystemDirectoryW(Path, sizeof(Path)/sizeof(Path[0]));
    if (i)
    {
        /* Note: there is no backslash at the end of Path */
        SetLastError(0xdeadbeaf);
        Type = GetDriveTypeW(Path);
        ok(Type == DRIVE_NO_ROOT_DIR, "Expected DRIVE_NO_ROOT_DIR, got %u\n", Type);
        ok(GetLastError() == 0xdeadbeaf, "Expected no errors, got %lu\n", GetLastError());

        StringCchCopyW(Path + i, MAX_PATH - i, L"\\");
        Type = GetDriveTypeW(Path);
        ok(IS_DRIVE_TYPE_VALID(Type), "Expected valid drive type, got %u\n", Type);

        StringCchCopyW(Path + i, MAX_PATH - i, L"/");
        Type = GetDriveTypeW(Path);
        ok(IS_DRIVE_TYPE_VALID(Type), "Expected valid drive type, got %u\n", Type);

        StringCchCopyW(Path + i, MAX_PATH - i, L"\\\\");
        Type = GetDriveTypeW(Path);
        ok(IS_DRIVE_TYPE_VALID(Type), "Expected valid drive type, got %u\n", Type);
    }
}
