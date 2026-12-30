/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setup puts the boot loader's network drivers on the system partition with the boot manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "base/setup/lib/efiboot.c"

#undef printf
int printf(const char *, ...);

#define SOURCE_DRIVERS L"\\Src\\Windows\\Boot\\EFI\\drivers"
#define TARGET_DRIVERS L"\\Sys\\EFI\\BOOT\\drivers"

static unsigned Checks, Failures;
static const WCHAR *DriverFiles[3];
static ULONG DriverCount, NextEntry, CopyCount, OpenHandles;
static WCHAR Copies[8][2][MAX_PATH];
static BOOLEAN DriversDirectoryMade, BootDirectoryMade, FailDriverCopy;
static UCHAR Image[0x200];

#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("check failed: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static BOOLEAN Same(PCWSTR a, PCWSTR b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static VOID Append(PWSTR Path, SIZE_T Chars, PCWSTR Part)
{
    SIZE_T n = 0;

    while (Path[n])
        n++;
    if (n && Path[n - 1] != L'\\' && *Part != L'\\' && n + 1 < Chars)
        Path[n++] = L'\\';
    if (n && Path[n - 1] == L'\\' && *Part == L'\\')
        Part++;
    while (*Part && n + 1 < Chars)
        Path[n++] = *Part++;
    Path[n] = 0;
}

NTSTATUS CombinePaths(PWSTR PathBuffer, SIZE_T cchPathSize, ULONG NumberOfPathComponents, ...)
{
    va_list Parts;

    PathBuffer[0] = 0;
    va_start(Parts, NumberOfPathComponents);
    while (NumberOfPathComponents--)
        Append(PathBuffer, cchPathSize, va_arg(Parts, PCWSTR));
    va_end(Parts);
    return STATUS_SUCCESS;
}

BOOLEAN DoesPathExist(HANDLE Root, PCWSTR Path, BOOLEAN IsDirectory)
{
    if (IsDirectory)
        return DriverCount && Same(Path, SOURCE_DRIVERS);
    return Same(Path, L"\\Src\\Windows\\Boot\\EFI\\bootmgfw.efi");
}

NTSTATUS OpenAndMapFile(HANDLE Root, PCWSTR Path, PHANDLE File, PULONG Size, PHANDLE Section, PVOID *Base, BOOLEAN Write)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Image;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Image + 0x80);

    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = 0x80;
    Nt->Signature = IMAGE_NT_SIGNATURE;
    Nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    *File = *Section = NULL;
    *Base = Image;
    if (Size)
        *Size = sizeof(Image);
    return STATUS_SUCCESS;
}

BOOLEAN UnMapFile(HANDLE Section, PVOID Base) { return TRUE; }

NTSTATUS NTAPI RtlImageNtHeaderEx(ULONG Flags, PVOID Base, ULONG64 Size, PIMAGE_NT_HEADERS *Headers)
{
    *Headers = (PIMAGE_NT_HEADERS)(Image + 0x80);
    return STATUS_SUCCESS;
}

NTSTATUS SetupCreateDirectory(PCWSTR Path)
{
    if (Same(Path, TARGET_DRIVERS))
        DriversDirectoryMade = TRUE;
    if (Same(Path, L"\\Sys\\EFI\\BOOT"))
        BootDirectoryMade = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS SetupCopyFile(PCWSTR Source, PCWSTR Target, BOOLEAN FailIfExists)
{
    if (FailDriverCopy && !Same(Target, L"\\Sys\\EFI\\BOOT\\bootx64.efi"))
        return STATUS_DISK_FULL;
    if (CopyCount < RTL_NUMBER_OF(Copies))
    {
        Copies[CopyCount][0][0] = Copies[CopyCount][1][0] = 0;
        Append(Copies[CopyCount][0], MAX_PATH, Source);
        Append(Copies[CopyCount][1], MAX_PATH, Target);
    }
    CopyCount++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb,
                          ULONG Share, ULONG Options)
{
    WCHAR Path[MAX_PATH] = {0};

    RtlCopyMemory(Path, Attributes->ObjectName->Buffer, Attributes->ObjectName->Length);
    if (!DriverCount || !Same(Path, SOURCE_DRIVERS))
        return STATUS_OBJECT_PATH_NOT_FOUND;
    *Handle = (HANDLE)0x44;
    OpenHandles++;
    NextEntry = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    if (Handle == (HANDLE)0x44)
        OpenHandles--;
    return STATUS_SUCCESS;
}

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source)
{
    SIZE_T n = 0;

    while (Source && Source[n])
        n++;
    String->Buffer = (PWSTR)Source;
    String->Length = (USHORT)(n * sizeof(WCHAR));
    String->MaximumLength = String->Length + sizeof(WCHAR);
}

