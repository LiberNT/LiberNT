/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the programs a process can be made of, how they are found, and what the process is told
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/psfuncs.h>

#define KEPT 0xdead

/* No type, the error is the one given */
#define NONE(Error) (0x10000 | (Error))
#define OPTIONS_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\"
#define KEY_MISSING 0x4000
#define HAVE_MANIFEST 0x2000

typedef struct _FAKE_IMAGE
{
    IMAGE_DOS_HEADER Dos;
    IMAGE_NT_HEADERS Nt;
    IMAGE_SECTION_HEADER Section;
} FAKE_IMAGE;

typedef struct _CHILD
{
    DWORD Error;
    WCHAR Image[MAX_PATH], Command[2 * MAX_PATH], Title[MAX_PATH];
    HANDLE Console, Input, Output, Failure;
    ULONG Flags, RuntimeLength;
    PVOID Runtime;
} CHILD;

static WCHAR Folder[MAX_PATH], System[MAX_PATH];
static PROCESS_INFORMATION Untouched;

/* Writes the working folder for each @ and the system directory for each # */
static PWSTR
Expand(PWSTR Buffer, SIZE_T Count, PCWSTR Text)
{
    PWSTR To = Buffer;

    if (!Text)
        return NULL;
    for (; *Text; Text++)
    {
        PCWSTR Part = *Text == L'@' ? Folder : *Text == L'#' ? System : NULL;

        if (Part)
        {
            StringCchCopyW(To, Count - (To - Buffer), Part);
            To += wcslen(To);
        }
        else
        {
            *To++ = *Text;
        }
    }
    *To = UNICODE_NULL;
    return Buffer;
}

static void
FillText(PWSTR Buffer, WCHAR Character, SIZE_T Count)
{
    while (Count)
        Buffer[--Count] = Character;
}

static void
ReadText(HANDLE Process, const UNICODE_STRING *Text, PWSTR Buffer, SIZE_T Count)
{
    SIZE_T Length = min(Text->Length, (Count - 1) * sizeof(WCHAR));

    if (!Length || !ReadProcessMemory(Process, Text->Buffer, Buffer, Length, NULL))
        Length = 0;
    Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
}

