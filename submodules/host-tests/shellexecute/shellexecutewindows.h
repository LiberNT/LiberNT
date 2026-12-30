/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The functions of Windows that the start of programs calls, on top of the world of the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

HRESULT SH32_InvokeOpenWith(PCWSTR Path, LPCMINVOKECOMMANDINFO Info, HANDLE *Process)
{
    HostChoices++;
    HostChosenFile = Path;
    return HostChoiceResult;
}

HRESULT SHCoInitializeAnyApartment(VOID) { return S_OK; }

extern "C"
{
HINSTANCE shell32_hInstance;

/* Registry */
WINADVAPI LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    CStringW Path;
    LONG Error;

    *Result = NULL;
    for (PCWSTR Part = SubKey, End; Part && *Part; Part = End + (*End == L'\\'))
    {
        End = wcschr(Part, L'\\');
        End = End ? End : Part + wcslen(Part);
        if (End - Part > 255)
            return ERROR_INVALID_PARAMETER;
    }
    Error = HostOpen(Key, SubKey, Path);
    if (Error)
        return Error;
    for (UINT i = 0; i < _countof(HostKeys); i++)
    {
        if (HostKeys[i].IsEmpty())
        {
            HostKeys[i] = Path;
            HostOpenKeys++;
            *Result = (HKEY)(UINT_PTR)(i + 1);
            return ERROR_SUCCESS;
        }
    }
    return ERROR_OUTOFMEMORY;
}
WINADVAPI LSTATUS WINAPI RegOpenKeyW(HKEY Key, LPCWSTR SubKey, PHKEY Result) { return RegOpenKeyExW(Key, SubKey, 0, KEY_READ, Result); }
WINADVAPI LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    CStringW Path;

    if (Key == HKEY_CLASSES_ROOT || Key == HKEY_LOCAL_MACHINE || Key == HKEY_CURRENT_USER)
        return ERROR_SUCCESS;
    HOST_CHECK(HostKeyPath(Key, NULL, Path));
    HostKeys[(UINT_PTR)Key - 1].Empty();
    HostOpenKeys--;
    return ERROR_SUCCESS;
}
WINADVAPI LSTATUS WINAPI RegEnumKeyExW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Count, LPDWORD, LPWSTR, LPDWORD, PFILETIME)
{
    CStringW Path, Part, Names[_countof(HostEntries)];
    UINT Found = 0, k;

    if (!HostKeyPath(Key, NULL, Path))
        return ERROR_INVALID_HANDLE;
    for (UINT i = 0; i < HostEntryCount; i++)
    {
        if (!HostBelow(HostEntries[i], Path, Part))
            continue;
        for (k = 0; k < Found && Names[k].CompareNoCase(Part); k++)
            ;
        if (k == Found)
            Names[Found++] = Part;
    }
    /* The names come in the order of the alphabet */
    for (UINT i = 0; i < Found; i++)
    {
        for (k = i + 1; k < Found; k++)
        {
            if (Names[k].CompareNoCase(Names[i]) < 0)
            {
                Part = Names[i];
                Names[i] = Names[k];
                Names[k] = Part;
            }
        }
    }
    if (Index >= Found)
        return ERROR_NO_MORE_ITEMS;
    if ((DWORD)Names[Index].GetLength() >= *Count)
        return ERROR_MORE_DATA;
    wcscpy(Name, Names[Index]);
    *Count = Names[Index].GetLength();
    return ERROR_SUCCESS;
}
WINADVAPI LSTATUS WINAPI RegEnumKeyW(HKEY Key, DWORD Index, LPWSTR Name, DWORD Count)
{
    return RegEnumKeyExW(Key, Index, Name, &Count, NULL, NULL, NULL, NULL);
}
WINADVAPI LSTATUS WINAPI RegEnumValueW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Count, LPDWORD, LPDWORD, LPBYTE, LPDWORD)
{
    CStringW Path;

    if (!HostKeyPath(Key, NULL, Path))
        return ERROR_INVALID_HANDLE;
    for (UINT i = 0; i < HostEntryCount; i++)
    {
        if (HostEntries[i].Key.CompareNoCase(Path) || Index--)
            continue;
        if ((DWORD)HostEntries[i].Name.GetLength() >= *Count)
            return ERROR_MORE_DATA;
        wcscpy(Name, HostEntries[i].Name);
        *Count = HostEntries[i].Name.GetLength();
        return ERROR_SUCCESS;
    }
    return ERROR_NO_MORE_ITEMS;
}
WINADVAPI LSTATUS WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    return HostRead(Key, NULL, Name, FALSE, Type, Data, Size);
}
WINADVAPI LSTATUS WINAPI RegQueryValueW(HKEY Key, LPCWSTR SubKey, LPWSTR Data, PLONG Size)
{
    return HostRead(Key, SubKey, NULL, FALSE, NULL, Data, (DWORD *)Size);
}
WINADVAPI LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    return HostRead(Key, SubKey, Name, !(Flags & RRF_NOEXPAND), Type, Data, Size);
}
LSTATUS WINAPI SHRegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, SRRF Flags, LPDWORD Type, LPVOID Data, LPDWORD Size)
{
    return HostRead(Key, SubKey, Name, TRUE, Type, Data, Size);
}
DWORD WINAPI SHGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, LPDWORD Type, LPVOID Data, LPDWORD Size)
{
    return HostRead(Key, SubKey, Name, TRUE, Type, Data, Size);
}
DWORD WINAPI SHQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD, LPDWORD Type, LPVOID Data, LPDWORD Size)
{
    return HostRead(Key, NULL, Name, TRUE, Type, Data, Size);
}
BOOL WINAPI SHRegGetBoolUSValueW(LPCWSTR Key, LPCWSTR Name, BOOL Ignore, BOOL Default)
{
    return !_wcsicmp(Name, L"MaximizeApps") ? HostMaximize : Default;
}
DWORD WINAPI SH32_InternalRestricted(DWORD Policy) { return HostHooksAllowed; }
ULONG WINAPI SHGetAppCompatFlags(ULONG Mask) { return HostCompatibility & Mask; }
HRESULT WINAPI SHWindowsPolicyGetValue(REFGUID Policy, LPVOID Data, LPDWORD Size)
{
    if (!HostSearchPolicy || !IsEqualGUID(Policy, POLID_UsePathEnvVarForCommandTemplates) || *Size < sizeof(DWORD))
        return E_FAIL;
    *(DWORD *)Data = TRUE;
    return S_OK;
}