/* Two directory entries come first, as on every volume, then a subdirectory, then the drivers */
NTSTATUS NTAPI NtQueryDirectoryFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Iosb,
                                    PVOID Buffer, ULONG Length, FILE_INFORMATION_CLASS Class, BOOLEAN Single,
                                    PUNICODE_STRING Pattern, BOOLEAN Restart)
{
    static const WCHAR *Directories[] = { L".", L"..", L"old" };
    PFILE_DIRECTORY_INFORMATION Info = Buffer;
    PCWSTR Name;
    ULONG n = 0;

    if (Restart)
        NextEntry = 0;
    if (NextEntry >= RTL_NUMBER_OF(Directories) + DriverCount)
        return STATUS_NO_MORE_FILES;
    RtlZeroMemory(Info, FIELD_OFFSET(FILE_DIRECTORY_INFORMATION, FileName));
    if (NextEntry < RTL_NUMBER_OF(Directories))
    {
        Name = Directories[NextEntry];
        Info->FileAttributes = FILE_ATTRIBUTE_DIRECTORY;
    }
    else
    {
        Name = DriverFiles[NextEntry - RTL_NUMBER_OF(Directories)];
        Info->FileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    }
    NextEntry++;
    for (; Name[n]; n++)
        Info->FileName[n] = Name[n];
    Info->FileNameLength = n * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static BOOLEAN Copied(PCWSTR Source, PCWSTR Target)
{
    ULONG i;

    for (i = 0; i < CopyCount && i < RTL_NUMBER_OF(Copies); i++)
    {
        if (Same(Copies[i][0], Source) && Same(Copies[i][1], Target))
            return TRUE;
    }
    return FALSE;
}

static NTSTATUS Install(ULONG Drivers, BOOLEAN Fail)
{
    static UNICODE_STRING System = RTL_CONSTANT_STRING(L"\\Sys"), Source = RTL_CONSTANT_STRING(L"\\Src");

    DriverCount = Drivers;
    FailDriverCopy = Fail;
    CopyCount = 0;
    DriversDirectoryMade = BootDirectoryMade = FALSE;
    return InstallEfiLoaderFiles(&System, &Source, FALSE, NULL);
}

int main(void)
{
    NTSTATUS Status;

    DriverFiles[0] = L"SnpDxe.efi";
    DriverFiles[1] = L"TcpDxe.efi";
    DriverFiles[2] = L"HttpDxe.efi";

    Status = Install(3, FALSE);
    CHECK(Status == STATUS_SUCCESS, "install with drivers returned %08x", (unsigned)Status);
    CHECK(BootDirectoryMade && DriversDirectoryMade, "the drivers directory was not made");
    CHECK(Copied(L"\\Src\\Windows\\Boot\\EFI\\bootmgfw.efi", L"\\Sys\\EFI\\BOOT\\bootx64.efi"), "the boot manager was not copied");
    CHECK(Copied(SOURCE_DRIVERS L"\\SnpDxe.efi", TARGET_DRIVERS L"\\SnpDxe.efi"), "SnpDxe.efi was not copied");
    CHECK(Copied(SOURCE_DRIVERS L"\\TcpDxe.efi", TARGET_DRIVERS L"\\TcpDxe.efi"), "TcpDxe.efi was not copied");
    CHECK(Copied(SOURCE_DRIVERS L"\\HttpDxe.efi", TARGET_DRIVERS L"\\HttpDxe.efi"), "HttpDxe.efi was not copied");
    CHECK(CopyCount == 4, "%u files copied, expected 4", (unsigned)CopyCount);
    CHECK(OpenHandles == 0, "%u handles left open", (unsigned)OpenHandles);

    Status = Install(3, TRUE);
    CHECK(Status == STATUS_DISK_FULL, "a driver that cannot be copied gave %08x", (unsigned)Status);
    CHECK(OpenHandles == 0, "%u handles left open after a failure", (unsigned)OpenHandles);

    Status = Install(0, FALSE);
    CHECK(Status == STATUS_SUCCESS, "install without drivers returned %08x", (unsigned)Status);
    CHECK(CopyCount == 1 && !DriversDirectoryMade, "without drivers %u files were copied", (unsigned)CopyCount);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