/* Makes a process that never runs and reads what it would be told */
static void
Start(CHILD *Child, PCWSTR Application, PCWSTR Command, BOOL Inherit, DWORD Flags, PVOID Environment, PCWSTR Directory,
      STARTUPINFOW *Startup)
{
    static WCHAR Buffer[0x9000];
    STARTUPINFOW Plain = { sizeof(Plain) };
    PROCESS_INFORMATION Process = Untouched;
    PROCESS_BASIC_INFORMATION Basic;
    RTL_USER_PROCESS_PARAMETERS Parameters;
    PEB Peb;
    BOOL Result;

    ZeroMemory(Child, sizeof(*Child));
    if (Command)
        wcscpy(Buffer, Command);
    SetLastError(KEPT);
    Result = CreateProcessW(Application, Command ? Buffer : NULL, NULL, NULL, Inherit, Flags | CREATE_SUSPENDED, Environment,
                            Directory, Startup ? Startup : &Plain, &Process);
    if (!Result)
    {
        Child->Error = GetLastError();
        ok(!Process.hProcess && !Process.hThread && !Process.dwProcessId && !Process.dwThreadId, "the information was kept\n");
        return;
    }
    ok(NT_SUCCESS(NtQueryInformationProcess(Process.hProcess, ProcessBasicInformation, &Basic, sizeof(Basic), NULL)) &&
       ReadProcessMemory(Process.hProcess, Basic.PebBaseAddress, &Peb, sizeof(Peb), NULL) &&
       ReadProcessMemory(Process.hProcess, Peb.ProcessParameters, &Parameters, sizeof(Parameters), NULL),
       "no parameters, error %lu\n", GetLastError());
    ReadText(Process.hProcess, &Parameters.ImagePathName, Child->Image, RTL_NUMBER_OF(Child->Image));
    ReadText(Process.hProcess, &Parameters.CommandLine, Child->Command, RTL_NUMBER_OF(Child->Command));
    ReadText(Process.hProcess, &Parameters.WindowTitle, Child->Title, RTL_NUMBER_OF(Child->Title));
    Child->Console = Parameters.ConsoleHandle;
    Child->Input = Parameters.StandardInput;
    Child->Output = Parameters.StandardOutput;
    Child->Failure = Parameters.StandardError;
    Child->Flags = Parameters.Flags;
    Child->Runtime = Parameters.RuntimeData.Buffer;
    Child->RuntimeLength = Parameters.RuntimeData.Length;
    TerminateProcess(Process.hProcess, 0);
    if (Flags & (DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS))
        DebugActiveProcessStop(Process.dwProcessId);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void
WriteTestFile(PCWSTR Name, const void *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    HANDLE File = CreateFileW(Expand(Path, MAX_PATH, Name), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written;

    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Path, GetLastError());
    ok(WriteFile(File, Data, Size, &Written, NULL), "%S: error %lu\n", Path, GetLastError());
    CloseHandle(File);
}

/* A program of one page that is never run */
static void
FillImage(FAKE_IMAGE *Image)
{
    PIMAGE_NT_HEADERS Own = RtlImageNtHeader(GetModuleHandleW(NULL));

    ZeroMemory(Image, sizeof(*Image));
    Image->Dos.e_magic = IMAGE_DOS_SIGNATURE;
    Image->Dos.e_lfanew = FIELD_OFFSET(FAKE_IMAGE, Nt);
    Image->Nt.Signature = IMAGE_NT_SIGNATURE;
    Image->Nt.FileHeader.Machine = Own->FileHeader.Machine;
    Image->Nt.FileHeader.NumberOfSections = 1;
    Image->Nt.FileHeader.SizeOfOptionalHeader = sizeof(Image->Nt.OptionalHeader);
    Image->Nt.FileHeader.Characteristics = Own->FileHeader.Characteristics & ~IMAGE_FILE_RELOCS_STRIPPED;
    Image->Nt.OptionalHeader.Magic = Own->OptionalHeader.Magic;
    Image->Nt.OptionalHeader.SizeOfCode = 0x200;
    Image->Nt.OptionalHeader.AddressOfEntryPoint = 0x1000;
    Image->Nt.OptionalHeader.BaseOfCode = 0x1000;
    Image->Nt.OptionalHeader.ImageBase = Own->OptionalHeader.ImageBase & ~(ULONG_PTR)0xFFFF;
    if (!Image->Nt.OptionalHeader.ImageBase)
        Image->Nt.OptionalHeader.ImageBase = 0x10000000;
    Image->Nt.OptionalHeader.SectionAlignment = 0x1000;
    Image->Nt.OptionalHeader.FileAlignment = 0x200;
    Image->Nt.OptionalHeader.MajorOperatingSystemVersion = 6;
    Image->Nt.OptionalHeader.MajorSubsystemVersion = 6;
    Image->Nt.OptionalHeader.MinorSubsystemVersion = 2;
    Image->Nt.OptionalHeader.SizeOfImage = 0x2000;
    Image->Nt.OptionalHeader.SizeOfHeaders = 0x200;
    Image->Nt.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Image->Nt.OptionalHeader.DllCharacteristics = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT;
    Image->Nt.OptionalHeader.SizeOfStackReserve = 0x100000;
    Image->Nt.OptionalHeader.SizeOfStackCommit = 0x1000;
    Image->Nt.OptionalHeader.SizeOfHeapReserve = 0x100000;
    Image->Nt.OptionalHeader.SizeOfHeapCommit = 0x1000;
    Image->Nt.OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    memcpy(Image->Section.Name, ".text", 6);
    Image->Section.Misc.VirtualSize = 0x200;
    Image->Section.VirtualAddress = 0x1000;
    Image->Section.SizeOfRawData = 0x200;
    Image->Section.PointerToRawData = 0x200;
    Image->Section.Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
}

static void
WriteImage(PCWSTR Name, const FAKE_IMAGE *Image)
{
    static BYTE File[0x400];

    C_ASSERT(sizeof(*Image) <= 0x200);
    memcpy(File, Image, sizeof(*Image));
    WriteTestFile(Name, File, sizeof(File));
}

static void
CheckFile(PCSTR Label, PCWSTR Name, DWORD Error, DWORD Type)
{
    WCHAR Path[MAX_PATH];
    DWORD Found = KEPT, TypeError;
    CHILD Child;
    BOOL Result;

    Expand(Path, MAX_PATH, Name);
    Start(&Child, Path, NULL, FALSE, 0, NULL, NULL, NULL);
    ok(Child.Error == Error, "%s: error %lu, expected %lu\n", Label, Child.Error, Error);
    SetLastError(KEPT);
    Result = GetBinaryTypeW(Path, &Found);
    TypeError = GetLastError();
    if (Type & 0x10000)
        ok(!Result && NONE(TypeError) == Type && Found == KEPT, "%s: result %d, error %lu, type %lu\n", Label, Result, TypeError, Found);
    else
        ok(Result && Found == Type && TypeError == KEPT, "%s: result %d, error %lu, type %lu\n", Label, Result, TypeError, Found);
}

static void
TestImages(void)
{
    static const struct
    {
        PCSTR Label;
        USHORT Machine, Clear, Set, Subsystem, Major, Minor;
        DWORD Error, Type;
    } Images[] =
    {
        { "plain", 0, 0, 0, 3, 6, 2, 0, SCS_64BIT_BINARY },
        { "windows", 0, 0, 0, 2, 6, 2, 0, SCS_64BIT_BINARY },
        { "dll", 0, 0, IMAGE_FILE_DLL, 3, 6, 2, ERROR_BAD_EXE_FORMAT, NONE(ERROR_BAD_EXE_FORMAT) },
        { "not executable", 0, IMAGE_FILE_EXECUTABLE_IMAGE, 0, 3, 6, 2, ERROR_BAD_EXE_FORMAT, NONE(ERROR_BAD_EXE_FORMAT) },
        { "other machine", IMAGE_FILE_MACHINE_IA64, 0, 0, 3, 6, 2, ERROR_BAD_EXE_FORMAT, NONE(ERROR_BAD_EXE_FORMAT) },
        { "no subsystem", 0, 0, 0, 0, 6, 2, ERROR_CHILD_NOT_COMPLETE, SCS_64BIT_BINARY },
        { "native", 0, 0, 0, 1, 6, 2, ERROR_CHILD_NOT_COMPLETE, SCS_64BIT_BINARY },
        { "posix", 0, 0, 0, 7, 6, 2, ERROR_CHILD_NOT_COMPLETE, SCS_POSIX_BINARY },
        { "efi", 0, 0, 0, 10, 6, 2, ERROR_CHILD_NOT_COMPLETE, SCS_64BIT_BINARY },
        { "version 3.9", 0, 0, 0, 3, 3, 9, ERROR_BAD_EXE_FORMAT, SCS_64BIT_BINARY },
        { "version 3.10", 0, 0, 0, 3, 3, 10, 0, SCS_64BIT_BINARY },
        { "version 10.0", 0, 0, 0, 3, 10, 0, 0, SCS_64BIT_BINARY },
        { "version 10.1", 0, 0, 0, 3, 10, 1, ERROR_BAD_EXE_FORMAT, SCS_64BIT_BINARY },
        { "version 11.0", 0, 0, 0, 3, 11, 0, ERROR_BAD_EXE_FORMAT, SCS_64BIT_BINARY },
        { "native 11.0", 0, 0, 0, 1, 11, 0, ERROR_CHILD_NOT_COMPLETE, SCS_64BIT_BINARY },
    };
    static const struct
    {
        PCSTR Label;
        PCWSTR Name;
        PCSTR Data;
        DWORD Size, Error, Type;
    } Files[] =
    {
        { "empty program", L"@f.exe", "", 0, ERROR_BAD_EXE_FORMAT, NONE(ERROR_BAD_EXE_FORMAT) },
        { "text program", L"@f.exe", "some text here", 14, ERROR_EXE_MACHINE_TYPE_MISMATCH, SCS_DOS_BINARY },
        { "text command", L"@f.com", "some text here", 14, ERROR_EXE_MACHINE_TYPE_MISMATCH, SCS_DOS_BINARY },
        { "text shortcut", L"@f.pif", "some text here", 14, ERROR_EXE_MACHINE_TYPE_MISMATCH, SCS_PIF_BINARY },
        { "text", L"@f.txt", "some text here", 14, ERROR_BAD_EXE_FORMAT, NONE(ERROR_BAD_EXE_FORMAT) },
        { "zeros", L"@f.exe", "\0\0\0\0\0\0\0\0\0\0\0\0\0", 14, ERROR_FILE_CORRUPT, SCS_DOS_BINARY },
        { "ones", L"@f.exe", "\xff\xff\xff\xff\xff\xff\xff\xff", 8, ERROR_FILE_CORRUPT, SCS_DOS_BINARY },
        { "dos text", L"@f.txt", "MZ text", 7, ERROR_EXE_MACHINE_TYPE_MISMATCH, SCS_DOS_BINARY },
        { "dos batch", L"@f.bat", "MZ text", 7, ERROR_EXE_MACHINE_TYPE_MISMATCH, SCS_DOS_BINARY },
        { "empty batch", L"@f.bat", "", 0, ERROR_BAD_EXE_FORMAT, NONE(ERROR_BAD_EXE_FORMAT) },
        { "short batch", L"@f.bat", "x", 1, 0, NONE(ERROR_BAD_EXE_FORMAT) },
    };
    FAKE_IMAGE Image;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Images); i++)
    {
        FillImage(&Image);
        if (Images[i].Machine)
            Image.Nt.FileHeader.Machine = Images[i].Machine;
        Image.Nt.FileHeader.Characteristics &= ~Images[i].Clear;
        Image.Nt.FileHeader.Characteristics |= Images[i].Set;
        Image.Nt.OptionalHeader.Subsystem = Images[i].Subsystem;
        Image.Nt.OptionalHeader.MajorSubsystemVersion = Images[i].Major;
        Image.Nt.OptionalHeader.MinorSubsystemVersion = Images[i].Minor;
        WriteImage(L"@i.exe", &Image);
        CheckFile(Images[i].Label, L"@i.exe", Images[i].Error,
                  Images[i].Type == SCS_64BIT_BINARY && sizeof(PVOID) == 4 ? SCS_32BIT_BINARY : Images[i].Type);
    }
    for (i = 0; i < RTL_NUMBER_OF(Files); i++)
    {
        WriteTestFile(Files[i].Name, Files[i].Data, Files[i].Size);
        CheckFile(Files[i].Label, Files[i].Name, Files[i].Error, Files[i].Type);
    }
    CheckFile("missing", L"@zz.exe", ERROR_FILE_NOT_FOUND, NONE(ERROR_FILE_NOT_FOUND));
    CheckFile("missing folder", L"@zz\\zz.exe", ERROR_PATH_NOT_FOUND, NONE(ERROR_PATH_NOT_FOUND));
    CheckFile("folder", L"@sub", ERROR_ACCESS_DENIED, NONE(ERROR_ACCESS_DENIED));
    CheckFile("bad name", L"@a|b", ERROR_INVALID_NAME, NONE(ERROR_INVALID_NAME));
    CheckFile("quoted", L"\"me.exe\"", ERROR_INVALID_NAME, NONE(ERROR_INVALID_NAME));
    CheckFile("device", L"NUL", ERROR_BAD_EXE_FORMAT, NONE(ERROR_BAD_EXE_FORMAT));
}