/* Text */
int WINAPI StrCmpNIW(LPCWSTR First, LPCWSTR Second, int Count) { return _wcsnicmp(First, Second, Count); }
int WINAPI StrCmpNW(LPCWSTR First, LPCWSTR Second, int Count) { return wcsncmp(First, Second, Count); }
int WINAPI StrCmpIW(LPCWSTR First, LPCWSTR Second) { return _wcsicmp(First, Second); }
LPWSTR WINAPI StrChrW(LPCWSTR Text, WCHAR Character) { return (LPWSTR)wcschr(Text, Character); }
LPWSTR WINAPI StrStrIW(LPCWSTR Text, LPCWSTR Part)
{
    for (; *Text; Text++)
    {
        if (!_wcsnicmp(Text, Part, wcslen(Part)))
            return (LPWSTR)Text;
    }
    return NULL;
}
LPWSTR WINAPI StrRStrIW(LPCWSTR Text, LPCWSTR End, LPCWSTR Part)
{
    LPWSTR Found = NULL, Next;

    for (Next = StrStrIW(Text, Part); Next; Next = StrStrIW(Next + 1, Part))
        Found = Next;
    return Found;
}
LPWSTR WINAPI StrCpyNW(LPWSTR Target, LPCWSTR Source, int Count) { return lstrcpynW(Target, Source, Count); }
BOOL WINAPI StrTrimW(LPWSTR Text, LPCWSTR Characters)
{
    size_t Start = 0, End = wcslen(Text);

    while (Text[Start] && wcschr(Characters, Text[Start]))
        Start++;
    while (End > Start && wcschr(Characters, Text[End - 1]))
        End--;
    memmove(Text, Text + Start, (End - Start) * sizeof(WCHAR));
    Text[End - Start] = 0;
    return TRUE;
}
BOOL WINAPI StrToIntExW(LPCWSTR Text, DWORD Flags, LPINT Value)
{
    return sscanf(CStringA(Text), !_wcsnicmp(Text, L"0x", 2) ? "%x" : "%d", Value) == 1;
}
LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source) { return wcscpy(Target, Source); }
LPWSTR WINAPI lstrcatW(LPWSTR Target, LPCWSTR Source) { return wcscat(Target, Source); }
int WINAPI lstrlenA(LPCSTR Text) { return Text ? (int)strlen(Text) : 0; }
int WINAPI LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Text, int Count)
{
    StringCchCopyW(Text, Count, Id == IDS_SHLEXEC_NOASSOC ? L"No program." : Id == IDS_FILE_NOT_FOUND ? L"No file '%s'." : L"?");
    return (int)wcslen(Text);
}

