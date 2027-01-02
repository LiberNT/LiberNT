/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starting a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

#define BASEP_MAXIMUM_COMMAND_LINE 32766
#define BASEP_MAXIMUM_DEBUGGER 259

/* The bits the base server reads in the process handle of a message */
#define BASEP_FEEDBACK_ON 1
#define BASEP_WINDOWS_PROGRAM 2

/* The program has a manifest, inside or next to it. The NDK calls the bit RTL_USER_PROCESS_PARAMETERS_LOCAL_DLL_PATH */
#define PARAMETERS_HAVE_MANIFEST 0x2000

/* The program a process is made of, found from what the caller gave */
typedef struct _BASEP_PROGRAM
{
    PCWSTR Application;
    PWSTR Path;
    PWSTR CommandLine;
    UNICODE_STRING NtName;
    HANDLE File;
    SECTION_IMAGE_INFORMATION Image;
    HANDLE Token;
    HANDLE Job;
    BOOLEAN CodeChecked;
    BOOLEAN Shell;
    BOOLEAN ImageKeyMissing;
    BOOLEAN LargePages;
    BOOLEAN ManifestInside;
} BASEP_PROGRAM, *PBASEP_PROGRAM;

static
PWSTR
BasepJoinStrings(
    _In_ ULONG Count,
    _In_reads_(Count) const PCWSTR *Strings)
{
    SIZE_T Length = 1, Part;
    PWSTR Result;
    ULONG i;

    for (i = 0; i < Count; i++)
        Length += wcslen(Strings[i]);
    Result = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!Result)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    for (i = 0, Length = 0; i < Count; i++)
    {
        Part = wcslen(Strings[i]);
        RtlCopyMemory(Result + Length, Strings[i], Part * sizeof(WCHAR));
        Length += Part;
    }
    Result[Length] = UNICODE_NULL;
    return Result;
}

static
VOID
BasepReplaceCommandLine(
    _Inout_ PBASEP_PROGRAM Program,
    _In_ PWSTR CommandLine)
{
    RtlFreeHeap(RtlGetProcessHeap(), 0, Program->CommandLine);
    Program->CommandLine = CommandLine;
}

static
BOOLEAN
BasepIsBlank(
    _In_ WCHAR Character)
{
    return Character == L' ' || Character == L'\t';
}

/* Looks one name up. Directory tells that there is something of this name that cannot be run */
static
PWSTR
BasepSearchProgram(
    _In_ PCWSTR Name,
    _Out_ PBOOLEAN Directory)
{
    PWSTR SearchPath, Path = NULL;
    DWORD Length, Size, Attributes;

    *Directory = FALSE;
    SearchPath = BaseComputeProcessExePath((PWSTR)Name);
    if (!SearchPath)
        return NULL;
    Size = SearchPathW(SearchPath, Name, L".exe", 0, NULL, NULL);
    if (Size)
        Path = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size * sizeof(WCHAR));
    if (Path)
    {
        Length = SearchPathW(SearchPath, Name, L".exe", Size, Path, NULL);
        Attributes = Length && Length < Size ? GetFileAttributesW(Path) : INVALID_FILE_ATTRIBUTES;
        *Directory = Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY);
        if (!Length || Length >= Size || *Directory)
        {
            RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
            Path = NULL;
        }
    }
    RtlReleasePath(SearchPath);
    return Path;
}

/* Finds the program a command line starts with. A name with blanks in it that has no quotes gets them */
static
BOOL
BasepFindProgram(
    _Inout_ PBASEP_PROGRAM Program)
{
    PWSTR Name, End, Quoted;
    BOOLEAN Directory, Blanks = FALSE;
    DWORD Error = ERROR_FILE_NOT_FOUND;
    WCHAR Saved;

    ASSERT(!Program->Application);
    ASSERT(!Program->Path);
    Name = BasepJoinStrings(1, (const PCWSTR *)&Program->CommandLine);
    if (!Name)
        return FALSE;

    if (*Name == L'"')
    {
        End = wcschr(Name + 1, L'"');
        if (!End)
            End = Name + wcslen(Name);
        if (End == Name + 1)
        {
            Error = ERROR_INVALID_PARAMETER;
        }
        else
        {
            while (End > Name + 1 && BasepIsBlank(End[-1]))
                End--;
            *End = UNICODE_NULL;
            Program->Path = BasepSearchProgram(Name + 1, &Directory);
            if (Directory)
                Error = ERROR_ACCESS_DENIED;
        }
    }
    else if (!*Name || BasepIsBlank(*Name))
    {
        Error = ERROR_INVALID_PARAMETER;
    }
    else
    {
        for (End = Name;; Blanks = TRUE)
        {
            while (BasepIsBlank(*End))
                End++;
            if (!*End)
                break;
            while (*End && !BasepIsBlank(*End))
                End++;
            Saved = *End;
            *End = UNICODE_NULL;
            Program->Path = BasepSearchProgram(Name, &Directory);
            if (Program->Path)
                break;
            if (Directory)
                Error = ERROR_ACCESS_DENIED;
            *End = Saved;
        }
        if (Program->Path && Blanks)
        {
            const PCWSTR Parts[] = { L"\"", Name, L"\"", Program->CommandLine + (End - Name) };

            Quoted = BasepJoinStrings(RTL_NUMBER_OF(Parts), Parts);
            RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
            if (!Quoted)
                return FALSE;
            BasepReplaceCommandLine(Program, Quoted);
            return TRUE;
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    if (Program->Path)
        return TRUE;
    SetLastError(Error);
    return FALSE;
}

static
VOID
BasepForgetProgram(
    _Inout_ PBASEP_PROGRAM Program)
{
    if (Program->File)
        NtClose(Program->File);
    Program->File = NULL;
    RtlFreeUnicodeString(&Program->NtName);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Program->Path);
    Program->Path = NULL;
    Program->Application = NULL;
}

/* A batch file is run by the command processor, found like any other program */
static
BOOL
BasepRunBatchFile(
    _Inout_ PBASEP_PROGRAM Program)
{
    BOOLEAN Wrap = !Program->Application && *Program->CommandLine == L'"';
    WCHAR System[MAX_PATH];
    PWSTR Shell = NULL, CommandLine;
    DWORD Size, Length;

    Size = GetEnvironmentVariableW(L"COMSPEC", NULL, 0);
    if (Size > 1)
    {
        Shell = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size * sizeof(WCHAR));
        if (!Shell)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        Length = GetEnvironmentVariableW(L"COMSPEC", Shell, Size);
        if (!Length || Length >= Size)
        {
            RtlFreeHeap(RtlGetProcessHeap(), 0, Shell);
            Shell = NULL;
        }
    }
    if (!Shell)
    {
        Length = GetSystemDirectoryW(System, RTL_NUMBER_OF(System));
        if (!Length || Length >= RTL_NUMBER_OF(System))
        {
            SetLastError(ERROR_FILE_NOT_FOUND);
            return FALSE;
        }
    }
    {
        const PCWSTR Parts[] =
        {
            Shell ? Shell : System, Shell ? L"" : L"\\cmd.exe", L" /c ", Wrap ? L"\"" : L"", Program->CommandLine,
            Wrap ? L"\"" : L""
        };

        CommandLine = BasepJoinStrings(RTL_NUMBER_OF(Parts), Parts);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Shell);
    if (!CommandLine)
        return FALSE;
    if (wcslen(CommandLine) > BASEP_MAXIMUM_COMMAND_LINE)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, CommandLine);
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    BasepReplaceCommandLine(Program, CommandLine);
    BasepForgetProgram(Program);
    Program->Shell = TRUE;
    return TRUE;
}