typedef struct _NAME_TEST
{
    PCWSTR Application, Command;
    DWORD Error;
    PCWSTR Image, Line, Title;
} NAME_TEST;

static void
CheckNames(const NAME_TEST *Tests, ULONG Count)
{
    WCHAR Application[MAX_PATH], Command[MAX_PATH], Wanted[2 * MAX_PATH];
    CHILD Child;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        const NAME_TEST *Test = &Tests[i];

        Start(&Child, Expand(Application, MAX_PATH, Test->Application), Expand(Command, MAX_PATH, Test->Command), FALSE, 0, NULL,
              NULL, NULL);
        ok(Child.Error == Test->Error, "[%S] [%S]: error %lu, expected %lu\n", Test->Application, Test->Command, Child.Error,
           Test->Error);
        if (Test->Error || Child.Error)
            continue;
        ok(!lstrcmpiW(Child.Image, Expand(Wanted, RTL_NUMBER_OF(Wanted), Test->Image)), "[%S] [%S]: image [%S]\n",
           Test->Application, Test->Command, Child.Image);
        ok(!lstrcmpiW(Child.Command, Expand(Wanted, RTL_NUMBER_OF(Wanted), Test->Line)), "[%S] [%S]: line [%S]\n",
           Test->Application, Test->Command, Child.Command);
        ok(!lstrcmpiW(Child.Title, Expand(Wanted, RTL_NUMBER_OF(Wanted), Test->Title)), "[%S] [%S]: title [%S]\n",
           Test->Application, Test->Command, Child.Title);
    }
}