/* Paths */
WINBASEAPI DWORD WINAPI GetFullPathNameW(LPCWSTR Path, DWORD Count, LPWSTR Target, LPWSTR *Name)
{
    CStringW Text(Path);
    int Length;

    if (!*Path)
        return 0;
    Text.Replace(L'/', L'\\');
    if (Text[0] == L'\\' && Text[1] != L'\\')
        Text = L"C:" + Text;
    Text = HostCombine(L"C:\\current", Text + L"\\");
    for (Length = Text.GetLength(); Length > 3 && (Text[Length - 1] == L'\\' || Text[Length - 1] == L'.' || Text[Length - 1] == L' '); Length--)
        ;
    /* A backslash at the end stays if the caller gave it */
    Text = Text.Left(Length);
    if (Length > 3 && (Path[wcslen(Path) - 1] == L'\\' || Path[wcslen(Path) - 1] == L'/'))
        Text += L'\\';
    if ((DWORD)Text.GetLength() >= Count)
        return Text.GetLength() + 1;
    wcscpy(Target, Text);
    if (Name)
        *Name = PathFindFileNameW(Target);
    return Text.GetLength();
}
WINBASEAPI DWORD WINAPI GetCurrentDirectoryW(DWORD Count, LPWSTR Path) { return GetFullPathNameW(L".", Count, Path, NULL); }
WINBASEAPI BOOL WINAPI SetCurrentDirectoryW(LPCWSTR Path) { return TRUE; }
WINBASEAPI UINT WINAPI GetWindowsDirectoryW(LPWSTR Path, UINT Count) { return StringCchCopyW(Path, Count, L"C:\\Windows"), 10; }
WINBASEAPI UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Count) { return StringCchCopyW(Path, Count, L"C:\\Windows\\System32"), 19; }
WINBASEAPI DWORD WINAPI GetModuleFileNameW(HMODULE Module, LPWSTR Name, DWORD Count)
{
    StringCchCopyW(Name, Count, HostRunDll ? L"C:\\Windows\\System32\\rundll32.exe" : L"C:\\test.exe");
    return (DWORD)wcslen(Name);
}
HRESULT WINAPI SHGetFolderPathW(HWND Window, int Folder, HANDLE Token, DWORD Flags, LPWSTR Path)
{
    switch (Folder & 0xff)
    {
        case CSIDL_SYSTEM: wcscpy(Path, L"C:\\Windows\\System32"); break;
        case CSIDL_WINDOWS: wcscpy(Path, L"C:\\Windows"); break;
        case CSIDL_PROGRAM_FILES: wcscpy(Path, L"C:\\Program Files"); break;
        default: wcscpy(Path, L"C:\\data"); break;
    }
    return S_OK;
}
BOOL WINAPI PathIsFileSpecW(LPCWSTR Path) { return !wcschr(Path, L'\\') && !wcschr(Path, L':'); }
BOOL WINAPI PathIsRootW(LPCWSTR Path) { return Path[0] && HostRootLength(Path) == wcslen(Path); }
BOOL WINAPI PathStripToRootW(LPWSTR Path) { return Path[HostRootLength(Path)] = 0, *Path != 0; }
BOOL WINAPI PathIsURLW(LPCWSTR Path)
{
    size_t i;

    for (i = 0; iswalnum(Path[i]) || Path[i] == L'+' || Path[i] == L'-' || Path[i] == L'.'; i++)
        ;
    return i > 1 && Path[i] == L':';
}
BOOL WINAPI UrlIsW(LPCWSTR Address, URLIS Kind)
{
    return Kind == URLIS_FILEURL ? !_wcsnicmp(Address, L"file:", 5) : PathIsURLW(Address);
}
HRESULT WINAPI PathCreateFromUrlW(LPCWSTR Address, LPWSTR Path, LPDWORD Count, DWORD Reserved)
{
    CStringW Text(Address + (_wcsnicmp(Address, L"file:///", 8) ? 5 : 8));

    Text.Replace(L'/', L'\\');
    Text.Replace(L"%20", L" ");
    if ((DWORD)Text.GetLength() >= *Count)
        return E_POINTER;
    wcscpy(Path, Text);
    return S_OK;
}
BOOL WINAPI PathFileExistsDefExtAndAttributesW(LPWSTR Path, DWORD Which, DWORD *Attributes)
{
    static const struct { DWORD Flag; PCWSTR Text; } Extensions[] =
    {
        { WHICH_PIF, L".pif" }, { WHICH_COM, L".com" }, { WHICH_EXE, L".exe" }, { WHICH_BAT, L".bat" },
        { WHICH_LNK, L".lnk" }, { WHICH_CMD, L".cmd" },
    };
    const size_t Length = wcslen(Path);

    if (!*PathFindExtensionW(Path) || !(Which & WHICH_OPTIONAL))
    {
        for (UINT i = 0; Which && !*PathFindExtensionW(Path) && i < _countof(Extensions) && Length < MAX_PATH - 5; i++)
        {
            if (!(Which & Extensions[i].Flag))
                continue;
            wcscpy(Path + Length, Extensions[i].Text);
            if (PathFileExistsW(Path))
                break;
            Path[Length] = 0;
        }
    }
    if (!PathFileExistsW(Path))
        return FALSE;
    if (Attributes)
        *Attributes = HostFind(Path)->Attributes;
    return TRUE;
}
BOOL WINAPI PathFileExistsDefExtW(LPWSTR Path, DWORD Which) { return PathFileExistsDefExtAndAttributesW(Path, Which, NULL); }
BOOL WINAPI PathFindOnPathExW(LPWSTR Name, LPCWSTR *Others, DWORD Which)
{
    static const PCWSTR Known[] = { L"C:\\Windows\\System32", L"C:\\Windows", L"C:\\searched", NULL };
    const PCWSTR *const Lists[] = { Others, Known };
    WCHAR Path[MAX_PATH];

    for (UINT i = 0; i < _countof(Lists); i++)
    {
        for (UINT k = 0; Lists[i] && Lists[i][k]; k++)
        {
            if (PathCombineW(Path, Lists[i][k], Name) && PathFileExistsDefExtW(Path, Which))
            {
                wcscpy(Name, Path);
                return TRUE;
            }
        }
    }
    return FALSE;
}
BOOL WINAPI PathFindOnPathW(LPWSTR Name, LPCWSTR *Others) { return PathFindOnPathExW(Name, Others, 0); }
WINBASEAPI DWORD WINAPI SearchPathW(LPCWSTR Folder, LPCWSTR Name, LPCWSTR Extension, DWORD Count, LPWSTR Target, LPWSTR *Part)
{
    PCWSTR Folders[] = { Folder, NULL };
    WCHAR Path[MAX_PATH];

    if (FAILED(StringCchCopyW(Path, _countof(Path), Name)))
        return 0;
    if (Extension && !*PathFindExtensionW(Path))
        StringCchCatW(Path, _countof(Path), Extension);
    if (!PathFileExistsW(Path) && !PathFindOnPathExW(Path, Folders, 0))
        return 0;
    HostCopy(Target, Count, Path);
    if (Part)
        *Part = PathFindFileNameW(Target);
    return (DWORD)wcslen(Target);
}
BOOL WINAPI PathIsExeW(LPCWSTR Path)
{
    static const PCWSTR Programs[] = { L".exe", L".com", L".pif", L".cmd", L".bat", L".scf", L".scr" };

    for (UINT i = 0; i < _countof(Programs); i++)
    {
        if (!_wcsicmp(PathFindExtensionW(Path), Programs[i]))
            return TRUE;
    }
    return FALSE;
}
LPWSTR WINAPI PathGetArgsW(LPCWSTR Path)
{
    BOOL Quoted = FALSE;

    for (; *Path; Path++)
    {
        if (*Path == L' ' && !Quoted)
            return (LPWSTR)Path + 1;
        Quoted ^= *Path == L'"';
    }
    return (LPWSTR)Path;
}
VOID WINAPI PathRemoveArgsW(LPWSTR Path)
{
    LPWSTR Rest = PathGetArgsW(Path);

    if (*Rest)
        Rest[-1] = 0;
    else if (Rest > Path && Rest[-1] == L' ')
        Rest[-1] = 0;
}
BOOL WINAPI PathIsValidCharW(WCHAR Character, DWORD Class) { return Character >= L' ' && !wcschr(L"\"*/:<>?\\|", Character); }
HRESULT WINAPI PathCchCombineEx(PWSTR Target, size_t Count, PCWSTR Folder, PCWSTR More, ULONG Flags)
{
    return StringCchCopyW(Target, Count, HostCombine(Folder, More));
}
HRESULT WINAPI PathCchAddExtension(PWSTR Path, size_t Count, PCWSTR Extension)
{
    return *PathFindExtensionW(Path) ? S_FALSE : StringCchCatW(Path, Count, Extension);
}
/* The system names the kind of some extensions itself, the registry that of the others */
HRESULT WINAPI AssocGetPerceivedType(LPCWSTR Extension, PERCEIVED *Type, INT *Flags, LPWSTR *Name)
{
    WCHAR Text[64];
    DWORD Size = sizeof(Text);
    HKEY Key;
    LONG Error;

    *Type = PERCEIVED_TYPE_UNSPECIFIED;
    *Flags = 0;
    if (!_wcsicmp(Extension, L".jpg"))
    {
        *Type = PERCEIVED_TYPE_IMAGE;
        *Flags = PERCEIVEDFLAG_HARDCODED | PERCEIVEDFLAG_NATIVESUPPORT | PERCEIVEDFLAG_GDIPLUS;
        return SHStrDupW(L"image", Name);
    }
    if (!_wcsicmp(Extension, L".exe"))
    {
        *Type = PERCEIVED_TYPE_APPLICATION;
        *Flags = PERCEIVEDFLAG_HARDCODED;
        return SHStrDupW(L"application", Name);
    }
    Error = RegOpenKeyExW(HKEY_CLASSES_ROOT, Extension, 0, KEY_READ, &Key);
    if (Error)
        return HRESULT_FROM_WIN32(Error);
    Error = SHQueryValueExW(Key, L"PerceivedType", NULL, NULL, Text, &Size);
    RegCloseKey(Key);
    if (Error)
        return HRESULT_FROM_WIN32(Error);
    *Type = _wcsicmp(Text, L"text") ? PERCEIVED_TYPE_CUSTOM : PERCEIVED_TYPE_TEXT;
    *Flags = PERCEIVEDFLAG_SOFTCODED | (*Type == PERCEIVED_TYPE_TEXT ? PERCEIVEDFLAG_NATIVESUPPORT : 0);
    return SHStrDupW(Text, Name);
}
HRESULT WINAPI AssocQueryStringW(ASSOCF Flags, ASSOCSTR Kind, LPCWSTR Name, LPCWSTR Extra, LPWSTR Text, DWORD *Count)
{
    if (_wcsicmp(PathFindExtensionW(Name), Kind == ASSOCSTR_COMMAND ? L".exe" : L".lntx"))
        return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
    if (Text)
        StringCchCopyW(Text, *Count, PROBE);
    *Count = _countof(PROBE);
    return Text ? S_OK : S_FALSE;
}
WINBASEAPI BOOL WINAPI GetBinaryTypeW(LPCWSTR Path, LPDWORD Type) { return PathIsExeW(Path) && PathFileExistsW(Path); }