#ifdef _WIN64
static
BOOL
BasepTryRunNtvdm64(
    _Inout_ PBASEP_PROGRAM Program)
{
    WCHAR System[MAX_PATH], VdmExe[MAX_PATH + 16];
    PCWSTR AppPath, ExtraArgs = NULL;
    PWSTR CommandLine;
    UINT Length;

    Length = GetSystemDirectoryW(System, RTL_NUMBER_OF(System));
    if (!Length || Length >= MAX_PATH - 16)
        return FALSE;

    wcscpy(VdmExe, System);
    if (VdmExe[Length - 1] != L'\\')
        wcscat(VdmExe, L"\\");
    wcscat(VdmExe, L"ntvdm64.exe");

    if (GetFileAttributesW(VdmExe) == INVALID_FILE_ATTRIBUTES)
        return FALSE;

    AppPath = Program->Application ? Program->Application : Program->Path;
    if (!AppPath)
        return FALSE;

    if (Program->CommandLine && *Program->CommandLine)
    {
        PCWSTR p = Program->CommandLine;
        while (*p == L' ' || *p == L'\t') p++;
        if (*p == L'"')
        {
            p++;
            while (*p && *p != L'"') p++;
            if (*p == L'"') p++;
        }
        else
        {
            while (*p && *p != L' ' && *p != L'\t') p++;
        }
        while (*p == L' ' || *p == L'\t') p++;
        if (*p)
            ExtraArgs = p;
    }

    {
        const PCWSTR Parts[] =
        {
            L"\"", VdmExe, L"\" --app \"", AppPath, L"\"",
            ExtraArgs ? L" --cmd \"" : L"",
            ExtraArgs ? ExtraArgs : L"",
            ExtraArgs ? L"\"" : L""
        };

        CommandLine = BasepJoinStrings(RTL_NUMBER_OF(Parts), Parts);
    }
    if (!CommandLine)
        return FALSE;
    if (wcslen(CommandLine) > BASEP_MAXIMUM_COMMAND_LINE)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, CommandLine);
        return FALSE;
    }

    BasepReplaceCommandLine(Program, CommandLine);
    BasepForgetProgram(Program);
    Program->Shell = TRUE;
    return TRUE;
}
#endif

/* Reads the image options of the program. Replaced tells that its debugger is to be run instead of it */
static
BOOL
BasepReadImageOptions(
    _Inout_ PBASEP_PROGRAM Program,
    _In_ BOOLEAN IgnoreDebugger,
    _Out_ PBOOLEAN Replaced)
{
    struct
    {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        WCHAR Space[BASEP_MAXIMUM_DEBUGGER + 1];
    } Buffer;
    WCHAR Debugger[BASEP_MAXIMUM_DEBUGGER + 1];
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Debugger");
    ULONG Length, LargePages = 0;
    PWSTR CommandLine;
    NTSTATUS Status;
    HANDLE Key;

    *Replaced = FALSE;
    Status = LdrOpenImageFileOptionsKey(&Program->NtName, FALSE, &Key);
    Program->ImageKeyMissing = !NT_SUCCESS(Status);
    Program->LargePages = FALSE;
    if (!NT_SUCCESS(Status))
        return TRUE;

    if (NT_SUCCESS(LdrQueryImageFileKeyOption(Key, L"UseLargePages", REG_DWORD, &LargePages, sizeof(LargePages), NULL)))
        Program->LargePages = LargePages != 0;
    *Debugger = UNICODE_NULL;
    if (!IgnoreDebugger &&
        NT_SUCCESS(NtQueryValueKey(Key, &Name, KeyValuePartialInformation, &Buffer, sizeof(Buffer), &Length)) &&
        Buffer.Value.Type == REG_SZ && Buffer.Value.DataLength <= sizeof(Debugger))
    {
        RtlZeroMemory(Debugger, sizeof(Debugger));
        RtlCopyMemory(Debugger, Buffer.Value.Data, Buffer.Value.DataLength);
        if (Debugger[RTL_NUMBER_OF(Debugger) - 1])
            *Debugger = UNICODE_NULL;
    }
    NtClose(Key);
    if (!*Debugger)
        return TRUE;

    {
        const PCWSTR Parts[] = { Debugger, L" ", Program->CommandLine };

        CommandLine = BasepJoinStrings(RTL_NUMBER_OF(Parts), Parts);
    }
    if (!CommandLine)
        return FALSE;
    if (wcslen(CommandLine) > BASEP_MAXIMUM_COMMAND_LINE)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, CommandLine);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    BasepReplaceCommandLine(Program, CommandLine);
    BasepForgetProgram(Program);
    *Replaced = TRUE;
    return TRUE;
}

/* The policy looks at the file the caller named. The command processor of a batch file runs with the answer for that */
static
BOOL
BasepCheckCode(
    _Inout_ PBASEP_PROGRAM Program,
    _In_opt_ HANDLE UserToken)
{
    BOOLEAN InJob;
    NTSTATUS Status;

    if (Program->CodeChecked)
        return TRUE;
    Status = BasepCheckWinSaferRestrictions(UserToken, Program->Path ? Program->Path : (PWSTR)Program->Application,
                                            Program->File, &InJob, &Program->Token, &Program->Job);
    if (Status == (NTSTATUS)0xFFFFFFFF)
        Status = STATUS_ACCESS_DISABLED_BY_POLICY_DEFAULT;
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    Program->CodeChecked = TRUE;
    return TRUE;
}