static void
TestNames(void)
{
    static const NAME_TEST Tests[] =
    {
        { L"@me.exe", L"x  y", 0, L"@me.exe", L"x  y", L"@me.exe" },
        { L"@me.exe", L" x", 0, L"@me.exe", L" x", L"@me.exe" },
        { L"me.exe", L"x", 0, L"@me.exe", L"x", L"me.exe" },
        { L"me.exe", NULL, 0, L"@me.exe", L"\"me.exe\"", L"me.exe" },
        { L"a b.exe", L"", 0, L"@a b.exe", L"\"a b.exe\"", L"a b.exe" },
        { L"@sub\\..\\.\\me.exe", L"x", 0, L"@sub\\..\\.\\me.exe", L"x", L"@sub\\..\\.\\me.exe" },
        { L"\\\\?\\@me.exe", L"x", 0, L"\\\\?\\@me.exe", L"x", L"\\\\?\\@me.exe" },
        { L"\\\\.\\@me.exe", L"x", 0, L"\\\\.\\@me.exe", L"x", L"\\\\.\\@me.exe" },
        { L"sub/../me.exe", L"x", 0, L"@me.exe", L"x", L"sub/../me.exe" },
        { L"me.exe  ", L"x", 0, L"@me.exe", L"x", L"me.exe  " },
        { L"me.exe.", L"x", 0, L"@me.exe", L"x", L"me.exe." },
        { L"noext", L"x", 0, L"@noext", L"x", L"noext" },
        { L"me", L"x", ERROR_FILE_NOT_FOUND },
        { L"", L"me.exe", ERROR_PATH_NOT_FOUND },

        { NULL, L"me y", 0, L"@me.exe", L"me y", L"@me.exe" },
        { NULL, L"me\ty", 0, L"@me.exe", L"me\ty", L"@me.exe" },
        { NULL, L".\\me.exe y", 0, L"@me.exe", L".\\me.exe y", L"@me.exe" },
        { NULL, L"\"me\" y", 0, L"@me.exe", L"\"me\" y", L"@me.exe" },
        { NULL, L"\"me\"y z", 0, L"@me.exe", L"\"me\"y z", L"@me.exe" },
        { NULL, L"\"me \" y", 0, L"@me.exe", L"\"me \" y", L"@me.exe" },
        { NULL, L"\"me", 0, L"@me.exe", L"\"me", L"@me.exe" },
        { NULL, L"\" me \" y", ERROR_FILE_NOT_FOUND },
        { NULL, L"\"me.exe y", ERROR_FILE_NOT_FOUND },
        { NULL, L"a b y", 0, L"@a b.exe", L"\"a b\" y", L"@a b.exe" },
        { NULL, L"a b", 0, L"@a b.exe", L"\"a b\"", L"@a b.exe" },
        { NULL, L"@a b.exe  y", 0, L"@a b.exe", L"\"@a b.exe\"  y", L"@a b.exe" },
        { NULL, L"only y", ERROR_FILE_NOT_FOUND },
        { NULL, L"noext y", ERROR_FILE_NOT_FOUND },
        { NULL, L"zz\\zz y", ERROR_FILE_NOT_FOUND },
        { NULL, L"a|b y", ERROR_FILE_NOT_FOUND },
        { NULL, L"", ERROR_INVALID_PARAMETER },
        { NULL, L" me y", ERROR_INVALID_PARAMETER },
        { NULL, L"\tme y", ERROR_INVALID_PARAMETER },
        { NULL, L"\"\"", ERROR_INVALID_PARAMETER },
        { NULL, L"\"\" me", ERROR_INVALID_PARAMETER },
        { NULL, L"dir y", ERROR_ACCESS_DENIED },
        { NULL, L"dir.exe y", ERROR_ACCESS_DENIED },
        { NULL, L"dir.exe", ERROR_ACCESS_DENIED },
        { NULL, L"\"dir.exe\" y", ERROR_ACCESS_DENIED },
        { NULL, L"\"dir.exe\"", ERROR_ACCESS_DENIED },
        { NULL, L"zz dir.exe y", ERROR_FILE_NOT_FOUND },
        { NULL, L"dir two y", 0, L"@dir two.exe", L"\"dir two\" y", L"@dir two.exe" },
        { NULL, L"sub y", ERROR_FILE_NOT_FOUND },
    };

    CheckNames(Tests, RTL_NUMBER_OF(Tests));
}