/* Processes */
WINBASEAPI BOOL WINAPI CreateProcessW(LPCWSTR Program, LPWSTR Line, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL Inherit, DWORD Flags,
                                      LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup, LPPROCESS_INFORMATION Process)
{
    HostStart.Count++;
    HostStart.HasProgram = Program != NULL;
    HostStart.Program = Program;
    HostStart.CommandLine = Line;
    HostStart.Directory = Directory;
    HostStart.Title = Startup->lpTitle;
    HostStart.Flags = Flags;
    HostStart.StartFlags = Startup->dwFlags;
    HostStart.Show = Startup->wShowWindow;
    HostStart.Input = Startup->hStdInput;
    HostStart.Output = Startup->hStdOutput;
    for (PCWSTR Entry = (PCWSTR)Environment; Entry && *Entry; Entry += wcslen(Entry) + 1)
    {
        if (!_wcsnicmp(Entry, L"PATH=", 5))
            HostStart.SearchPath = Entry + 5;
    }
    HostLastError = HostStartError;
    if (HostStartError)
        return FALSE;
    if (HostListenerStarts)
        HostListenerStarts = FALSE;
    HostOpenHandles += 2;
    Process->hProcess = (HANDLE)0x100;
    Process->hThread = (HANDLE)0x200;
    return TRUE;
}
WINADVAPI BOOL WINAPI CreateProcessWithLogonW(LPCWSTR User, LPCWSTR Domain, LPCWSTR Password, DWORD LogonFlags, LPCWSTR Program, LPWSTR Line,
                                              DWORD Flags, LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup,
                                              LPPROCESS_INFORMATION Process)
{
    HostStart.User = User;
    HostStart.Domain = Domain;
    HostStart.LogonFlags = LogonFlags;
    if (HostLogonError)
    {
        HostLastError = HostLogonError;
        HostLogonError = 0;
        return FALSE;
    }
    return CreateProcessW(Program, Line, NULL, NULL, FALSE, Flags, Environment, Directory, Startup, Process);
}
WINBASEAPI BOOL WINAPI CloseHandle(HANDLE Handle)
{
    if (Handle != (HANDLE)0x300)
        HostOpenHandles--;
    return TRUE;
}
static PVOID HostSlots[4];
static DWORD HostSlotCount;
WINBASEAPI DWORD WINAPI TlsAlloc(VOID) { return HostSlotCount++; }
WINBASEAPI BOOL WINAPI TlsFree(DWORD Index) { return TRUE; }
WINBASEAPI LPVOID WINAPI TlsGetValue(DWORD Index) { return HostSlots[Index]; }
WINBASEAPI BOOL WINAPI TlsSetValue(DWORD Index, LPVOID Value) { return HostSlots[Index] = Value, TRUE; }
WINBASEAPI VOID WINAPI ExitProcess(UINT Code) { throw HOST_EXIT { Code }; }
DWORD WINAPI WaitForInputIdle(HANDLE Process, DWORD Time) { return HostWaits++, 0; }
WINBASEAPI VOID WINAPI SetLastError(DWORD Error) { HostLastError = Error; }
WINBASEAPI HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
WINBASEAPI DWORD WINAPI GetCurrentProcessId(VOID) { return 77; }
WINADVAPI BOOL WINAPI OpenProcessToken(HANDLE Process, DWORD Access, PHANDLE Token) { return *Token = (HANDLE)0x300, TRUE; }
WINADVAPI BOOL WINAPI GetTokenInformation(HANDLE Token, TOKEN_INFORMATION_CLASS Class, LPVOID Data, DWORD Room, PDWORD Size)
{
    HOST_CHECK(Class == TokenElevation && Room == sizeof(TOKEN_ELEVATION));
    ((TOKEN_ELEVATION *)Data)->TokenIsElevated = HostElevated;
    *Size = Room;
    return TRUE;
}
static const WCHAR HostEnvironment[] = L"A=1\0Path=C:\\old\0Z=2\0", HostPoorEnvironment[] = L"A=1\0Z=2\0";
WINBASEAPI LPWCH WINAPI GetEnvironmentStringsW(VOID) { return (LPWCH)(HostNoSearchPath ? HostPoorEnvironment : HostEnvironment); }
WINBASEAPI BOOL WINAPI FreeEnvironmentStringsW(LPWCH Block) { return TRUE; }
WINBASEAPI DWORD WINAPI GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Text, DWORD Count)
{
    HOST_CHECK(!_wcsicmp(Name, L"PATH"));
    HostCopy(Text, Count, HostNoSearchPath ? L"" : L"C:\\old");
    return (DWORD)wcslen(Text);
}
HANDLE WINAPI SHAllocShared(LPCVOID Data, DWORD Size, DWORD Process) { return HostShared++, (HANDLE)0x55; }
BOOL WINAPI SHFreeShared(HANDLE Memory, DWORD Process) { return HostShared--, TRUE; }

