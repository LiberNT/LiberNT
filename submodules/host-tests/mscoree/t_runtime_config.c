/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The configuration beside a program chooses its .NET runtime, and a long program path stays inside its buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>

/* Built with this file, so that a write past a buffer is noticed */
static unsigned short *CopyText(unsigned short *To, const unsigned short *From)
{
    unsigned short *End = To;

    while ((*End++ = *From++) != 0) ;
    return To;
}
static unsigned short *AddText(unsigned short *To, const unsigned short *From)
{
    unsigned short *End = To;

    while (*End)
        End++;
    CopyText(End, From);
    return To;
}

/* The interface identifiers, which the library uuid has on the target */
#define INITGUID
#define wcscpy(To, From) CopyText(To, From)
#define wcscat(To, From) AddText(To, From)
#include "dll/win32/monohost/metahost.c"
#undef wcscpy
#undef wcscat
#include "monohostenv.h"

static WCHAR Parsed[2000];
static supported_runtime Supported;
static BOOL Listed;

void WINAPI EnterCriticalSection(CRITICAL_SECTION *Lock) { }
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *Lock) { }

HRESULT parse_config_file(LPCWSTR File, parsed_config_file *Result)
{
    lstrcpyW(Parsed, File);
    memset(Result, 0, sizeof(*Result));
    list_init(&Result->supported_runtimes);
    if (!Listed)
        return E_FAIL;
    Supported.version = (WCHAR *)L"v2.0.50727";
    list_add_tail(&Result->supported_runtimes, &Supported.entry);
    return S_OK;
}
void free_parsed_config_file(parsed_config_file *Result) { }

/* The configuration names version 2, the caller version 4: without a configuration the caller decides */
static void
Choose(int Length)
{
    const WCHAR *Program = Text(L"C:\\Program\\", Length - 4, L".exe");
    ICLRRuntimeInfo *Info = NULL;
    HRESULT hr;

    Listed = TRUE;
    hr = get_runtime_info(Program, L"v4.0.30319", NULL, NULL, 0, 0, FALSE, &Info);
    HOST_CHECK_MSG(hr == S_OK && Info != NULL, "%#x", (unsigned)hr);
    HOST_CHECK(Info == &runtimes[Length < MAX_PATH ? 2 : 3].ICLRRuntimeInfo_iface);
    if (Length < MAX_PATH)
        HOST_CHECK(wcslen(Parsed) == Length + 7 && !wcsncmp(Parsed, Program, Length) && !wcscmp(Parsed + Length, L".config"));
    else
        HOST_CHECK_MSG(!Parsed[0], "a path of %d characters is opened", (int)wcslen(Parsed));
}

static void
Given(int Length)
{
    ICLRRuntimeInfo *Info = NULL;

    HOST_CHECK(get_runtime_info(Text(L"C:\\Program\\", Length - 4, L".exe"), L"v4.0.30319", L"C:\\Given.config", NULL, 0, 0, FALSE, &Info) == S_OK);
    HOST_CHECK(Info == &runtimes[3].ICLRRuntimeInfo_iface && !wcscmp(Parsed, L"C:\\Given.config"));
}

const char *wine_dbgstr_an(const char *s, int n) { return ""; }
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, LPVOID *Context) { return TRUE; }
void WINAPI AcquireSRWLockShared(SRWLOCK *Lock) { }
void WINAPI ReleaseSRWLockShared(SRWLOCK *Lock) { }
LSTATUS WINAPI RegOpenKeyA(HKEY Key, LPCSTR Name, PHKEY Result) { return ERROR_FILE_NOT_FOUND; }
DWORD WINAPI GetModuleFileNameW(HMODULE Module, LPWSTR File, DWORD Size) { lstrcpyW(File, L"C:\\Program\\app.exe"); return 18; }
INT WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCCH Narrow, INT Length, LPWSTR Wide, INT Size)
{
    int i, Needed = strlen(Narrow) + 1;

    for (i = 0; Size && i < Needed; i++)
        Wide[i] = (unsigned char)Narrow[i];
    return Needed;
}