static void
TestBatchFiles(void)
{
    static const NAME_TEST Given[] =
    {
        { NULL, L"b.bat one", 0, L"@me.exe", L"@me.exe /c b.bat one", L"@me.exe" },
        { NULL, L"b.bat \"q\"", 0, L"@me.exe", L"@me.exe /c b.bat \"q\"", L"@me.exe" },
        { NULL, L"\"b.bat\" x", 0, L"@me.exe", L"@me.exe /c \"\"b.bat\" x\"", L"@me.exe" },
        { NULL, L"b c.bat x", 0, L"@me.exe", L"@me.exe /c \"\"b c.bat\" x\"", L"@me.exe" },
        { NULL, L"c.cmd", 0, L"@me.exe", L"@me.exe /c c.cmd", L"@me.exe" },
        { L"b c.bat", NULL, 0, L"@me.exe", L"@me.exe /c \"b c.bat\"", L"@me.exe" },
        { L"@b c.bat", L"\"zz\" x", 0, L"@me.exe", L"@me.exe /c \"zz\" x", L"@me.exe" },
        { NULL, L"b x", ERROR_FILE_NOT_FOUND },
    };
    static const NAME_TEST Default[] =
    {
        { NULL, L"b.bat x", 0, L"#cmd.exe", L"#cmd.exe /c b.bat x", L"#cmd.exe" },
    };
    static const NAME_TEST Relative[] =
    {
        { NULL, L"b.bat x", 0, L"@me.exe", L"me /c b.bat x", L"@me.exe" },
    };
    static const NAME_TEST Blank[] =
    {
        { NULL, L"b.bat x", 0, L"@a b.exe", L"\"@a b.exe\" /c b.bat x", L"@a b.exe" },
    };
    static const NAME_TEST Missing[] = { { NULL, L"b.bat x", ERROR_FILE_NOT_FOUND } };
    static const NAME_TEST Again[] = { { NULL, L"b.bat x", ERROR_BAD_EXE_FORMAT } };
    WCHAR Old[MAX_PATH], Path[MAX_PATH];
    DWORD Length = GetEnvironmentVariableW(L"COMSPEC", Old, RTL_NUMBER_OF(Old));

    SetEnvironmentVariableW(L"COMSPEC", Expand(Path, MAX_PATH, L"@me.exe"));
    CheckNames(Given, RTL_NUMBER_OF(Given));
    SetEnvironmentVariableW(L"COMSPEC", NULL);
    CheckNames(Default, RTL_NUMBER_OF(Default));
    SetEnvironmentVariableW(L"COMSPEC", L"");
    CheckNames(Default, RTL_NUMBER_OF(Default));
    SetEnvironmentVariableW(L"COMSPEC", L"me");
    CheckNames(Relative, RTL_NUMBER_OF(Relative));
    SetEnvironmentVariableW(L"COMSPEC", Expand(Path, MAX_PATH, L"@a b.exe"));
    CheckNames(Blank, RTL_NUMBER_OF(Blank));
    SetEnvironmentVariableW(L"COMSPEC", L"zz.exe");
    CheckNames(Missing, RTL_NUMBER_OF(Missing));
    SetEnvironmentVariableW(L"COMSPEC", Expand(Path, MAX_PATH, L"@b.bat"));
    CheckNames(Again, RTL_NUMBER_OF(Again));
    SetEnvironmentVariableW(L"COMSPEC", Length ? Old : NULL);
}

static void
TestDebuggers(void)
{
    static const struct
    {
        DWORD Type;
        PCWSTR Debugger;
        DWORD Flags;
        PCWSTR Command;
        DWORD Error;
        PCWSTR Image, Line;
        ULONG KeyFlag;
    } Tests[] =
    {
        { REG_SZ, L"\"@me.exe\" deb", 0, L"k32opt y", 0, L"@me.exe", L"\"@me.exe\" deb k32opt y", KEY_MISSING },
        { REG_SZ, L"me deb", 0, L"\"k32opt.exe\" y", 0, L"@me.exe", L"me deb \"k32opt.exe\" y", KEY_MISSING },
        { REG_SZ, L"@a b.exe", 0, L"k32opt y", 0, L"@a b.exe", L"\"@a b.exe\" k32opt y", KEY_MISSING },
        { REG_SZ, L"me deb", DEBUG_ONLY_THIS_PROCESS, L"k32opt y", 0, L"@k32opt.exe", L"k32opt y", 0 },
        { REG_SZ, L"", 0, L"k32opt y", 0, L"@k32opt.exe", L"k32opt y", 0 },
        { REG_EXPAND_SZ, L"me deb", 0, L"k32opt y", 0, L"@k32opt.exe", L"k32opt y", 0 },
        { REG_BINARY, L"me deb", 0, L"k32opt y", 0, L"@k32opt.exe", L"k32opt y", 0 },
        { REG_SZ, L"zz deb", 0, L"k32opt y", ERROR_FILE_NOT_FOUND },
        { REG_SZ, L" ", 0, L"k32opt y", ERROR_INVALID_PARAMETER },
        { REG_SZ, L"k32opt", 0, L"k32opt y", ERROR_INSUFFICIENT_BUFFER },
    };
    WCHAR Value[MAX_PATH + 1], Wanted[2 * MAX_PATH];
    CHILD Child;
    HKEY Key;
    ULONG i;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, OPTIONS_KEY L"k32opt.exe", 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        skip("no access to the image options\n");
        return;
    }
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Expand(Value, RTL_NUMBER_OF(Value), Tests[i].Debugger);
        ok_long(RegSetValueExW(Key, L"Debugger", 0, Tests[i].Type, (const BYTE *)Value, (lstrlenW(Value) + 1) * sizeof(WCHAR)), 0);
        Start(&Child, NULL, Tests[i].Command, FALSE, Tests[i].Flags, NULL, NULL, NULL);
        ok(Child.Error == Tests[i].Error, "debugger %lu: error %lu\n", i, Child.Error);
        if (Tests[i].Error || Child.Error)
            continue;
        ok(!lstrcmpiW(Child.Image, Expand(Wanted, RTL_NUMBER_OF(Wanted), Tests[i].Image)), "debugger %lu: image [%S]\n", i, Child.Image);
        ok(!lstrcmpiW(Child.Command, Expand(Wanted, RTL_NUMBER_OF(Wanted), Tests[i].Line)), "debugger %lu: line [%S]\n", i, Child.Command);
        ok((Child.Flags & KEY_MISSING) == Tests[i].KeyFlag, "debugger %lu: flags %lx\n", i, Child.Flags);
    }

    /* A longer value is no debugger */
    for (i = 259; i <= 260; i++)
    {
        FillText(Value, L'x', i);
        Value[i] = UNICODE_NULL;
        memcpy(Value, L"me ", 3 * sizeof(WCHAR));
        ok_long(RegSetValueExW(Key, L"Debugger", 0, REG_SZ, (const BYTE *)Value, (i + 1) * sizeof(WCHAR)), 0);
        Start(&Child, NULL, L"k32opt y", FALSE, 0, NULL, NULL, NULL);
        ok_long(Child.Error, 0);
        ok(!lstrcmpiW(Child.Image, Expand(Wanted, RTL_NUMBER_OF(Wanted), i == 259 ? L"@me.exe" : L"@k32opt.exe")),
           "length %lu: image [%S]\n", i, Child.Image);
    }
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, OPTIONS_KEY L"k32opt.exe");
}