/* Windows and the dialog, which the user answers at once */
HWND WINAPI GetShellWindow(VOID) { return (HWND)2; }
HWND WINAPI GetDesktopWindow(VOID) { return (HWND)1; }
BOOL WINAPI IsWindowVisible(HWND Window) { return TRUE; }
BOOL WINAPI IsChild(HWND Parent, HWND Window) { return FALSE; }
HMONITOR WINAPI MonitorFromWindow(HWND Window, DWORD Flags) { return (HMONITOR)0x500; }
BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, LPMONITORINFO Info) { return FALSE; }
static LONG_PTR HostDialogData;
LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value) { return HostDialogData = Value; }
LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index) { return HostDialogData; }
HWND WINAPI GetDlgItem(HWND Dialog, int Id) { return (HWND)(UINT_PTR)(0x1000 + Id); }
INT WINAPI GetWindowTextW(HWND Window, LPWSTR Text, int Count) { return HostCopy(Text, Count, L"Current %s"), 10; }
UINT WINAPI GetDlgItemTextW(HWND Dialog, int Id, LPWSTR Text, int Count)
{
    HostCopy(Text, Count, Id == IDC_RUNAS_NAME ? HostDialogName : L"secret");
    return (UINT)wcslen(Text);
}
BOOL WINAPI SetWindowTextW(HWND Window, LPCWSTR Text) { return TRUE; }
LRESULT WINAPI SendDlgItemMessageW(HWND Dialog, int Id, UINT Message, WPARAM wParam, LPARAM lParam) { return 0; }
LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return Message == BM_GETCHECK && Window == GetDlgItem(NULL, IDC_RUNAS_OTHER) ? HostDialogOther : 0;
}
UINT WINAPI IsDlgButtonChecked(HWND Dialog, int Id) { return Id == IDC_RUNAS_OTHER && HostDialogOther; }
BOOL WINAPI EnableWindow(HWND Window, BOOL Enable) { return TRUE; }
SHORT WINAPI GetKeyState(int Key) { return 0; }
BOOL WINAPI EndDialog(HWND Dialog, INT_PTR Result) { return TRUE; }
WINADVAPI BOOL WINAPI GetUserNameW(LPWSTR Name, LPDWORD Count) { return HostCopy(Name, *Count, L"user"), TRUE; }
INT_PTR WINAPI DialogBoxParamW(HINSTANCE Module, LPCWSTR Template, HWND Owner, DLGPROC Procedure, LPARAM Parameter)
{
    HostDialogs++;
    Procedure((HWND)9, WM_INITDIALOG, 0, Parameter);
    Procedure((HWND)9, WM_COMMAND, HostDialogAnswer, 0);
    return HostDialogAnswer;
}