static
BOOLEAN
BasepIsEmptyHeader(
    _In_ HANDLE File)
{
    LARGE_INTEGER Offset = { { 0 } };
    IO_STATUS_BLOCK IoStatus;
    ULONG Header = 0;

    return NT_SUCCESS(NtReadFile(File, NULL, NULL, NULL, &IoStatus, &Header, sizeof(Header), &Offset, NULL)) &&
           (Header == 0 || Header == MAXULONG);
}

/* The error for a file that no image section can be made of */
static
DWORD
BasepImageError(
    _In_ const BASEP_PROGRAM *Program,
    _In_ NTSTATUS Status)
{
    /* A file without any header is a DOS program when its name says so */
    if (Status == STATUS_INVALID_IMAGE_NOT_MZ)
        Status = BasepIsDosProgramName(&Program->NtName) ? STATUS_INVALID_IMAGE_PROTECT : STATUS_INVALID_IMAGE_FORMAT;

    switch (Status)
    {
        case STATUS_INVALID_IMAGE_PROTECT:
        case STATUS_INVALID_IMAGE_NE_FORMAT:
        case STATUS_INVALID_IMAGE_LE_FORMAT:
        case STATUS_INVALID_IMAGE_WIN_16:
            return BasepIsEmptyHeader(Program->File) ? ERROR_FILE_CORRUPT : ERROR_EXE_MACHINE_TYPE_MISMATCH;

        case STATUS_MAPPED_FILE_SIZE_ZERO:
        case STATUS_INVALID_FILE_FOR_SECTION:
        case STATUS_INVALID_IMAGE_FORMAT:
            return ERROR_BAD_EXE_FORMAT;
    }
    return RtlNtStatusToDosError(Status);
}

static
BOOLEAN
BasepIsBatchFile(
    _In_ PCUNICODE_STRING Name)
{
    static const UNICODE_STRING Bat = RTL_CONSTANT_STRING(L".bat"), Cmd = RTL_CONSTANT_STRING(L".cmd");

    return BasepHasExtension(Name, &Bat) || BasepHasExtension(Name, &Cmd);
}

static
BOOL
BasepCheckImage(
    _In_ const SECTION_IMAGE_INFORMATION *Image)
{
    ULONG Version = (Image->SubSystemMajorVersion << 16) | Image->SubSystemMinorVersion;

    if (!BasepIsProgramImage(Image))
    {
        SetLastError(ERROR_BAD_EXE_FORMAT);
        return FALSE;
    }
    if (Image->SubSystemType != IMAGE_SUBSYSTEM_WINDOWS_GUI && Image->SubSystemType != IMAGE_SUBSYSTEM_WINDOWS_CUI)
    {
        SetLastError(ERROR_CHILD_NOT_COMPLETE);
        return FALSE;
    }
    if (Version < ((3 << 16) | 10) ||
        Version > ((SharedUserData->NtMajorVersion << 16) | SharedUserData->NtMinorVersion))
    {
        SetLastError(ERROR_BAD_EXE_FORMAT);
        return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
BasepHasManifestResource(
    _In_ HANDLE Section)
{
    LDR_RESOURCE_INFO Info = { (ULONG_PTR)RT_MANIFEST, (ULONG_PTR)CREATEPROCESS_MANIFEST_RESOURCE_ID, 0 };
    PIMAGE_RESOURCE_DATA_ENTRY Entry;
    PVOID Base = NULL;
    SIZE_T Size = 0;
    BOOLEAN Found = FALSE;

    if (!NT_SUCCESS(NtMapViewOfSection(Section, NtCurrentProcess(), &Base, 0, 0, NULL, &Size, ViewUnmap, 0, PAGE_READONLY)))
        return FALSE;
    /* The pages of the file may not be there to read */
    _SEH2_TRY
    {
        Found = NT_SUCCESS(LdrFindResource_U(Base, &Info, RESOURCE_DATA_LEVEL, &Entry));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Found = FALSE;
    }
    _SEH2_END;
    NtUnmapViewOfSection(NtCurrentProcess(), Base);
    return Found;
}

/* Finds and opens the program, going on to the command processor or the debugger where one has to run instead */
static
BOOL
BasepOpenProcessProgram(
    _Inout_ PBASEP_PROGRAM Program,
    _In_opt_ HANDLE UserToken,
    _In_ DWORD Flags)
{
    BOOLEAN Debugged = (Flags & (DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS)) != 0, Replaced;
    HANDLE Section;
    NTSTATUS Status;

    Program->CodeChecked = (Flags & CREATE_PRESERVE_CODE_AUTHZ_LEVEL) != 0;
    do
    {
        Replaced = FALSE;
        if (!Program->Application && !Program->Path && !BasepFindProgram(Program))
            return FALSE;
        ASSERT((Program->Application == NULL) != (Program->Path == NULL));

        if (!RtlDosPathNameToNtPathName_U(Program->Application ? Program->Application : Program->Path, &Program->NtName, NULL,
                                          NULL))
        {
            RtlInitEmptyUnicodeString(&Program->NtName, NULL, 0);
            SetLastError(ERROR_PATH_NOT_FOUND);
            return FALSE;
        }
        Status = BasepOpenProgram(&Program->NtName, &Program->File, &Section);
        if (!Program->File)
        {
            BaseSetLastNTError(Status);
            return FALSE;
        }
        if (Status == STATUS_INVALID_IMAGE_NOT_MZ && !Program->Shell && BasepIsBatchFile(&Program->NtName))
        {
            if (!BasepCheckCode(Program, UserToken) || !BasepRunBatchFile(Program))
                return FALSE;
            Replaced = TRUE;
            continue;
        }
#ifdef _WIN64
        if (!Program->Shell &&
            ((Status == STATUS_INVALID_IMAGE_PROTECT) ||
             (Status == STATUS_INVALID_IMAGE_NE_FORMAT) ||
             (Status == STATUS_INVALID_IMAGE_WIN_16) ||
             ((Status == STATUS_INVALID_IMAGE_NOT_MZ) && BasepIsDosProgramName(&Program->NtName))) &&
            !BasepIsEmptyHeader(Program->File))
        {
            if (BasepTryRunNtvdm64(Program))
            {
                Replaced = TRUE;
                continue;
            }
        }
#endif
        if (!NT_SUCCESS(Status))
        {
            SetLastError(BasepImageError(Program, Status));
            return FALSE;
        }
        Status = NtQuerySection(Section, SectionImageInformation, &Program->Image, sizeof(Program->Image), NULL);
        Program->ManifestInside = NT_SUCCESS(Status) && BasepHasManifestResource(Section);
        NtClose(Section);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            return FALSE;
        }
        if (!BasepCheckImage(&Program->Image) || !BasepReadImageOptions(Program, Debugged, &Replaced))
            return FALSE;
    } while (Replaced);

    return BasepCheckCode(Program, UserToken);
}

/* The path of the program for its parameters. A plain path on a drive only loses the blanks at its end */
static
PWSTR
BasepProgramPath(
    _In_ PCWSTR Name)
{
    DWORD Size, Length;
    PWSTR Path;

    if (RtlDetermineDosPathNameType_U(Name) == RtlPathTypeDriveAbsolute && !wcschr(Name, L'/') && !wcsstr(Name, L"\\\\"))
    {
        Path = BasepJoinStrings(1, &Name);
        for (Length = Path ? (DWORD)wcslen(Path) : 0; Length && Path[Length - 1] == L' '; Length--)
            Path[Length - 1] = UNICODE_NULL;
        return Path;
    }
    Size = GetFullPathNameW(Name, 0, NULL, NULL);
    if (!Size)
        return NULL;
    Path = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size * sizeof(WCHAR));
    if (!Path)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Length = GetFullPathNameW(Name, Size, Path, NULL);
    if (Length && Length < Size)
        return Path;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
    return NULL;
}