static DWORD
StartFlags(DWORD Flags, PROCESS_INFORMATION *Process, STARTUPINFOW *Startup)
{
    WCHAR Command[] = L"me y";
    STARTUPINFOW Plain = { sizeof(Plain) };

    *Process = Untouched;
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, Flags | CREATE_SUSPENDED, NULL, NULL, Startup ? Startup : &Plain, Process))
        return GetLastError();
    TerminateProcess(Process->hProcess, 0);
    CloseHandle(Process->hThread);
    CloseHandle(Process->hProcess);
    return ERROR_SUCCESS;
}

/* A plain path is given to the process as it is, any other one becomes a full path */
static void
TestImageNames(void)
{
    static const struct
    {
        PCWSTR Name, Image;
    } Tests[] =
    {
        { L"@me.exe", L"@me.exe" },
        { L"@ME.exe", L"@ME.exe" },
        { L"@.\\me.exe", L"@.\\me.exe" },
        { L"@x\\..\\me.exe", L"@x\\..\\me.exe" },
        { L"@me.exe  ", L"@me.exe" },
        { L"@me.exe.", L"@me.exe." },
        { L"@me.exe. ", L"@me.exe." },
        { L"@x\\..\\me.exe ", L"@x\\..\\me.exe" },
        { L"@\\me.exe", L"@me.exe" },
        { L"@\\me.exe.", L"@me.exe" },
        { L"@\\x\\..\\me.exe", L"@me.exe" },
        { L"@x/../me.exe", L"@me.exe" },
        { L"\\\\?\\@me.exe", L"\\\\?\\@me.exe" },
        { L"\\\\.\\@me.exe", L"\\\\.\\@me.exe" },
        { L"\\\\.\\@x\\..\\me.exe ", L"\\\\.\\@me.exe" },
        { L"//?/@me.exe", L"\\\\?\\@me.exe" },
        { L"x\\..\\me.exe", L"@me.exe" },
        { L"me.exe. ", L"@me.exe" },
    };
    WCHAR Name[MAX_PATH], Image[MAX_PATH];
    CHILD Child;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Expand(Name, MAX_PATH, Tests[i].Name);
        Expand(Image, MAX_PATH, Tests[i].Image);
        Start(&Child, Name, L"me y", FALSE, 0, NULL, NULL, NULL);
        ok(!Child.Error && !wcscmp(Child.Image, Image), "[%S]: error %lu, image [%S]\n", Name, Child.Error, Child.Image);
        ok(!wcscmp(Child.Title, Name), "[%S]: title [%S]\n", Name, Child.Title);
    }
}

/* The console handle says what console the process gets before it has one */
static void
TestConsoles(void)
{
    static const struct
    {
        DWORD Flags;
        LONG_PTR Console;
    } Tests[] =
    {
        { DETACHED_PROCESS, -1 },
        { DETACHED_PROCESS | CREATE_NO_WINDOW, -1 },
        { CREATE_NEW_CONSOLE, -2 },
        { CREATE_NEW_CONSOLE | CREATE_NO_WINDOW, -2 },
        { CREATE_NO_WINDOW, -3 },
    };
    CHILD Child;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Start(&Child, NULL, L"me y", FALSE, Tests[i].Flags, NULL, NULL, NULL);
        ok(Child.Console == (HANDLE)Tests[i].Console, "flags %lx: console %p\n", Tests[i].Flags, Child.Console);
    }
}