/* Menus */
HMENU WINAPI CreatePopupMenu(VOID) { return HostObjects++, (HMENU)1; }
BOOL WINAPI DestroyMenu(HMENU Menu) { return HostObjects--, TRUE; }
int WINAPI GetMenuItemCount(HMENU Menu) { return HostMenuItems; }
UINT WINAPI GetMenuDefaultItem(HMENU Menu, UINT ByPosition, UINT Flags) { return HostMenu[0].Id; }
BOOL WINAPI GetMenuItemInfoW(HMENU Menu, UINT Index, BOOL ByPosition, LPMENUITEMINFOW Item)
{
    HOST_CHECK(ByPosition);
    if (Index >= HostMenuItems)
        return FALSE;
    Item->wID = HostMenu[Index].Id;
    Item->fState = HostMenu[Index].State;
    if (Item->dwTypeData)
        HostCopy(Item->dwTypeData, Item->cch, HostMenu[Index].Text);
    Item->cch = (UINT)wcslen(HostMenu[Index].Text);
    return TRUE;
}

/* Messages to programs */
UINT WINAPI DdeInitializeW(LPDWORD Instance, PFNCALLBACK Callback, DWORD Command, DWORD Reserved) { return *Instance = 1, HostObjects++, 0; }
BOOL WINAPI DdeUninitialize(DWORD Instance) { return HostObjects--, TRUE; }
HSZ WINAPI DdeCreateStringHandleW(DWORD Instance, LPCWSTR Text, int Page)
{
    PWSTR Copy;

    HostObjects++;
    SHStrDupW(Text, &Copy);
    return (HSZ)Copy;
}
BOOL WINAPI DdeFreeStringHandle(DWORD Instance, HSZ Text) { return HostObjects--, free(Text), TRUE; }
HCONV WINAPI DdeConnect(DWORD Instance, HSZ Service, HSZ Topic, PCONVCONTEXT Context)
{
    if (!HostListener || HostListenerStarts || _wcsicmp((PCWSTR)Service, HostListener) || _wcsicmp((PCWSTR)Topic, HostListenerTopic))
        return NULL;
    return HostObjects++, (HCONV)1;
}
BOOL WINAPI DdeDisconnect(HCONV Conversation) { return HostObjects--, TRUE; }
HDDEDATA WINAPI DdeCreateDataHandle(DWORD, LPBYTE, DWORD, DWORD, HSZ, UINT, UINT) { return NULL; }
HDDEDATA WINAPI DdeClientTransaction(LPBYTE Data, DWORD Size, HCONV Conversation, HSZ Item, UINT Format, UINT Type, DWORD Time, LPDWORD Result)
{
    HOST_CHECK(Type == XTYP_EXECUTE);
    HostConversations++;
    HostDdeText = (PCWSTR)Data;
    HOST_CHECK(Size == (HostDdeText.GetLength() + 1) * sizeof(WCHAR));
    return (HDDEDATA)1;
}
BOOL WINAPI DdeFreeDataHandle(HDDEDATA Data) { return TRUE; }
UINT WINAPI DdeGetLastError(DWORD Instance) { return 0; }