static
BOOLEAN
BasepHasManifestFile(
    _In_ PCWSTR Path)
{
    const PCWSTR Parts[] = { Path, L".manifest" };
    PWSTR Name = BasepJoinStrings(RTL_NUMBER_OF(Parts), Parts);
    BOOLEAN Found = Name && RtlDoesFileExists_U(Name);

    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Found;
}

static
BOOL
BasepBuildParameters(
    _In_ const BASEP_PROGRAM *Program,
    _In_ const STARTUPINFOW *Startup,
    _In_opt_ PVOID Environment,
    _In_opt_ PCWSTR CurrentDirectory,
    _Out_ PRTL_USER_PROCESS_PARAMETERS *Result)
{
    PRTL_USER_PROCESS_PARAMETERS Own = NtCurrentPeb()->ProcessParameters, Parameters;
    UNICODE_STRING Image, DllPath, Directory, CommandLine, Title, Desktop = Own->DesktopInfo, Shell, Runtime;
    PCWSTR Name = Program->Application ? Program->Application : Program->Path;
    PWSTR Path, DllPathBuffer;
    NTSTATUS Status;

    *Result = NULL;
    Path = BasepProgramPath(Name);
    if (!Path)
        return FALSE;
    DllPathBuffer = BaseComputeProcessDllPath(Path, Environment);
    if (!DllPathBuffer)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    RtlInitEmptyUnicodeString(&Runtime, NULL, 0);
    if (Startup->cbReserved2 && Startup->lpReserved2)
    {
        Runtime.Buffer = (PWSTR)Startup->lpReserved2;
        Runtime.Length = Runtime.MaximumLength = Startup->cbReserved2;
    }
    Status = RtlInitUnicodeStringEx(&Image, Path);
    if (NT_SUCCESS(Status))
        Status = RtlInitUnicodeStringEx(&DllPath, DllPathBuffer);
    if (NT_SUCCESS(Status))
        Status = RtlInitUnicodeStringEx(&Directory, CurrentDirectory);
    if (NT_SUCCESS(Status))
        Status = RtlInitUnicodeStringEx(&CommandLine, Program->CommandLine);
    if (NT_SUCCESS(Status))
        Status = RtlInitUnicodeStringEx(&Title, Startup->lpTitle ? Startup->lpTitle : Name);
    if (NT_SUCCESS(Status) && Startup->lpDesktop)
        Status = RtlInitUnicodeStringEx(&Desktop, Startup->lpDesktop);
    if (NT_SUCCESS(Status))
        Status = RtlInitUnicodeStringEx(&Shell, Startup->lpReserved ? Startup->lpReserved : L"");
    if (NT_SUCCESS(Status))
    {
        Status = RtlCreateProcessParametersEx(&Parameters, &Image, &DllPath, CurrentDirectory ? &Directory : NULL, &CommandLine,
                                              Environment, &Title, &Desktop, &Shell, &Runtime,
                                              RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    }
    if (NT_SUCCESS(Status))
    {
        if (Program->ImageKeyMissing)
            Parameters->Flags |= RTL_USER_PROCESS_PARAMETERS_IMAGE_KEY_MISSING;
        if (Program->ManifestInside || BasepHasManifestFile(Path))
            Parameters->Flags |= PARAMETERS_HAVE_MANIFEST;
        Parameters->StartingX = Startup->dwX;
        Parameters->StartingY = Startup->dwY;
        Parameters->CountX = Startup->dwXSize;
        Parameters->CountY = Startup->dwYSize;
        Parameters->CountCharsX = Startup->dwXCountChars;
        Parameters->CountCharsY = Startup->dwYCountChars;
        Parameters->FillAttribute = Startup->dwFillAttribute;
        Parameters->WindowFlags = Startup->dwFlags;
        Parameters->ShowWindowFlags = Startup->wShowWindow;
        Parameters->CurrentDirectory.Handle = NULL;
        *Result = Parameters;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, DllPathBuffer);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* Chooses the console and the standard handles. TRUE when the handles of this process are to be duplicated */
static
BOOLEAN
BasepChooseConsole(
    _Inout_ PRTL_USER_PROCESS_PARAMETERS Parameters,
    _In_ const BASEP_CREATE_ATTRIBUTES *Create,
    _In_ const STARTUPINFOW *Startup,
    _In_ DWORD Flags,
    _In_ BOOL InheritHandles)
{
    PRTL_USER_PROCESS_PARAMETERS Own = NtCurrentPeb()->ProcessParameters;
    BOOLEAN KeepsConsole = !(Flags & (DETACHED_PROCESS | CREATE_NEW_CONSOLE | CREATE_NO_WINDOW));
    BOOLEAN HasShellHandles = (Startup->dwFlags & (STARTF_USEHOTKEY | STARTF_HASSHELLDATA)) != 0;
    BOOLEAN UsesHandles = !HasShellHandles && (Startup->dwFlags & STARTF_USESTDHANDLES);

    if (Create->PseudoConsole)
        Parameters->ConsoleHandle = Create->PseudoConsole;
    else if (Create->ConsoleReference)
        Parameters->ConsoleHandle = Create->ConsoleReference;
    else if (Flags & CREATE_NEW_CONSOLE)
        Parameters->ConsoleHandle = CONSOLE_HANDLE_ALLOC;
    else if (Flags & DETACHED_PROCESS)
        Parameters->ConsoleHandle = CONSOLE_HANDLE_DETACHED;
    else if (Flags & CREATE_NO_WINDOW)
        Parameters->ConsoleHandle = CONSOLE_HANDLE_ALLOC_NO_WINDOW;
    else
        Parameters->ConsoleHandle = Own->ConsoleHandle ? Own->ConsoleHandle : CONSOLE_HANDLE_ALLOC;

    if ((Flags & CREATE_NEW_PROCESS_GROUP) && !(Flags & CREATE_NEW_CONSOLE))
        Parameters->ConsoleFlags = 1;
    else
        Parameters->ConsoleFlags = Own->ConsoleFlags;
    if (Create->PseudoConsole && !(Flags & DETACHED_PROCESS))
        Parameters->ConsoleFlags |= 2;
    Parameters->ProcessGroupId = (Flags & CREATE_NEW_PROCESS_GROUP) ? 0 : Own->ProcessGroupId;

    /* A hot key or a monitor in these members is no handle to inherit, and leaves no room for standard handles */
    if (HasShellHandles)
        Parameters->WindowFlags &= ~STARTF_USESTDHANDLES;

    Parameters->StandardInput = Parameters->StandardOutput = Parameters->StandardError = NULL;
    if ((InheritHandles && (HasShellHandles || UsesHandles)) || (HasShellHandles && !KeepsConsole))
    {
        Parameters->StandardInput = Startup->hStdInput;
        Parameters->StandardOutput = Startup->hStdOutput;
        Parameters->StandardError = Startup->hStdError;
        return FALSE;
    }
    if (UsesHandles)
        return FALSE;

    /* TODO: give a pseudo console child the parent's standard handles that are not console handles */
    if (!KeepsConsole || Create->PseudoConsole)
        return FALSE;
    Parameters->StandardInput = Own->StandardInput;
    Parameters->StandardOutput = Own->StandardOutput;
    Parameters->StandardError = Own->StandardError;
    return !InheritHandles;
}

typedef struct _BASEP_ATTRIBUTE_BUILDER
{
    SIZE_T TotalLength;
    PS_ATTRIBUTE Attributes[16];
    ULONG Count;
} BASEP_ATTRIBUTE_BUILDER, *PBASEP_ATTRIBUTE_BUILDER;

C_ASSERT(FIELD_OFFSET(BASEP_ATTRIBUTE_BUILDER, Attributes) == FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes));

static
VOID
BasepAddAttribute(
    _Inout_ PBASEP_ATTRIBUTE_BUILDER List,
    _In_ ULONG_PTR Attribute,
    _In_ SIZE_T Size,
    _In_ ULONG_PTR Value)
{
    PPS_ATTRIBUTE Entry = &List->Attributes[List->Count++];

    ASSERT(List->Count <= RTL_NUMBER_OF(List->Attributes));
    Entry->Attribute = Attribute;
    Entry->Size = Size;
    Entry->Value = Value;
    Entry->ReturnLength = NULL;
    List->TotalLength = FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes) + List->Count * sizeof(PS_ATTRIBUTE);
}