static void
TestParameters(void)
{
    static WCHAR Long[0x8100];
    static CHAR Block[70002];
    STARTUPINFOEXW Startup = { { sizeof(STARTUPINFOW) } };
    PROCESS_INFORMATION Process;
    HANDLE Null;
    CHILD Child;
    ULONG i;

    /* Flags that exclude each other are found before the information is cleared, and the size of the startup data after it */
    ok_long(StartFlags(CREATE_NEW_CONSOLE | DETACHED_PROCESS, &Process, NULL), ERROR_INVALID_PARAMETER);
    ok(!memcmp(&Process, &Untouched, sizeof(Process)), "the information was changed\n");
    ok_long(StartFlags(CREATE_SEPARATE_WOW_VDM | CREATE_SHARED_WOW_VDM, &Process, NULL), ERROR_INVALID_PARAMETER);
    ok(!memcmp(&Process, &Untouched, sizeof(Process)), "the information was changed\n");
    ok_long(StartFlags(EXTENDED_STARTUPINFO_PRESENT, &Process, &Startup.StartupInfo), ERROR_INVALID_PARAMETER);
    ok(!Process.hProcess && !Process.hThread, "the information was kept\n");
    Startup.StartupInfo.cb = sizeof(Startup);
    ok_long(StartFlags(EXTENDED_STARTUPINFO_PRESENT, &Process, &Startup.StartupInfo), ERROR_SUCCESS);
    Startup.StartupInfo.cb = 0;
    ok_long(StartFlags(0, &Process, &Startup.StartupInfo), ERROR_SUCCESS);
    Startup.StartupInfo.cb = sizeof(STARTUPINFOW);

    /* The directory is looked at after a program was searched for, and before it is opened */
    Start(&Child, NULL, L"zz y", FALSE, 0, NULL, L"zz", NULL);
    ok_long(Child.Error, ERROR_FILE_NOT_FOUND);
    Start(&Child, L"zz", NULL, FALSE, 0, NULL, L"zz", NULL);
    ok_long(Child.Error, ERROR_DIRECTORY);
    Start(&Child, NULL, L"me y", FALSE, 0, NULL, L"me.exe", NULL);
    ok_long(Child.Error, ERROR_DIRECTORY);
    Start(&Child, NULL, L"me y", FALSE, 0, NULL, L"a|b", NULL);
    ok_long(Child.Error, ERROR_DIRECTORY);
    Start(&Child, NULL, L"me y", FALSE, 0, NULL, L"", NULL);
    ok_long(Child.Error, ERROR_INVALID_NAME);
    Start(&Child, NULL, L"me y", FALSE, 0, NULL, L"sub", NULL);
    ok_long(Child.Error, ERROR_SUCCESS);

    FillText(Long, L'a', RTL_NUMBER_OF(Long) - 1);
    memcpy(Long, L"me ", 3 * sizeof(WCHAR));
    Long[32767] = UNICODE_NULL;
    Start(&Child, NULL, Long, FALSE, 0, NULL, NULL, NULL);
    ok_long(Child.Error, ERROR_FILENAME_EXCED_RANGE);
    Startup.StartupInfo.lpTitle = Long;
    Start(&Child, NULL, L"me y", FALSE, 0, NULL, NULL, &Startup.StartupInfo);
    ok_long(Child.Error, ERROR_FILENAME_EXCED_RANGE);
    Startup.StartupInfo.lpTitle = L"";
    Long[32766] = UNICODE_NULL;
    Start(&Child, NULL, Long, FALSE, 0, NULL, NULL, &Startup.StartupInfo);
    ok_long(Child.Error, ERROR_SUCCESS);
    ok(!*Child.Title, "title [%S]\n", Child.Title);
    Startup.StartupInfo.lpTitle = NULL;

    /* An environment has no limit in either form */
    memset(Block, 'v', sizeof(Block));
    Block[1] = '=';
    Block[sizeof(Block) - 2] = Block[sizeof(Block) - 1] = 0;
    Start(&Child, NULL, L"me y", FALSE, 0, Block, NULL, NULL);
    ok_long(Child.Error, ERROR_SUCCESS);

    /* A size without data */
    Startup.StartupInfo.cbReserved2 = 5;
    StartSeh()
        Start(&Child, NULL, L"me y", FALSE, 0, NULL, NULL, &Startup.StartupInfo);
    EndSeh(STATUS_SUCCESS);
    ok_long(Child.Error, ERROR_SUCCESS);
    ok(!Child.Runtime && !Child.RuntimeLength, "runtime data %p, %lu\n", Child.Runtime, Child.RuntimeLength);
    Startup.StartupInfo.cbReserved2 = 0;

    Start(&Child, NULL, L"me y", FALSE, PROFILE_USER | PROFILE_KERNEL | PROFILE_SERVER, NULL, NULL, NULL);
    ok_long(Child.Flags, KEY_MISSING | 1);

    /* The standard handles that are given count only when handles are inherited */
    Null = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    Startup.StartupInfo.hStdInput = Null;
    Startup.StartupInfo.hStdOutput = INVALID_HANDLE_VALUE;
    for (i = 0; i < 2; i++)
    {
        Start(&Child, NULL, L"me y", i, 0, NULL, NULL, &Startup.StartupInfo);
        ok(Child.Input == (i ? Null : NULL), "inherit %lu: input %p\n", i, Child.Input);
        ok(Child.Output == (i ? INVALID_HANDLE_VALUE : NULL), "inherit %lu: output %p\n", i, Child.Output);
        ok(!Child.Failure, "inherit %lu: error %p\n", i, Child.Failure);
        Start(&Child, NULL, L"me y", i, DETACHED_PROCESS, NULL, NULL, NULL);
        ok(!Child.Input && !Child.Output && !Child.Failure, "inherit %lu: handles %p %p %p\n", i, Child.Input, Child.Output, Child.Failure);
        Start(&Child, NULL, L"me y", i, CREATE_NO_WINDOW, NULL, NULL, NULL);
        ok(!Child.Input && !Child.Output && !Child.Failure, "inherit %lu: handles %p %p %p\n", i, Child.Input, Child.Output, Child.Failure);
    }
    CloseHandle(Null);
}

/* The parameters tell of a manifest, and of nothing for a .local file */
static void
TestManifests(void)
{
    static const CHAR Text[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity type=\"win32\" name=\"k32prog\" version=\"1.0.0.0\"/></assembly>";
    static const struct
    {
        ULONG Resource;
        PCWSTR File;
        ULONG Flags;
    } Tests[] =
    {
        { 0, NULL, 0 }, { 0, L"@m.exe.local", 0 }, { 0, L"@m.exe.manifest", HAVE_MANIFEST }, { 0, L"@m.manifest", 0 },
        { 1, NULL, HAVE_MANIFEST }, { 1, L"@m.exe.local", HAVE_MANIFEST }, { 2, NULL, 0 }, { 3, NULL, 0 },
        { 2, L"@m.exe.manifest", HAVE_MANIFEST }
    };
    WCHAR Self[MAX_PATH], Path[MAX_PATH], File[MAX_PATH];
    CHILD Child;
    HANDLE Update;
    ULONG i;

    GetModuleFileNameW(NULL, Self, MAX_PATH);
    Expand(Path, MAX_PATH, L"@m.exe");
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        winetest_push_context("%lu", i);
        ok(CopyFileW(Self, Path, FALSE), "error %lu\n", GetLastError());
        if (Tests[i].Resource)
        {
            Update = BeginUpdateResourceW(Path, FALSE);
            ok(UpdateResourceW(Update, (PCWSTR)24, (PCWSTR)(ULONG_PTR)Tests[i].Resource, 0x409, (PVOID)Text, sizeof(Text) - 1),
               "error %lu\n", GetLastError());
            ok(EndUpdateResourceW(Update, FALSE), "error %lu\n", GetLastError());
        }
        if (Tests[i].File)
            WriteTestFile(Tests[i].File, Text, sizeof(Text) - 1);
        Start(&Child, NULL, L"m.exe y", FALSE, 0, NULL, NULL, NULL);
        ok_long(Child.Error, ERROR_SUCCESS);
        ok((Child.Flags & (0x1000 | HAVE_MANIFEST)) == Tests[i].Flags, "flags %lx\n", Child.Flags);
        if (Tests[i].File)
            DeleteFileW(Expand(File, MAX_PATH, Tests[i].File));
        winetest_pop_context();
    }
    DeleteFileW(Path);
}

