/*
 * PROJECT:     LiberNT Mono host
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build and find the Windows Runtime contract assemblies when Mono and the application have none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <string.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "winreg.h"
#include "winnt.h"
#include "ole2.h"
#include "shlobj.h"
#include "shlwapi.h"
#include "strsafe.h"
#include "mscoree.h"
#include "metahost.h"
#include "corhdr.h"
#include "cordebug.h"
#include "wine/list.h"
#include "monohost.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mscoree);

#define COMPILE_TIMEOUT (10 * 60 * 1000)

static const BYTE ecma_key[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0 };

static const WCHAR *const sources[] =
{
    L"FoundationContract.cs", L"UniversalApiContract.cs", L"WinRT.cs", L"WindowsRuntime.cs"
};

static const struct
{
    const char *name;
    const WCHAR *token;
    const WCHAR *files[2];
    const WCHAR *references[2];
} contracts[] =
{
    { "System.Runtime.WindowsRuntime", L"b77a5c561934e089", { L"WindowsRuntime.cs" } },
    { "Windows.Foundation.FoundationContract", L"", { L"FoundationContract.cs", L"WinRT.cs" } },
    { "Windows.Foundation.UniversalApiContract", L"", { L"UniversalApiContract.cs", L"WinRT.cs" },
      { L"System.Runtime.WindowsRuntime", L"Windows.Foundation.FoundationContract" } },
};

static BOOL file_exists(const WCHAR *directory, const WCHAR *subdirectory, const char *name)
{
    WCHAR path[MAX_PATH];

    if (FAILED(StringCchPrintfW(path, ARRAY_SIZE(path), L"%s\\%s%S.dll", directory, subdirectory, name)))
        return FALSE;
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL application_has_copy(const char *name, WCHAR *const *private_path, char *const *assemblies_path)
{
    WCHAR directory[MAX_PATH], *slash;
    DWORD length;
    int i;

    length = GetModuleFileNameW(NULL, directory, ARRAY_SIZE(directory));
    if (length && length < ARRAY_SIZE(directory) && (slash = wcsrchr(directory, '\\')))
    {
        *slash = 0;
        if (file_exists(directory, L"", name))
            return TRUE;
    }

    for (i = 0; private_path && private_path[i]; i++)
    {
        if (file_exists(private_path[i], L"", name))
            return TRUE;
    }

    for (i = 0; assemblies_path && assemblies_path[i]; i++)
    {
        if (MultiByteToWideChar(CP_UTF8, 0, assemblies_path[i], -1, directory, ARRAY_SIZE(directory)) &&
            file_exists(directory, L"", name))
            return TRUE;
    }

    return FALSE;
}

static BOOL is_administrator(void)
{
    SID_IDENTIFIER_AUTHORITY authority = { SECURITY_NT_AUTHORITY };
    BOOL member = FALSE;
    PSID group;

    if (!AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &group))
        return FALSE;
    if (!CheckTokenMembership(NULL, group, &member))
        member = FALSE;
    FreeSid(group);
    return member;
}

static BOOL get_source_hash(const WCHAR *source_directory, ULONGLONG *hash)
{
    ULONGLONG value = 0xcbf29ce484222325ull;
    WCHAR path[MAX_PATH];
    BYTE buffer[4096];
    DWORD size, i;
    HANDLE file;
    BOOL ok;
    int source;

    for (source = 0; source < ARRAY_SIZE(sources); source++)
    {
        if (FAILED(StringCchPrintfW(path, ARRAY_SIZE(path), L"%s\\%s", source_directory, sources[source])))
            return FALSE;
        file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (file == INVALID_HANDLE_VALUE)
            return FALSE;
        while ((ok = ReadFile(file, buffer, sizeof(buffer), &size, NULL)) && size)
        {
            for (i = 0; i < size; i++)
                value = (value ^ buffer[i]) * 0x100000001b3ull;
        }
        CloseHandle(file);
        if (!ok)
            return FALSE;
    }

    *hash = value;
    return TRUE;
}

static BOOL create_directories(WCHAR *path)
{
    WCHAR *slash;

    for (slash = wcschr(path + 3, '\\'); slash; slash = wcschr(slash + 1, '\\'))
    {
        *slash = 0;
        CreateDirectoryW(path, NULL);
        *slash = '\\';
    }
    return CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

static void delete_build(const WCHAR *directory)
{
    WCHAR path[MAX_PATH];
    int i;

    for (i = 0; i < ARRAY_SIZE(contracts); i++)
    {
        if (SUCCEEDED(StringCchPrintfW(path, ARRAY_SIZE(path), L"%s\\%S.dll", directory, contracts[i].name)))
            DeleteFileW(path);
    }
    if (SUCCEEDED(StringCchPrintfW(path, ARRAY_SIZE(path), L"%s\\ecma.pub", directory)))
        DeleteFileW(path);
    RemoveDirectoryW(directory);
}

static BOOL write_key(const WCHAR *path)
{
    DWORD written;
    HANDLE file;
    BOOL ok;

    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = WriteFile(file, ecma_key, sizeof(ecma_key), &written, NULL) && written == sizeof(ecma_key);
    CloseHandle(file);
    return ok;
}

static BOOL run_compiler(const WCHAR *compiler, WCHAR *command_line)
{
    PROCESS_INFORMATION process;
    STARTUPINFOW startup;
    DWORD code = 1;

    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    if (!CreateProcessW(compiler, command_line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                        &startup, &process))
    {
        WARN("Failed to start %s, error %lu\n", debugstr_w(compiler), GetLastError());
        return FALSE;
    }

    if (WaitForSingleObject(process.hProcess, COMPILE_TIMEOUT) != WAIT_OBJECT_0)
        TerminateProcess(process.hProcess, 1);
    else if (!GetExitCodeProcess(process.hProcess, &code))
        code = 1;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code == 0;
}

static BOOL append(WCHAR **end, size_t *left, const WCHAR *format, ...)
{
    va_list arguments;
    HRESULT hr;

    va_start(arguments, format);
    hr = StringCchVPrintfExW(*end, *left, end, left, 0, format, arguments);
    va_end(arguments);
    return SUCCEEDED(hr);
}

static BOOL compile_contracts(const WCHAR *mono_path, const WCHAR *source_directory, const WCHAR *output)
{
    WCHAR compiler[MAX_PATH], key[MAX_PATH], command_line[4096], *end;
    size_t left;
    int i, j;

    if (FAILED(StringCchPrintfW(compiler, ARRAY_SIZE(compiler), L"%s\\lib\\mono\\4.5\\mcs.exe", mono_path)) ||
        FAILED(StringCchPrintfW(key, ARRAY_SIZE(key), L"%s\\ecma.pub", output)) || !write_key(key))
        return FALSE;

    for (i = 0; i < ARRAY_SIZE(contracts); i++)
    {
        end = command_line;
        left = ARRAY_SIZE(command_line);
        if (!append(&end, &left, L"\"%s\" -nologo -noconfig -target:library -optimize+ -out:\"%s\\%S.dll\"",
                    compiler, output, contracts[i].name))
            return FALSE;
        if (contracts[i].token[0] && !append(&end, &left, L" -delaysign+ -keyfile:\"%s\"", key))
            return FALSE;
        for (j = 0; j < ARRAY_SIZE(contracts[i].references) && contracts[i].references[j]; j++)
        {
            if (!append(&end, &left, L" -r:\"%s\\%s.dll\"", output, contracts[i].references[j]))
                return FALSE;
        }
        for (j = 0; j < ARRAY_SIZE(contracts[i].files) && contracts[i].files[j]; j++)
        {
            if (!append(&end, &left, L" \"%s\\%s\"", source_directory, contracts[i].files[j]))
                return FALSE;
        }
        if (!run_compiler(compiler, command_line))
        {
            WARN("Failed to compile %s\n", contracts[i].name);
            return FALSE;
        }
    }

    DeleteFileW(key);
    return TRUE;
}

static BOOL is_built(const WCHAR *directory)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(contracts); i++)
    {
        if (!file_exists(directory, L"", contracts[i].name))
            return FALSE;
    }
    return TRUE;
}

static BOOL get_contract_directory(const WCHAR *mono_path, WCHAR *directory, DWORD count)
{
    WCHAR system[MAX_PATH], source_directory[MAX_PATH], base[MAX_PATH], staging[MAX_PATH];
    ULONGLONG hash;
    UINT length;

    length = GetSystemWindowsDirectoryW(system, ARRAY_SIZE(system));
    if (!length || length >= ARRAY_SIZE(system) ||
        FAILED(StringCchCatW(system, ARRAY_SIZE(system), L"\\Microsoft.NET\\LiberNT")) ||
        FAILED(StringCchPrintfW(source_directory, ARRAY_SIZE(source_directory), L"%s\\Source", system)) ||
        !get_source_hash(source_directory, &hash))
        return FALSE;

    if (FAILED(StringCchPrintfW(directory, count, L"%s\\%016I64x", system, hash)))
        return FALSE;
    if (is_built(directory))
        return TRUE;

    if (is_administrator())
    {
        if (FAILED(StringCchCopyW(base, ARRAY_SIZE(base), system)))
            return FALSE;
    }
    else
    {
        if (FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, base)) ||
            FAILED(StringCchCatW(base, ARRAY_SIZE(base), L"\\LiberNT\\Contracts")) ||
            FAILED(StringCchPrintfW(directory, count, L"%s\\%016I64x", base, hash)))
            return FALSE;
        if (is_built(directory))
            return TRUE;
    }

    if (FAILED(StringCchPrintfW(staging, ARRAY_SIZE(staging), L"%s\\build-%lu-%lu",
                                base, GetCurrentProcessId(), GetCurrentThreadId())) ||
        !create_directories(staging))
        return FALSE;

    if (compile_contracts(mono_path, source_directory, staging) && !MoveFileW(staging, directory) &&
        !is_built(directory))
    {
        delete_build(directory);
        if (!MoveFileW(staging, directory))
            WARN("%s was not renamed, error %lu\n", debugstr_w(staging), GetLastError());
    }
    delete_build(staging);
    return is_built(directory);
}

BOOL libernt_find_contract(const char *name, const char *culture, const WCHAR *token,
                           WCHAR *const *private_path, char *const *assemblies_path,
                           WCHAR *path, DWORD count)
{
    WCHAR mono_path[MAX_PATH], directory[MAX_PATH];
    int i;

    assert(name != NULL);
    assert(path != NULL && count != 0);

    if (culture && culture[0])
        return FALSE;

    for (i = 0; i < ARRAY_SIZE(contracts); i++)
    {
        if (strcmp(name, contracts[i].name))
            continue;
        if (token && token[0] && _wcsicmp(token, contracts[i].token))
            return FALSE;
        if (application_has_copy(name, private_path, assemblies_path))
            return FALSE;
        if (!get_mono_path(mono_path, FALSE) ||
            file_exists(mono_path, L"lib\\mono\\4.5\\Facades\\", name) ||
            file_exists(mono_path, L"lib\\mono\\4.5\\", name))
            return FALSE;
        if (!get_contract_directory(mono_path, directory, ARRAY_SIZE(directory)) ||
            FAILED(StringCchPrintfW(path, count, L"%s\\%S.dll", directory, name)))
            return FALSE;
        return TRUE;
    }

    return FALSE;
}