static
NTSTATUS
BasepIsolateNames(
    _Inout_ PBASEP_ATTRIBUTE_BUILDER List,
    _In_ PPROC_THREAD_BNOISOLATION_ATTRIBUTE Isolation,
    _In_opt_ HANDLE Token,
    _Out_ PPS_BNO_ISOLATION_PARAMETERS Parameters,
    _Out_writes_(BASEP_ISOLATION_OBJECTS) PHANDLE Objects)
{
    SIZE_T Length = wcsnlen(Isolation->IsolationPrefix, RTL_NUMBER_OF(Isolation->IsolationPrefix));
    NTSTATUS Status;

    if (!Length || Length == RTL_NUMBER_OF(Isolation->IsolationPrefix))
        return STATUS_INVALID_PARAMETER;
    Status = BasepCreateIsolationObjects(Token, Isolation->IsolationPrefix, Objects);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlZeroMemory(Parameters, sizeof(*Parameters));
    Parameters->IsolationPrefix.Buffer = Isolation->IsolationPrefix;
    Parameters->IsolationPrefix.Length = (USHORT)(Length * sizeof(WCHAR));
    Parameters->IsolationPrefix.MaximumLength = Parameters->IsolationPrefix.Length + sizeof(UNICODE_NULL);
    Parameters->HandleCount = BASEP_ISOLATION_OBJECTS;
    Parameters->Handles = Objects;
    Parameters->IsolationEnabled = TRUE;
    BasepAddAttribute(List, PS_ATTRIBUTE_BNO_ISOLATION, sizeof(*Parameters), (ULONG_PTR)Parameters);
    return STATUS_SUCCESS;
}