/* There is no virtual DOS machine to talk to */
static void
TestVirtualDosMachine(void)
{
    static const struct
    {
        PCSTR Name;
        ULONG_PTR First, Second;
        DWORD Result, Error;
    } Calls[] =
    {
        { "CmdBatNotification", 0, 0, 0, KEPT },
        { "CmdBatNotification", 1, 0, 0, KEPT },
        { "GetNextVDMCommand", 0, 0, 0, ERROR_ACCESS_DENIED },
        { "GetVDMCurrentDirectories", 0, 0, 0, ERROR_INVALID_PARAMETER },
        { "SetVDMCurrentDirectories", 0, 0, 1, KEPT },
        { "SetVDMCurrentDirectories", 8, (ULONG_PTR)Folder, 0, ERROR_INVALID_PARAMETER },
        { "RegisterWowBaseHandlers", 0, 0, 0, KEPT },
        { "RegisterWowExec", 0, 0, STATUS_NOT_FOUND, KEPT },
        { "VDMConsoleOperation", 1, 0, 0, 16385 },
        { "VDMOperationStarted", 0, 0, 0, ERROR_INVALID_PARAMETER },
    };
    HMODULE Module = GetModuleHandleW(L"kernel32.dll");
    DWORD (WINAPI *Function)(ULONG_PTR, ULONG_PTR);
    BOOL (WINAPI *Register)(DWORD, HANDLE, HANDLE, HANDLE, DWORD, LPDWORD, PVOID *, PVOID, DWORD, COORD, PVOID *);
    COORD Size = { 0 };
    DWORD Result;
    ULONG i;

    if (sizeof(PVOID) == 4)
        return;
    for (i = 0; i < RTL_NUMBER_OF(Calls); i++)
    {
        Function = (PVOID)GetProcAddress(Module, Calls[i].Name);
        ok(Function != NULL, "no %s\n", Calls[i].Name);
        if (!Function)
            continue;
        SetLastError(KEPT);
        Result = Function(Calls[i].First, Calls[i].Second);
        ok(Result == Calls[i].Result && GetLastError() == Calls[i].Error, "%s(%Ix): %lx, error %lu\n", Calls[i].Name,
           (size_t)Calls[i].First, Result, GetLastError());
    }
    Register = (PVOID)GetProcAddress(Module, "RegisterConsoleVDM");
    SetLastError(KEPT);
    ok(Register && !Register(0, NULL, NULL, NULL, 0, NULL, NULL, NULL, 0, Size, NULL) && GetLastError() == 16385,
       "RegisterConsoleVDM: error %lu\n", GetLastError());
}

START_TEST(ProcessPrograms)
{
    static const PCWSTR Programs[] = { L"@me.exe", L"@a b.exe", L"@noext", L"@only.com", L"@dir two.exe", L"@k32opt.exe" };
    static const PCWSTR Batches[] = { L"@b.bat", L"@b c.bat", L"@c.cmd" };
    static const PCWSTR Others[] = { L"@i.exe", L"@f.exe", L"@f.com", L"@f.pif", L"@f.txt", L"@f.bat" };
    WCHAR Old[MAX_PATH], Path[MAX_PATH];
    FAKE_IMAGE Image;
    ULONG i;

    Untouched.hProcess = Untouched.hThread = (HANDLE)(ULONG_PTR)KEPT;
    Untouched.dwProcessId = Untouched.dwThreadId = KEPT;
    GetTempPathW(MAX_PATH, Path);
    GetLongPathNameW(Path, Folder, MAX_PATH);
    StringCchCatW(Folder, MAX_PATH, L"k32prog\\");
    GetSystemDirectoryW(System, MAX_PATH);
    StringCchCatW(System, MAX_PATH, L"\\");
    CreateDirectoryW(Folder, NULL);
    CreateDirectoryW(Expand(Path, MAX_PATH, L"@sub"), NULL);
    CreateDirectoryW(Expand(Path, MAX_PATH, L"@dir.exe"), NULL);
    GetCurrentDirectoryW(MAX_PATH, Old);
    ok(SetCurrentDirectoryW(Folder), "error %lu\n", GetLastError());
    FillImage(&Image);
    for (i = 0; i < RTL_NUMBER_OF(Programs); i++)
        WriteImage(Programs[i], &Image);
    for (i = 0; i < RTL_NUMBER_OF(Batches); i++)
        WriteTestFile(Batches[i], "@exit 3\r\n", 9);

    TestImages();
    TestNames();
    TestBatchFiles();
    TestDebuggers();
    TestImageNames();
    TestConsoles();
    TestParameters();
    TestManifests();
    TestVirtualDosMachine();

    SetCurrentDirectoryW(Old);
    for (i = 0; i < RTL_NUMBER_OF(Programs); i++)
        DeleteFileW(Expand(Path, MAX_PATH, Programs[i]));
    for (i = 0; i < RTL_NUMBER_OF(Batches); i++)
        DeleteFileW(Expand(Path, MAX_PATH, Batches[i]));
    for (i = 0; i < RTL_NUMBER_OF(Others); i++)
        DeleteFileW(Expand(Path, MAX_PATH, Others[i]));
    RemoveDirectoryW(Expand(Path, MAX_PATH, L"@sub"));
    RemoveDirectoryW(Expand(Path, MAX_PATH, L"@dir.exe"));
    RemoveDirectoryW(Folder);
}