/* The result has fewer than MAX_PATH characters; without room for it the path is empty */
BOOL WINAPI PathAppendW(LPWSTR Path, LPCWSTR More)
{
    int Length = lstrlenW(Path);

    if (!*More)
        return TRUE;
    if (Length + 1 + lstrlenW(More) >= MAX_PATH)
    {
        Path[0] = 0;
        return FALSE;
    }
    Path[Length] = '\\';
    lstrcpyW(Path + Length + 1, More);
    return TRUE;
}

static WCHAR Tried[8][600];
static int Tries, Found;
static const char *Language;

char *
WtoA(const WCHAR *Wide)
{
    HOST_CHECK(Tries < 8 && lstrlenW(Wide) < 600);
    lstrcpyW(Tried[Tries], Wide);
    return strdup("");
}
static MonoAssembly *OpenAssembly(const char *File, MonoImageOpenStatus *Status) { return ++Tries == Found ? (MonoAssembly *)1 : NULL; }
static const char *AssemblyName(MonoAssemblyName *From) { return "Lib"; }
static const char *AssemblyCulture(MonoAssemblyName *From) { return Language; }
static char *AssemblyText(MonoAssemblyName *From) { return strdup("Lib"); }
static UINT16 AssemblyVersion(MonoAssemblyName *From, UINT16 *Minor, UINT16 *Build, UINT16 *Revision)
{
    if (Minor)
        *Minor = *Build = *Revision = 0;
    return 1;
}

/* A folder of this length and a short one behind it: every file whose path fits is looked for, in the order of Mono */
static void
Search(int Length)
{
    static const WCHAR *const Files[] = { L"\\Lib.dll", L"\\Lib.exe", L"\\Lib\\Lib.dll", L"\\Lib\\Lib.exe" };
    static const char *const Languages[] = { NULL, "", "fr-FR" };
    WCHAR *Folders[] = { (WCHAR *)Text(L"C:\\Program\\", Length % 1000, L""), (WCHAR *)L"C:\\Program\\bin", NULL };
    WCHAR Expected[8][600];
    int i, j, Count = 0, Flags = 0;
    MonoAssembly *Result;

    Language = Languages[Length / 1000];
    for (i = 0; i < 2; i++)
    {
        for (j = 0; j < 4; j++)
        {
            lstrcpyW(Expected[Count], Folders[i]);
            lstrcatW(Expected[Count], Language && *Language ? L"\\fr-FR" : L"");
            lstrcatW(Expected[Count], Files[j]);
            Count += lstrlenW(Expected[Count]) < MAX_PATH;
        }
    }

    private_path = Folders;
    mono_assembly_name_get_name = AssemblyName;
    mono_assembly_name_get_culture = AssemblyCulture;
    mono_assembly_name_get_version = AssemblyVersion;
    mono_stringify_assembly_name = AssemblyText;
    mono_assembly_open = OpenAssembly;
    mono_free = free;
    Found = Count;
    Result = wine_mono_assembly_preload_hook_v2_fn((MonoAssemblyName *)1, NULL, &Flags, NULL);
    HOST_CHECK(Result == (MonoAssembly *)1 && Tries == Count);
    for (i = 0; i < Tries && i < Count; i++)
        HOST_CHECK_MSG(!wcscmp(Tried[i], Expected[i]), "try %d has %d characters, not %d", i, (int)lstrlenW(Tried[i]), (int)lstrlenW(Expected[i]));
}

int
main(void)
{
    Run("private folder of this length", Search, 20, 20);
    Run("private folder of this length", Search, 236, 270);
    Run("private folder of this length", Search, 500, 500);
    Run("private folder with an empty culture, 1000 + length", Search, 1244, 1262);
    Run("private folder with a culture, 2000 + length", Search, 2236, 2262);
    Run("program path of this length", Choose, 20, 20);
    Run("program path of this length", Choose, 248, 270);
    Run("program path of this length", Choose, 1000, 1000);
    Run("given configuration, program path of this length", Given, 252, 262);
    return HOST_CHECK_DONE();
}