/* The base server has to know a process before its first thread runs */
static
NTSTATUS
BasepAnnounceProcess(
    _In_ HANDLE Process,
    _In_ HANDLE Thread,
    _In_ const CLIENT_ID *ClientId,
    _In_ const SECTION_IMAGE_INFORMATION *Image,
    _In_ const PS_CREATE_INFO *CreateInfo,
    _In_ const STARTUPINFOW *Startup,
    _In_ DWORD Flags,
    _In_ BOOLEAN OtherUser)
{
    PROCESS_SESSION_INFORMATION Session;
    PIMAGE_NT_HEADERS Headers;
    BASE_API_MESSAGE Message;
    PBASE_CREATE_PROCESS Request = &Message.Data.CreateProcessRequest;
    BOOLEAN Is32Bit = Image->Machine == IMAGE_FILE_MACHINE_I386 && !Image->ComPlusNativeReady;
    ULONG_PTR Tag = 0;
    NTSTATUS Status;

    /* A process of another session belongs to the server of that session */
    if (OtherUser &&
        NT_SUCCESS(NtQueryInformationProcess(Process, ProcessSessionInformation, &Session, sizeof(Session), NULL)) &&
        Session.SessionId != NtCurrentPeb()->SessionId)
    {
        return STATUS_SUCCESS;
    }

    if (Image->SubSystemType == IMAGE_SUBSYSTEM_WINDOWS_GUI)
    {
        Tag |= BASEP_WINDOWS_PROGRAM;
        Headers = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress);
        if (Headers && Headers->OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI)
            Tag |= BASEP_FEEDBACK_ON;
    }
    if (Startup->dwFlags & STARTF_FORCEONFEEDBACK)
        Tag |= BASEP_FEEDBACK_ON;
    if (Startup->dwFlags & STARTF_FORCEOFFFEEDBACK)
        Tag &= ~BASEP_FEEDBACK_ON;

    RtlZeroMemory(&Message, sizeof(Message));
    Request->ProcessHandle = (HANDLE)((ULONG_PTR)Process | Tag);
    Request->ThreadHandle = Thread;
    Request->ClientId = *ClientId;
    Request->CreationFlags = Flags & ~(CREATE_NO_WINDOW | DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS);
    Request->PebAddressNative = CreateInfo->SuccessState.PebAddressNative;
    Request->PebAddressWow64 = CreateInfo->SuccessState.PebAddressWow64;
    Request->ProcessorArchitecture = Is32Bit ? PROCESSOR_ARCHITECTURE_INTEL : SharedUserData->NativeProcessorArchitecture;
    Status = CsrClientCallServer((PCSR_API_MESSAGE)&Message, NULL,
                                 CSR_CREATE_API_NUMBER(BASESRV_SERVERDLL_INDEX, BasepCreateProcess), sizeof(*Request));
    return NT_SUCCESS(Status) ? Message.Status : Status;
}