/* Items and objects */
HRESULT SHELL_GetUIObjectOfAbsoluteItem(HWND Window, PCIDLIST_ABSOLUTE Item, REFIID Interface, void **Object)
{
    if (!Item || !IsEqualIID(Interface, IID_IDataObject))
        return HostWorldObject(Window, Item, Interface, Object);
    *Object = static_cast<IDataObject *>(new HostData(Item));
    return S_OK;
}
static PIDLIST_ABSOLUTE HostVirtualList(PCWSTR Name) { return HostAppend(NULL, HOST_VIRTUAL, Name, wcslen(Name)); }
HRESULT WINAPI SHGetNameFromIDList(PCIDLIST_ABSOLUTE List, SIGDN Form, PWSTR *Name)
{
    const HOST_ITEM *Item = (const HOST_ITEM *)List;

    return Item->Size && Item->Type == HOST_VIRTUAL ? SHStrDupW(Item->Name, Name) : HostWorldName(List, Form, Name);
}
HRESULT WINAPI SHParseDisplayName(LPCWSTR Name, IBindCtx *Context, PIDLIST_ABSOLUTE *Item, SFGAOF Mask, SFGAOF *Attributes)
{
    *Item = NULL;
    if (!_wcsicmp(Name, L"shell:none"))
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    if (!_wcsnicmp(Name, L"shell:", 6) || !wcsncmp(Name, L"::{", 3) || PathIsURLW(Name))
    {
        *Item = HostVirtualList(Name);
        return S_OK;
    }
    return SHILCreateFromPathW(Name, Item, NULL);
}
HRESULT WINAPI SHBindToParent(PCIDLIST_ABSOLUTE List, REFIID Interface, void **Folder, PCUITEMID_CHILD *Last)
{
    HostBinds++;
    *Folder = static_cast<IShellFolder *>(new HostParent);
    if (Last)
        *Last = (PCUITEMID_CHILD)List;
    return S_OK;
}
HRESULT WINAPI SHCreateShellItemArrayFromIDLists(UINT Count, PCIDLIST_ABSOLUTE_ARRAY Lists, IShellItemArray **Items)
{
    *Items = new HostItems;
    return S_OK;
}
HRESULT WINAPI SHCreatePropertyBagOnRegKey(HKEY Key, LPCWSTR SubKey, DWORD Mode, REFIID Interface, void **Bag)
{
    *Bag = NULL;
    return E_NOTIMPL;
}
HRESULT WINAPI CoCreateInstance(REFCLSID ClassId, LPUNKNOWN Outer, DWORD Context, REFIID Interface, LPVOID *Object)
{
    CLSID Handler, Delegate;

    CLSIDFromString(HANDLER_TEXT, &Handler);
    CLSIDFromString(DELEGATE_TEXT, &Delegate);
    *Object = NULL;
    if (IsEqualCLSID(ClassId, CLSID_ShellLink))
        return ShellObjectCreator<CShellLink>(Interface, Object);
    if (IsEqualCLSID(ClassId, Handler))
        *Object = static_cast<IShellExtInit *>(new HostHandler);
    else if (IsEqualCLSID(ClassId, Delegate))
        *Object = static_cast<IExecuteCommand *>(new HostDelegate);
    return *Object ? S_OK : REGDB_E_CLASSNOTREG;
}
VOID WINAPI CoUninitialize(VOID) { }
HRESULT WINAPI CoInitialize(LPVOID Reserved) { return S_OK; }
HRESULT WINAPI CoInitializeEx(LPVOID Reserved, DWORD Flags) { return S_OK; }
HRESULT WINAPI SHExtCoCreateInstance(LPCWSTR Text, const CLSID *ClassId, LPUNKNOWN Outer, REFIID Interface, LPVOID *Object)
{
    *Object = !_wcsicmp(Text, HOOK_TEXT) ? static_cast<IShellExecuteHookW *>(new HostHook) : NULL;
    return *Object ? S_OK : REGDB_E_CLASSNOTREG;
}
HRESULT InvokeIExecuteCommand(IExecuteCommand *Command, PCWSTR Verb, IPropertyBag *Bag, IShellItemArray *Items, LPCMINVOKECOMMANDINFOEX Info,
                              IUnknown *Site)
{
    HostDelegates++;
    HostDelegateVerb = Verb;
    HostDelegateParameters = Info->lpParametersW;
    return HostDelegateResult;
}
HRESULT WINAPI SHOpenWithDialog(HWND Window, const OPENASINFO *Info)
{
    HostChoices++;
    HostChosenFile = Info->pcszFile;
    return S_OK;
}
}