static
BOOL
BasepStartProgram(
    _In_ const BASEP_PROGRAM *Program,
    _In_ BASEP_CREATE_ATTRIBUTES *Create,
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters,
    _In_opt_ HANDLE UserToken,
    _In_opt_ LPSECURITY_ATTRIBUTES ProcessSecurity,
    _In_opt_ LPSECURITY_ATTRIBUTES ThreadSecurity,
    _In_ BOOL InheritHandles,
    _In_ DWORD Flags,
    _In_ const STARTUPINFOW *Startup,
    _In_reads_bytes_opt_(ShimDataSize) PVOID ShimData,
    _In_ ULONG ShimDataSize,
    _Out_ LPPROCESS_INFORMATION Information)
{
    BASEP_ATTRIBUTE_BUILDER List = { 0 };
    PS_CREATE_INFO CreateInfo = { 0 };
    SECTION_IMAGE_INFORMATION Image = { 0 };
    OBJECT_ATTRIBUTES ProcessAttributes, ThreadAttributes;
    PS_BNO_ISOLATION_PARAMETERS Isolation;
    HANDLE IsolationObjects[BASEP_ISOLATION_OBJECTS];
    HANDLE Process = NULL, Thread = NULL, Token = Program->Token ? Program->Token : UserToken, LowBox = NULL;
    HANDLE Console;
    PVOID LargePagePrivilege = NULL, PriorityPrivilege = NULL;
    ULONG Privilege = SE_LOCK_MEMORY_PRIVILEGE, ProcessFlags = 0, IsolationCount = 0;
    BOOLEAN DuplicateHandles;
    CLIENT_ID ClientId = { 0 };
    UCHAR Priority;
    NTSTATUS Status;

    DuplicateHandles = BasepChooseConsole(Parameters, Create, Startup, Flags, InheritHandles);
    Console = Parameters->ConsoleHandle;

    if (InheritHandles)
        ProcessFlags |= PROCESS_CREATE_FLAGS_INHERIT_HANDLES;
    if (Flags & CREATE_BREAKAWAY_FROM_JOB)
        ProcessFlags |= PROCESS_CREATE_FLAGS_BREAKAWAY;
    if (Flags & DEBUG_ONLY_THIS_PROCESS)
        ProcessFlags |= PROCESS_CREATE_FLAGS_NO_DEBUG_INHERIT;
    if (Flags & CREATE_PROTECTED_PROCESS)
        ProcessFlags |= PROCESS_CREATE_FLAGS_PROTECTED_PROCESS;
    if (Program->LargePages)
        ProcessFlags |= PROCESS_CREATE_FLAGS_LARGE_PAGES;

    BasepAddAttribute(&List, PS_ATTRIBUTE_IMAGE_NAME, Program->NtName.Length, (ULONG_PTR)Program->NtName.Buffer);
    BasepAddAttribute(&List, PS_ATTRIBUTE_CLIENT_ID, sizeof(ClientId), (ULONG_PTR)&ClientId);
    BasepAddAttribute(&List, PS_ATTRIBUTE_IMAGE_INFO, sizeof(Image), (ULONG_PTR)&Image);
    if (Flags & (DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS))
    {
        Status = DbgUiConnectToDbg();
        if (!NT_SUCCESS(Status))
            goto Failure;
        BasepAddAttribute(&List, PS_ATTRIBUTE_DEBUG_PORT, sizeof(HANDLE), (ULONG_PTR)DbgUiGetThreadDebugObject());
    }
    if (Create->Capabilities)
    {
        if (!CreateAppContainerToken(Token, Create->Capabilities, &LowBox))
        {
            Status = RtlGetLastNtStatus();
            ASSERT(!NT_SUCCESS(Status));
            goto Failure;
        }
        ASSERT(LowBox != NULL);
        Token = LowBox;
    }
    if (Token)
        BasepAddAttribute(&List, PS_ATTRIBUTE_TOKEN, sizeof(Token), (ULONG_PTR)Token);
    if (Create->ParentProcess)
        BasepAddAttribute(&List, PS_ATTRIBUTE_PARENT_PROCESS, sizeof(HANDLE), (ULONG_PTR)Create->ParentProcess);
    if (Create->HandleList)
        BasepAddAttribute(&List, PS_ATTRIBUTE_HANDLE_LIST, Create->HandleListSize, (ULONG_PTR)Create->HandleList);
    if (Create->JobList)
        BasepAddAttribute(&List, PS_ATTRIBUTE_JOB_LIST, Create->JobCount * sizeof(HANDLE), (ULONG_PTR)Create->JobList);
    if (Create->MitigationSize)
    {
        BasepAddAttribute(&List, PS_ATTRIBUTE_MITIGATION_OPTIONS, Create->MitigationSize,
                          (ULONG_PTR)Create->MitigationOptions);
    }
    if (Create->HasChildPolicy)
        BasepAddAttribute(&List, PS_ATTRIBUTE_CHILD_PROCESS_POLICY, sizeof(ULONG), (ULONG_PTR)&Create->ChildPolicy);
    if (Create->HasAllPackagesPolicy)
    {
        BasepAddAttribute(&List, PS_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY, sizeof(ULONG),
                          (ULONG_PTR)&Create->AllPackagesPolicy);
    }
    if (Create->HasComponentFilter)
    {
        BasepAddAttribute(&List, PS_ATTRIBUTE_COMPONENT_FILTER, sizeof(Create->ComponentFilter),
                          (ULONG_PTR)&Create->ComponentFilter);
    }
    if (Create->HasProtection)
        BasepAddAttribute(&List, PS_ATTRIBUTE_PROTECTION_LEVEL, sizeof(Create->Protection), Create->Protection.Level);
    if (Flags & CREATE_DEFAULT_ERROR_MODE)
        BasepAddAttribute(&List, PS_ATTRIBUTE_ERROR_MODE, sizeof(ULONG), SEM_FAILCRITICALERRORS);
    if (Create->Isolation && Create->Isolation->IsolationEnabled)
    {
        Status = BasepIsolateNames(&List, Create->Isolation, Token, &Isolation, IsolationObjects);
        if (!NT_SUCCESS(Status))
            goto Failure;
        IsolationCount = BASEP_ISOLATION_OBJECTS;
    }
    Priority = BasepTakePriorityClass(Flags, &PriorityPrivilege);
    if (Priority != PROCESS_PRIORITY_CLASS_INVALID)
        BasepAddAttribute(&List, PS_ATTRIBUTE_PRIORITY_CLASS, sizeof(Priority), Priority);

    /* Without the privilege the kernel decides whether the image may have large pages */
    if (Program->LargePages && !NT_SUCCESS(RtlAcquirePrivilege(&Privilege, 1, 0, &LargePagePrivilege)))
        LargePagePrivilege = NULL;

    CreateInfo.Size = sizeof(CreateInfo);
    CreateInfo.State = PsCreateInitialState;
    Status = NtCreateUserProcess(&Process, &Thread, PROCESS_ALL_ACCESS, THREAD_ALL_ACCESS,
                                 BaseFormatObjectAttributes(&ProcessAttributes, ProcessSecurity),
                                 BaseFormatObjectAttributes(&ThreadAttributes, ThreadSecurity), ProcessFlags,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED, Parameters, &CreateInfo, (PPS_ATTRIBUTE_LIST)&List);
    if (LargePagePrivilege)
        RtlReleasePrivilege(LargePagePrivilege);
    if (PriorityPrivilege)
        RtlReleasePrivilege(PriorityPrivilege);
    if (!NT_SUCCESS(Status))
    {
        Process = Thread = NULL;
        if (CreateInfo.State == PsCreateFailOnSectionCreate && CreateInfo.FailSection.FileHandle)
            NtClose(CreateInfo.FailSection.FileHandle);
        goto Failure;
    }
    ASSERT(CreateInfo.State == PsCreateSuccess);
    ASSERT(CreateInfo.SuccessState.PebAddressNative != 0);
    if (CreateInfo.SuccessState.FileHandle)
        NtClose(CreateInfo.SuccessState.FileHandle);
    if (CreateInfo.SuccessState.SectionHandle)
        NtClose(CreateInfo.SuccessState.SectionHandle);

    BasepInheritConsole(Process, &CreateInfo, Console, DuplicateHandles,
                        Image.SubSystemType == IMAGE_SUBSYSTEM_WINDOWS_CUI);
    if (ShimData)
    {
        Status = BasepWriteShimData(Process, &CreateInfo, ShimData, ShimDataSize);
        if (!NT_SUCCESS(Status))
            goto Failure;
    }
    if (Program->Job)
    {
        Status = NtAssignProcessToJobObject(Program->Job, Process);
        if (!NT_SUCCESS(Status))
        {
            Status = STATUS_ACCESS_DENIED;
            goto Failure;
        }
    }
    Status = BasepAnnounceProcess(Process, Thread, &ClientId, &Image, &CreateInfo, Startup, Flags, UserToken != NULL);
    if (!NT_SUCCESS(Status))
        goto Failure;

    if (!(Flags & CREATE_SUSPENDED))
        NtResumeThread(Thread, NULL);
    Information->hProcess = Process;
    Information->hThread = Thread;
    Information->dwProcessId = HandleToUlong(ClientId.UniqueProcess);
    Information->dwThreadId = HandleToUlong(ClientId.UniqueThread);

Failure:
    BasepCloseIsolationObjects(IsolationObjects, IsolationCount);
    if (LowBox)
        NtClose(LowBox);
    if (NT_SUCCESS(Status))
        return TRUE;
    if (Process)
    {
        NtTerminateProcess(Process, Status);
        NtClose(Process);
        NtClose(Thread);
    }
    BaseSetLastNTError(Status);
    return FALSE;
}

/* Gives the environment in Unicode. Converted is what the caller has to free */
static
BOOL
BasepConvertEnvironment(
    _In_ PVOID Environment,
    _In_ BOOLEAN Unicode,
    _Out_ PVOID *Converted)
{
    SIZE_T Size;
    ULONG WideSize;
    NTSTATUS Status;

    *Converted = NULL;
    if (Unicode)
    {
        Status = BasepQueryEnvironmentSizeW(Environment, &Size);
    }
    else
    {
        Status = BasepQueryEnvironmentSizeA(Environment, &Size);
        if (NT_SUCCESS(Status) && Size > MAXLONG)
            Status = STATUS_INVALID_PARAMETER;
        if (NT_SUCCESS(Status))
            Status = RtlMultiByteToUnicodeSize(&WideSize, Environment, (ULONG)Size);
        if (NT_SUCCESS(Status))
        {
            *Converted = RtlAllocateHeap(RtlGetProcessHeap(), 0, WideSize);
            Status = *Converted ? RtlMultiByteToUnicodeN(*Converted, WideSize, NULL, Environment, (ULONG)Size) : STATUS_NO_MEMORY;
        }
    }
    if (NT_SUCCESS(Status))
        return TRUE;
    RtlFreeHeap(RtlGetProcessHeap(), 0, *Converted);
    *Converted = NULL;
    BaseSetLastNTError(Status);
    return FALSE;
}

static
BOOL
BasepCheckCurrentDirectory(
    _In_ PCWSTR Name,
    _Out_writes_(Count) PWSTR Path,
    _In_ ULONG Count)
{
    ULONG Length, Attributes;

    if (!*Name)
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    Length = GetFullPathNameW(Name, Count, Path, NULL);
    Attributes = Length && Length < Count ? GetFileAttributesW(Path) : INVALID_FILE_ATTRIBUTES;
    if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY))
        return TRUE;
    SetLastError(ERROR_DIRECTORY);
    return FALSE;
}

BOOL
WINAPI
CreateProcessInternalW(
    HANDLE hUserToken,
    LPCWSTR lpApplicationName,
    LPWSTR lpCommandLine,
    LPSECURITY_ATTRIBUTES lpProcessAttributes,
    LPSECURITY_ATTRIBUTES lpThreadAttributes,
    BOOL bInheritHandles,
    DWORD dwCreationFlags,
    LPVOID lpEnvironment,
    LPCWSTR lpCurrentDirectory,
    LPSTARTUPINFOW lpStartupInfo,
    LPPROCESS_INFORMATION lpProcessInformation,
    PHANDLE hNewToken)
{
    BASEP_CREATE_ATTRIBUTES Create = { 0 };
    BASEP_PROGRAM Program = { 0 };
    PRTL_USER_PROCESS_PARAMETERS Parameters = NULL;
    PVOID Converted = NULL, ShimData = NULL, SxsData = NULL;
    ULONG ShimDataSize = 0, SxsDataSize = 0, FusionFlags = 0;
    WCHAR Directory[MAX_PATH + 1];
    BOOL Result = FALSE;
    PWSTR Path;
    NTSTATUS Status;

    if (hNewToken)
        *hNewToken = NULL;
    if (!lpStartupInfo || !lpProcessInformation || (!lpApplicationName && !lpCommandLine) ||
        (dwCreationFlags & (CREATE_NEW_CONSOLE | DETACHED_PROCESS)) == (CREATE_NEW_CONSOLE | DETACHED_PROCESS) ||
        (dwCreationFlags & (CREATE_SEPARATE_WOW_VDM | CREATE_SHARED_WOW_VDM)) == (CREATE_SEPARATE_WOW_VDM | CREATE_SHARED_WOW_VDM))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    RtlZeroMemory(lpProcessInformation, sizeof(*lpProcessInformation));
    if (dwCreationFlags & EXTENDED_STARTUPINFO_PRESENT)
    {
        if (lpStartupInfo->cb != sizeof(STARTUPINFOEXW))
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        if (!BasepCaptureCreateAttributes((const STARTUPINFOEXW *)lpStartupInfo, bInheritHandles, &Create))
            return FALSE;
    }

    if (lpEnvironment)
    {
        if (!BasepConvertEnvironment(lpEnvironment, (dwCreationFlags & CREATE_UNICODE_ENVIRONMENT) != 0, &Converted))
            return FALSE;
        if (Converted)
            lpEnvironment = Converted;
    }
    Program.Application = lpApplicationName;
    if (lpApplicationName && (!lpCommandLine || !*lpCommandLine))
    {
        const PCWSTR Parts[] = { L"\"", lpApplicationName, L"\"" };

        Program.CommandLine = BasepJoinStrings(RTL_NUMBER_OF(Parts), Parts);
    }
    else if (wcslen(lpCommandLine) > BASEP_MAXIMUM_COMMAND_LINE)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        goto Cleanup;
    }
    else
    {
        Program.CommandLine = BasepJoinStrings(1, (const PCWSTR *)&lpCommandLine);
    }
    if (!Program.CommandLine)
        goto Cleanup;

    /* A program is searched for before the directory is looked at, but opened after that */
    if (!Program.Application && !BasepFindProgram(&Program))
        goto Cleanup;
    if (lpCurrentDirectory)
    {
        if (!BasepCheckCurrentDirectory(lpCurrentDirectory, Directory, RTL_NUMBER_OF(Directory)))
            goto Cleanup;
        lpCurrentDirectory = Directory;
    }
    if (!BasepOpenProcessProgram(&Program, hUserToken, dwCreationFlags))
        goto Cleanup;

    Path = Program.Path ? Program.Path : (PWSTR)Program.Application;
    Status = BasepBuildShimData(Program.File, Path, lpEnvironment, Program.Image.Machine, &ShimData, &ShimDataSize,
                                &SxsData, &SxsDataSize, &FusionFlags);
    if (!NT_SUCCESS(Status))
    {
        if (Status == STATUS_ACCESS_DENIED)
            SetLastError(ERROR_CANCELLED);
        else
            BaseSetLastNTError(Status);
        goto Cleanup;
    }
    if (!BasepBuildParameters(&Program, lpStartupInfo, lpEnvironment, lpCurrentDirectory, &Parameters))
        goto Cleanup;
    Status = BasepCheckAppCertDlls(Parameters->ImagePathName.Buffer);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        goto Cleanup;
    }

    Result = BasepStartProgram(&Program, &Create, Parameters, hUserToken, lpProcessAttributes, lpThreadAttributes,
                               bInheritHandles, dwCreationFlags, lpStartupInfo, ShimData, ShimDataSize, lpProcessInformation);
    if (Result && hUserToken && hNewToken)
    {
        *hNewToken = Program.Token;
        Program.Token = NULL;
    }

Cleanup:
    if (Parameters)
        RtlDestroyProcessParameters(Parameters);
    BasepFreeAppCompatData(ShimData, SxsData);
    if (Program.Token)
        NtClose(Program.Token);
    if (Program.Job)
        NtClose(Program.Job);
    BasepForgetProgram(&Program);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Program.CommandLine);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Converted);
    return Result;
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
CreateProcessW(
    LPCWSTR lpApplicationName,
    LPWSTR lpCommandLine,
    LPSECURITY_ATTRIBUTES lpProcessAttributes,
    LPSECURITY_ATTRIBUTES lpThreadAttributes,
    BOOL bInheritHandles,
    DWORD dwCreationFlags,
    LPVOID lpEnvironment,
    LPCWSTR lpCurrentDirectory,
    LPSTARTUPINFOW lpStartupInfo,
    LPPROCESS_INFORMATION lpProcessInformation)
{
    return CreateProcessInternalW(NULL, lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
                                  bInheritHandles, dwCreationFlags, lpEnvironment, lpCurrentDirectory, lpStartupInfo,
                                  lpProcessInformation, NULL);
}
