/*
 * Task Scheduler Service
 *
 * Copyright 2014 Dmitry Timoshkov
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>

#define COBJMACROS

#include "windef.h"
#include "initguid.h"
#include "objbase.h"
#include "xmllite.h"
#include "schrpc.h"
#include "taskexec.h"
#include "taskschd.h"
#include "wine/debug.h"

#include "schedsvc_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(schedsvc);

static const char bom_utf8[] = { 0xef,0xbb,0xbf };

struct task_info
{
    BOOL enabled;
};

HRESULT __cdecl SchRpcHighestVersion(DWORD *version)
{
    TRACE("%p\n", version);

    *version = MAKELONG(3, 1);
    return S_OK;
}

static WCHAR *get_full_name(const WCHAR *path, WCHAR **relative_path)
{
    static const WCHAR tasksW[] = { '\\','t','a','s','k','s','\\',0 };
    WCHAR *target;
    int len;

    len = GetSystemDirectoryW(NULL, 0);
    len += lstrlenW(tasksW) + lstrlenW(path);

    target = malloc(len * sizeof(WCHAR));
    if (target)
    {
        GetSystemDirectoryW(target, len);
        lstrcatW(target, tasksW);
        if (relative_path)
            *relative_path = target + lstrlenW(target) - 1;
        while (*path == '\\') path++;
        lstrcatW(target, path);
    }
    return target;
}

/*
 * Recursively create all directories in the path.
 */
static HRESULT create_directory(const WCHAR *path)
{
    HRESULT hr = S_OK;
    WCHAR *new_path;
    int len;

    new_path = malloc((lstrlenW(path) + 1) * sizeof(WCHAR));
    if (!new_path) return E_OUTOFMEMORY;

    lstrcpyW(new_path, path);

    len = lstrlenW(new_path);
    while (len && new_path[len - 1] == '\\')
    {
        new_path[len - 1] = 0;
        len--;
    }

    while (!CreateDirectoryW(new_path, NULL))
    {
        WCHAR *slash;
        DWORD last_error = GetLastError();

        if (last_error != ERROR_PATH_NOT_FOUND || !(slash = wcsrchr(new_path, '\\')))
        {
            hr = HRESULT_FROM_WIN32(last_error);
            break;
        }

        len = slash - new_path;
        new_path[len] = 0;
        hr = create_directory(new_path);
        if (hr != S_OK) break;
        new_path[len] = '\\';
    }

    free(new_path);
    return hr;
}

#ifdef __LIBERNT__
static HRESULT write_task_xml(HANDLE hfile, const WCHAR *xmlW)
{
    static const char comment[] = "<!-- Task definition created by Wine -->\n";
    HRESULT hr = S_OK;
    const char *body;
    DWORD size;
    char *xml;

    size = WideCharToMultiByte(CP_UTF8, 0, xmlW, -1, NULL, 0, NULL, NULL);
    if (!(xml = malloc(size))) return E_OUTOFMEMORY;
    WideCharToMultiByte(CP_UTF8, 0, xmlW, -1, xml, size, NULL, NULL);

    /* skip XML declaration with UTF-16 specifier */
    body = xml;
    if (!memcmp(xml, "<?xml", 5))
    {
        const char *p = strchr(xml, '>');
        if (p++)
        {
            while (isspace(*p)) p++;
            body = p;
        }
    }

    if (!WriteFile(hfile, bom_utf8, sizeof(bom_utf8), &size, NULL) ||
        !WriteFile(hfile, comment, strlen(comment), &size, NULL) ||
        !WriteFile(hfile, body, strlen(body), &size, NULL))
        hr = HRESULT_FROM_WIN32(GetLastError());

    free(xml);
    return hr;
}

#endif
static HRESULT write_xml_utf8(const WCHAR *name, DWORD disposition, const WCHAR *xmlW)
{
    HANDLE hfile;
#ifndef __LIBERNT__
    static const char comment[] = "<!-- Task definition created by Wine -->\n";
    DWORD size;
    char *xml;
#endif
    HRESULT hr = S_OK;

    hfile = CreateFileW(name, GENERIC_WRITE, 0, NULL, disposition, 0, 0);
    if (hfile == INVALID_HANDLE_VALUE)
    {
        if (GetLastError() == ERROR_FILE_EXISTS)
            return HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);

        return HRESULT_FROM_WIN32(GetLastError());
    }

#ifdef __LIBERNT__
    hr = write_task_xml(hfile, xmlW);
    CloseHandle(hfile);
    return hr;
#else
    size = WideCharToMultiByte(CP_UTF8, 0, xmlW, -1, NULL, 0, NULL, NULL);
    xml = malloc(size);
    if (!xml)
    {
        CloseHandle(hfile);
        return E_OUTOFMEMORY;
    }
    WideCharToMultiByte(CP_UTF8, 0, xmlW, -1, xml, size, NULL, NULL);

    if (!WriteFile(hfile, bom_utf8, sizeof(bom_utf8), &size, NULL))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto failed;
    }
    if (!WriteFile(hfile, comment, strlen(comment), &size, NULL))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto failed;
    }

    /* skip XML declaration with UTF-16 specifier */
    if (!memcmp(xml, "<?xml", 5))
    {
        const char *p = strchr(xml, '>');
        if (p++) while (isspace(*p)) p++;
        else p = xml;
        if (!WriteFile(hfile, p, strlen(p), &size, NULL))
            hr = HRESULT_FROM_WIN32(GetLastError());
    }
    else
    {
        if (!WriteFile(hfile, xml, strlen(xml), &size, NULL))
            hr = HRESULT_FROM_WIN32(GetLastError());
    }

failed:
    free(xml);
    CloseHandle(hfile);
    return hr;
#endif
}

HRESULT __cdecl SchRpcRegisterTask(const WCHAR *path, const WCHAR *xml, DWORD flags, const WCHAR *sddl,
                                   DWORD task_logon_type, DWORD n_creds, const TASK_USER_CRED *creds,
                                   WCHAR **actual_path, TASK_XML_ERROR_INFO **xml_error_info)
{
    WCHAR *full_name, *relative_path;
    DWORD disposition;
    HRESULT hr;
#ifdef __LIBERNT__
    TASK_CALLER caller;
    HANDLE file;
#endif

    TRACE("%s,%s,%#lx,%s,%lu,%lu,%p,%p,%p\n", debugstr_w(path), debugstr_w(xml), flags,
          debugstr_w(sddl), task_logon_type, n_creds, creds, actual_path, xml_error_info);

    *actual_path = NULL;
    *xml_error_info = NULL;

    /* FIXME: assume that validation is performed on the client side */
    if (flags & TASK_VALIDATE_ONLY) return S_OK;

#ifdef __LIBERNT__
    if (path && !TaskAccessIsPlainPath(path)) return E_INVALIDARG;
    hr = TaskAccessGetCaller(&caller);
    if (SUCCEEDED(hr)) hr = TaskExecCheckCaller(xml, &caller);
    if (FAILED(hr))
    {
        TaskAccessFreeCaller(&caller);
        return hr;
    }
#endif

    if (path)
    {
        full_name = get_full_name(path, &relative_path);
#ifdef __LIBERNT__
        if (!full_name)
        {
            TaskAccessFreeCaller(&caller);
            return E_OUTOFMEMORY;
        }
#else
        if (!full_name) return E_OUTOFMEMORY;
#endif

        if (wcschr(path, '\\') || wcschr(path, '/'))
        {
            WCHAR *p = wcsrchr(full_name, '/');
            if (!p) p = wcsrchr(full_name, '\\');
            *p = 0;
            hr = create_directory(full_name);
            if (hr != S_OK && hr != HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
            {
                free(full_name);
#ifdef __LIBERNT__
                TaskAccessFreeCaller(&caller);
#endif
                return hr;
            }
            *p = '\\';
        }
    }
    else
    {
        IID iid;
        WCHAR uuid_str[39];

        UuidCreate(&iid);
        StringFromGUID2(&iid, uuid_str, 39);

        full_name = get_full_name(uuid_str, &relative_path);
#ifdef __LIBERNT__
        if (!full_name)
        {
            TaskAccessFreeCaller(&caller);
            return E_OUTOFMEMORY;
        }
#else
        if (!full_name) return E_OUTOFMEMORY;
#endif
        /* skip leading '\' */
        relative_path++;
    }

    switch (flags & (TASK_CREATE | TASK_UPDATE))
    {
    default:
    case TASK_CREATE:
        disposition = CREATE_NEW;
        break;

    case TASK_UPDATE:
        disposition = OPEN_EXISTING;
        break;

    case (TASK_CREATE | TASK_UPDATE):
        disposition = OPEN_ALWAYS;
        break;
    }

#ifdef __LIBERNT__
    hr = disposition == OPEN_EXISTING ? HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)
                                      : TaskAccessCreateFile(full_name, &file);
    if (hr == S_OK)
    {
        hr = write_task_xml(file, xml);
        if (hr == S_OK) hr = TaskAccessGrantHandle(&caller, file);
        CloseHandle(file);
    }
    else if (hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) && disposition != CREATE_NEW)
    {
        hr = TaskAccessOpenFile(&caller, full_name, DELETE, &file);
        if (hr == S_OK)
        {
            hr = write_task_xml(file, xml);
            CloseHandle(file);
        }
    }
    TaskAccessFreeCaller(&caller);
#else
    hr = write_xml_utf8(full_name, disposition, xml);
#endif
    if (hr == S_OK)
    {
        *actual_path = wcsdup(relative_path);
        schedsvc_auto_start();
    }

    free(full_name);
    return hr;
}

static int detect_encoding(const void *buffer, DWORD size)
{
    if (size >= sizeof(bom_utf8) && !memcmp(buffer, bom_utf8, sizeof(bom_utf8)))
        return CP_UTF8;
    else
    {
        int flags = IS_TEXT_UNICODE_SIGNATURE |
                    IS_TEXT_UNICODE_REVERSE_SIGNATURE |
                    IS_TEXT_UNICODE_ODD_LENGTH;
        IsTextUnicode(buffer, size, &flags);
        if (flags & IS_TEXT_UNICODE_SIGNATURE)
            return -1;
        if (flags & IS_TEXT_UNICODE_REVERSE_SIGNATURE)
            return -2;
        return CP_ACP;
    }
}

#ifdef __LIBERNT__
static HRESULT get_lookup_error(void)
{
    DWORD error = GetLastError();

    return HRESULT_FROM_WIN32(error == ERROR_PATH_NOT_FOUND ? ERROR_FILE_NOT_FOUND : error);
}
#else
#define get_lookup_error() HRESULT_FROM_WIN32(GetLastError())
#endif

static HRESULT read_xml(const WCHAR *name, WCHAR **xml)
{
    char *src, *buff;
    HANDLE hfile;
    DWORD size, attrs;
    HRESULT hr = S_OK;
    int cp;

    attrs = GetFileAttributesW(name);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return get_lookup_error();
    if (attrs & FILE_ATTRIBUTE_DIRECTORY)
#ifdef __LIBERNT__
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
#else
        return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
#endif

    hfile = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, 0);
    if (hfile == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());

    size = GetFileSize(hfile, NULL);
    buff = src = malloc(size + 2);
    if (!src)
    {
        CloseHandle(hfile);
        return E_OUTOFMEMORY;
    }

    src[size] = 0;
    src[size + 1] = 0;

    ReadFile(hfile, src, size, &size, NULL);
    CloseHandle(hfile);

    cp = detect_encoding(src, size);
    if (cp < 0)
    {
        *xml = (WCHAR *)src;
        return S_OK;
    }

    if (cp == CP_UTF8 && size >= sizeof(bom_utf8) && !memcmp(src, bom_utf8, sizeof(bom_utf8)))
        src += sizeof(bom_utf8);

    size = MultiByteToWideChar(cp, 0, src, -1, NULL, 0);
    *xml = malloc(size * sizeof(WCHAR));
    if (*xml)
        MultiByteToWideChar(cp, 0, src, -1, *xml, size);
    else
        hr = E_OUTOFMEMORY;
    free(buff);

    return hr;
}

static HRESULT read_text_value(IXmlReader *reader, WCHAR **value)
{
    HRESULT hr;
    XmlNodeType type;

    while (IXmlReader_Read(reader, &type) == S_OK)
    {
        switch (type)
        {
            case XmlNodeType_Text:
                if (FAILED(hr = IXmlReader_GetValue(reader, (const WCHAR **)value, NULL)))
                    return hr;
                TRACE("%s\n", debugstr_w(*value));
                return S_OK;

            case XmlNodeType_Whitespace:
            case XmlNodeType_Comment:
                break;

            default:
                FIXME("unexpected node type %d\n", type);
                return E_FAIL;
        }
    }

    return E_FAIL;
}

static HRESULT read_variantbool_value(IXmlReader *reader, VARIANT_BOOL *vbool)
{
    WCHAR *value;
    HRESULT hr;

    *vbool = VARIANT_FALSE;

    if (FAILED(hr = read_text_value(reader, &value)))
        return hr;

    if (!wcscmp(value, L"true"))
    {
        *vbool = VARIANT_TRUE;
    }
    else if (wcscmp(value, L"false"))
    {
        WARN("unexpected bool value %s\n", debugstr_w(value));
        return SCHED_E_INVALIDVALUE;
    }

    return S_OK;
}

static HRESULT read_task_settings(IXmlReader *reader, struct task_info *info)
{
    VARIANT_BOOL bool_val;
    const WCHAR *name;
    XmlNodeType type;
    HRESULT hr;

    if (IXmlReader_IsEmptyElement(reader))
    {
        TRACE("Settings is empty.\n");
        return S_OK;
    }

    while (IXmlReader_Read(reader, &type) == S_OK)
    {
        switch (type)
        {
            case XmlNodeType_EndElement:
                hr = IXmlReader_GetLocalName(reader, &name, NULL);
                if (hr != S_OK) return hr;

                TRACE("/%s\n", debugstr_w(name));

                if (!wcscmp(name, L"Settings"))
                    return S_OK;

                break;

            case XmlNodeType_Element:
                hr = IXmlReader_GetLocalName(reader, &name, NULL);
                if (hr != S_OK) return hr;

                TRACE("Element: %s\n", debugstr_w(name));

                if (!wcscmp(name, L"Enabled"))
                {
                    if (FAILED(hr = read_variantbool_value(reader, &bool_val)))
                        return hr;
                    info->enabled = !!bool_val;
                }
                break;
            default:
                break;
        }
    }

    WARN("Settings was not terminated\n");
    return SCHED_E_MALFORMEDXML;
}

static HRESULT read_task_info(IXmlReader *reader, struct task_info *info)
{
    const WCHAR *name;
    XmlNodeType type;
    HRESULT hr;

    if (IXmlReader_IsEmptyElement(reader))
    {
        TRACE("Task is empty\n");
        return S_OK;
    }
    while (IXmlReader_Read(reader, &type) == S_OK)
    {
        switch (type)
        {
            case XmlNodeType_EndElement:
                if (FAILED(hr = IXmlReader_GetLocalName(reader, &name, NULL)))
                    return hr;

                if (!wcscmp(name, L"Task"))
                    return S_OK;
                break;

            case XmlNodeType_Element:
                if (FAILED(hr = IXmlReader_GetLocalName(reader, &name, NULL)))
                    return hr;

                TRACE("Element: %s\n", debugstr_w(name));

                if (!wcscmp(name, L"Settings"))
                {
                    if (FAILED(hr = read_task_settings(reader, info)))
                        return hr;
                }
                break;

            default:
                break;
        }
    }

    WARN("Task was not terminated\n");
    return SCHED_E_MALFORMEDXML;

}

static HRESULT read_task_info_from_xml(const WCHAR *xml, struct task_info *info)
{
    IXmlReader *reader;
    const WCHAR *name;
    XmlNodeType type;
    IStream *stream;
    HGLOBAL hmem;
    HRESULT hr;
    void *buf;

    memset(info, 0, sizeof(*info));

    if (!(hmem = GlobalAlloc(0, wcslen(xml) * sizeof(WCHAR))))
        return E_OUTOFMEMORY;

    buf = GlobalLock(hmem);
    memcpy(buf, xml, lstrlenW(xml) * sizeof(WCHAR));
    GlobalUnlock(hmem);

    if (FAILED(hr = CreateStreamOnHGlobal(hmem, TRUE, &stream)))
    {
        GlobalFree(hmem);
        return hr;
    }

    if (FAILED(hr = CreateXmlReader(&IID_IXmlReader, (void **)&reader, NULL)))
    {
        IStream_Release(stream);
        return hr;
    }

    if (FAILED(hr = IXmlReader_SetInput(reader, (IUnknown *)stream)))
        goto done;

    while (IXmlReader_Read(reader, &type) == S_OK)
    {
        if (type != XmlNodeType_Element) continue;
        if (FAILED(hr = IXmlReader_GetLocalName(reader, &name, NULL)))
            goto done;

        TRACE("Element: %s\n", debugstr_w(name));
        if (wcscmp(name, L"Task"))
            continue;

        hr = read_task_info(reader, info);
        break;
    }

done:
    IXmlReader_Release(reader);
    IStream_Release(stream);
    if (FAILED(hr))
    {
        WARN("Failed parsing xml, hr %#lx.\n", hr);
        return SCHED_E_MALFORMEDXML;
    }
    return S_OK;
}

HRESULT __cdecl SchRpcRetrieveTask(const WCHAR *path, const WCHAR *languages, ULONG *n_languages, WCHAR **xml)
{
    WCHAR *full_name;
    HRESULT hr;

    TRACE("%s,%s,%p,%p\n", debugstr_w(path), debugstr_w(languages), n_languages, xml);

    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;

#ifdef __LIBERNT__
    hr = TaskAccessCheckPath(path, full_name, GENERIC_READ);
    if (hr == S_OK) hr = read_xml(full_name, xml);
#else
    hr = read_xml(full_name, xml);
#endif
    if (hr != S_OK) *xml = NULL;

    free(full_name);
    return hr;
}

HRESULT __cdecl SchRpcCreateFolder(const WCHAR *path, const WCHAR *sddl, DWORD flags)
{
    WCHAR *full_name;
    HRESULT hr;

    TRACE("%s,%s,%#lx\n", debugstr_w(path), debugstr_w(sddl), flags);

    if (flags) return E_INVALIDARG;
#ifdef __LIBERNT__
    if (!TaskAccessIsPlainPath(path)) return E_INVALIDARG;
#endif

    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;

    hr = create_directory(full_name);
#ifdef __LIBERNT__
    if (hr == S_OK)
    {
        TASK_CALLER caller;

        hr = TaskAccessGetCaller(&caller);
        if (SUCCEEDED(hr)) hr = TaskAccessGrantFile(&caller, full_name);
        TaskAccessFreeCaller(&caller);
    }
#endif

    free(full_name);
    return hr;
}

HRESULT __cdecl SchRpcSetSecurity(const WCHAR *path, const WCHAR *sddl, DWORD flags)
{
    FIXME("%s,%s,%#lx: stub\n", debugstr_w(path), debugstr_w(sddl), flags);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcGetSecurity(const WCHAR *path, DWORD flags, WCHAR **sddl)
{
    FIXME("%s,%#lx,%p: stub\n", debugstr_w(path), flags, sddl);
    return E_NOTIMPL;
}

static void free_list(TASK_NAMES list, LONG count)
{
    LONG i;

    for (i = 0; i < count; i++)
        free(list[i]);

    free(list);
}

static inline BOOL is_directory(const WIN32_FIND_DATAW *data)
{
    if (data->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
    {
        if (data->cFileName[0] == '.')
        {
            if (!data->cFileName[1] || (data->cFileName[1] == '.' && !data->cFileName[2]))
                return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

static inline BOOL is_file(const WIN32_FIND_DATAW *data)
{
    return !(data->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
}

HRESULT __cdecl SchRpcEnumFolders(const WCHAR *path, DWORD flags, DWORD *start_index, DWORD n_requested,
                                  DWORD *n_names, TASK_NAMES *names)
{
    static const WCHAR allW[] = {'\\','*',0};
    HRESULT hr = S_OK;
    WCHAR *full_name;
    WCHAR pathW[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE handle;
    DWORD allocated, count, index;
    TASK_NAMES list;

    TRACE("%s,%#lx,%lu,%lu,%p,%p\n", debugstr_w(path), flags, *start_index, n_requested, n_names, names);

    *n_names = 0;
    *names = NULL;

    if (flags & ~TASK_ENUM_HIDDEN) return E_INVALIDARG;
#ifdef __LIBERNT__
    if (!TaskAccessIsPlainPath(path)) return E_INVALIDARG;
#endif

    if (!n_requested) n_requested = ~0u;

    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;

    if (lstrlenW(full_name) + 2 > MAX_PATH)
    {
        free(full_name);
        return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    }

    lstrcpyW(pathW, full_name);
    lstrcatW(pathW, allW);

    free(full_name);

    allocated = 64;
    list = malloc(allocated * sizeof(list[0]));
    if (!list) return E_OUTOFMEMORY;

    index = count = 0;

    handle = FindFirstFileW(pathW, &data);
    if (handle == INVALID_HANDLE_VALUE)
    {
        free(list);
        if (GetLastError() == ERROR_PATH_NOT_FOUND)
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        return HRESULT_FROM_WIN32(GetLastError());
    }

    do
    {
        if (is_directory(&data) && index++ >= *start_index)
        {
            if (count >= allocated)
            {
                TASK_NAMES new_list;
                allocated *= 2;
                new_list = realloc(list, allocated * sizeof(list[0]));
                if (!new_list)
                {
                    hr = E_OUTOFMEMORY;
                    break;
                }
                list = new_list;
            }

            TRACE("adding %s\n", debugstr_w(data.cFileName));

            list[count] = wcsdup(data.cFileName);
            if (!list[count])
            {
                hr = E_OUTOFMEMORY;
                break;
            }

            count++;

            if (count >= n_requested)
            {
                hr = S_FALSE;
                break;
            }
        }
    } while (FindNextFileW(handle, &data));

    FindClose(handle);

    if (FAILED(hr))
    {
        free_list(list, count);
        return hr;
    }

    *n_names = count;

    if (count)
    {
        *names = list;
        *start_index = index;
        return hr;
    }

    free(list);
    *names = NULL;
    return *start_index ? S_FALSE : S_OK;
}

HRESULT __cdecl SchRpcEnumTasks(const WCHAR *path, DWORD flags, DWORD *start_index, DWORD n_requested,
                                DWORD *n_names, TASK_NAMES *names)
{
    static const WCHAR allW[] = {'\\','*',0};
    HRESULT hr = S_OK;
    WCHAR *full_name;
    WCHAR pathW[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE handle;
    DWORD allocated, count, index;
    TASK_NAMES list;

    TRACE("%s,%#lx,%lu,%lu,%p,%p\n", debugstr_w(path), flags, *start_index, n_requested, n_names, names);

    *n_names = 0;
    *names = NULL;

    if (flags & ~TASK_ENUM_HIDDEN) return E_INVALIDARG;
#ifdef __LIBERNT__
    if (!TaskAccessIsPlainPath(path)) return E_INVALIDARG;
#endif

    if (!n_requested) n_requested = ~0u;

    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;

    if (lstrlenW(full_name) + 2 > MAX_PATH)
    {
        free(full_name);
        return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    }

    lstrcpyW(pathW, full_name);
    lstrcatW(pathW, allW);

    free(full_name);

    allocated = 64;
    list = malloc(allocated * sizeof(list[0]));
    if (!list) return E_OUTOFMEMORY;

    index = count = 0;

    handle = FindFirstFileW(pathW, &data);
    if (handle == INVALID_HANDLE_VALUE)
    {
        free(list);
        if (GetLastError() == ERROR_PATH_NOT_FOUND)
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        return HRESULT_FROM_WIN32(GetLastError());
    }

    do
    {
        if (is_file(&data) && index++ >= *start_index)
        {
            if (count >= allocated)
            {
                TASK_NAMES new_list;
                allocated *= 2;
                new_list = realloc(list, allocated * sizeof(list[0]));
                if (!new_list)
                {
                    hr = E_OUTOFMEMORY;
                    break;
                }
                list = new_list;
            }

            TRACE("adding %s\n", debugstr_w(data.cFileName));

            list[count] = wcsdup(data.cFileName);
            if (!list[count])
            {
                hr = E_OUTOFMEMORY;
                break;
            }

            count++;

            if (count >= n_requested)
            {
                hr = S_FALSE;
                break;
            }
        }
    } while (FindNextFileW(handle, &data));

    FindClose(handle);

    if (FAILED(hr))
    {
        free_list(list, count);
        return hr;
    }

    *n_names = count;

    if (count)
    {
        *names = list;
        *start_index = index;
        return hr;
    }

    free(list);
    *names = NULL;
    return *start_index ? S_FALSE : S_OK;
}

HRESULT __cdecl SchRpcEnumInstances(const WCHAR *path, DWORD flags, DWORD *n_guids, GUID **guids)
{
    FIXME("%s,%#lx,%p,%p: stub\n", debugstr_w(path), flags, n_guids, guids);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcGetInstanceInfo(GUID guid, WCHAR **path, DWORD *task_state, WCHAR **action,
                                      WCHAR **info, DWORD *n_instances, GUID **instances, DWORD *pid)
{
    FIXME("%s,%p,%p,%p,%p,%p,%p,%p: stub\n", wine_dbgstr_guid(&guid), path, task_state, action,
          info, n_instances, instances, pid);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcStopInstance(GUID guid, DWORD flags)
{
    FIXME("%s,%#lx: stub\n", wine_dbgstr_guid(&guid), flags);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcStop(const WCHAR *path, DWORD flags)
{
    FIXME("%s,%#lx: stub\n", debugstr_w(path), flags);
    return E_NOTIMPL;
}

static void run_logon_tasks_in(const WCHAR *folder, DWORD session_id, UINT depth)
{
    WIN32_FIND_DATAW data;
    WCHAR *pattern, *name, *xml;
    SIZE_T length = lstrlenW(folder);
    HANDLE find;

    if (depth > 16) return;
    pattern = malloc((length + 3) * sizeof(WCHAR));
    if (!pattern) return;
    lstrcpyW(pattern, folder);
    lstrcatW(pattern, L"\\*");
    find = FindFirstFileW(pattern, &data);
    free(pattern);
    if (find == INVALID_HANDLE_VALUE) return;
    do
    {
        if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
        name = malloc((length + lstrlenW(data.cFileName) + 2) * sizeof(WCHAR));
        if (!name) continue;
        lstrcpyW(name, folder);
        lstrcatW(name, L"\\");
        lstrcatW(name, data.cFileName);
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            run_logon_tasks_in(name, session_id, depth + 1);
        else if (read_xml(name, &xml) == S_OK)
        {
            HRESULT hr = TaskExecLogon(xml, session_id);
            if (hr == S_OK) TRACE("logon task %s started in session %lu\n", debugstr_w(name), session_id);
            else if (FAILED(hr)) WARN("logon task %s failed, hr %#lx\n", debugstr_w(name), hr);
            free(xml);
        }
        free(name);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

void schedsvc_run_logon_tasks(DWORD session_id)
{
    WCHAR *root = get_full_name(L"", NULL);
    SIZE_T length;

    if (!root) return;
    length = lstrlenW(root);
    if (length && root[length - 1] == '\\') root[length - 1] = 0;
    run_logon_tasks_in(root, session_id, 0);
    free(root);
}

HRESULT __cdecl SchRpcRun(const WCHAR *path, DWORD n_args, const WCHAR **args, DWORD flags,
                          DWORD session_id, const WCHAR *user, GUID *guid)
{
    WCHAR *full_name, *xml = NULL;
    HRESULT hr;
#ifdef __LIBERNT__
    TASK_CALLER caller;
#endif

    TRACE("%s,%lu,%p,%#lx,%#lx,%s,%p\n", debugstr_w(path), n_args, args, flags,
          session_id, debugstr_w(user), guid);

    /* TODO: run as the account named by user (TASK_RUN_AS_SELF, TASK_RUN_USER_SID) */
    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;
#ifdef __LIBERNT__
    if (!TaskAccessIsPlainPath(path))
    {
        free(full_name);
        return E_INVALIDARG;
    }
    hr = TaskAccessGetCaller(&caller);
    if (hr == S_OK) hr = TaskAccessCheckFile(&caller, full_name, DELETE);
    if (hr == S_OK) hr = TaskExecCheckSession(&caller, &flags, &session_id);
    if (hr == S_OK) hr = read_xml(full_name, &xml);
    if (hr == S_OK) hr = TaskExecCheckCaller(xml, &caller);
    TaskAccessFreeCaller(&caller);
    free(full_name);
    if (hr != S_OK)
    {
        free(xml);
        return hr;
    }
#else
    hr = read_xml(full_name, &xml);
    free(full_name);
    if (hr != S_OK) return hr;
#endif
    hr = TaskExecRun(xml, n_args, args, flags, session_id, guid);
    free(xml);
    return hr;
}

HRESULT __cdecl SchRpcDelete(const WCHAR *path, DWORD flags)
{
    WCHAR *full_name;
    HRESULT hr = S_OK;

    TRACE("%s,%#lx\n", debugstr_w(path), flags);

    if (flags) return E_INVALIDARG;

    while (*path == '\\' || *path == '/') path++;
    if (!*path) return E_ACCESSDENIED;

    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;

#ifdef __LIBERNT__
    hr = TaskAccessCheckPath(path, full_name, DELETE);
    if (hr != S_OK)
    {
        free(full_name);
        return hr;
    }
#endif

    if (!RemoveDirectoryW(full_name))
    {
        hr = get_lookup_error();
        if (hr == HRESULT_FROM_WIN32(ERROR_DIRECTORY))
            hr = DeleteFileW(full_name) ? S_OK : get_lookup_error();
    }

    free(full_name);
    return hr;
}

HRESULT __cdecl SchRpcRename(const WCHAR *path, const WCHAR *name, DWORD flags)
{
    FIXME("%s,%s,%#lx: stub\n", debugstr_w(path), debugstr_w(name), flags);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcScheduledRuntimes(const WCHAR *path, SYSTEMTIME *start, SYSTEMTIME *end, DWORD flags,
                                        DWORD n_requested, DWORD *n_runtimes, SYSTEMTIME **runtimes)
{
    FIXME("%s,%p,%p,%#lx,%lu,%p,%p: stub\n", debugstr_w(path), start, end, flags,
          n_requested, n_runtimes, runtimes);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcGetLastRunInfo(const WCHAR *path, SYSTEMTIME *last_runtime, DWORD *last_return_code)
{
    FIXME("%s,%p,%p: stub\n", debugstr_w(path), last_runtime, last_return_code);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcGetTaskInfo(const WCHAR *path, DWORD flags, DWORD *enabled, DWORD *task_state)
{
    WCHAR *full_name, *xml;
    struct task_info info;
    HRESULT hr;

    FIXME("%s,%#lx,%p,%p: stub\n", debugstr_w(path), flags, enabled, task_state);

    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;

#ifdef __LIBERNT__
    hr = TaskAccessCheckPath(path, full_name, GENERIC_READ);
    if (hr == S_OK) hr = read_xml(full_name, &xml);
#else
    hr = read_xml(full_name, &xml);
#endif
    free(full_name);
    if (hr != S_OK) return hr;
    hr = read_task_info_from_xml(xml, &info);
    free(xml);
    if (FAILED(hr)) return hr;

    *enabled = info.enabled;
    if (flags & SCH_FLAG_STATE)
        *task_state = *enabled ? TASK_STATE_READY : TASK_STATE_DISABLED;
    else
        *task_state = TASK_STATE_UNKNOWN;
    return S_OK;
}

HRESULT __cdecl SchRpcGetNumberOfMissedRuns(const WCHAR *path, DWORD *runs)
{
    FIXME("%s,%p: stub\n", debugstr_w(path), runs);
    return E_NOTIMPL;
}

HRESULT __cdecl SchRpcEnableTask(const WCHAR *path, DWORD enabled)
{
#ifdef __LIBERNT__
    const WCHAR *value = enabled ? L"true" : L"false";
    WCHAR *full_name, *xml, *body, *settings, *settings_end, *open, *close, *new_xml, *p;
    const WCHAR *prefix_end, *suffix, *before = L"", *after = L"";
    HRESULT hr;
    size_t len;

    TRACE("%s,%lu\n", debugstr_w(path), enabled);

    full_name = get_full_name(path, NULL);
    if (!full_name) return E_OUTOFMEMORY;

    hr = TaskAccessCheckPath(path, full_name, DELETE);
    if (hr == S_OK) hr = read_xml(full_name, &xml);
    if (hr != S_OK)
    {
        free(full_name);
        return hr;
    }

    body = xml;
    while (iswspace(*body)) body++;
    if (!wcsncmp(body, L"<!--", 4) && (p = wcsstr(body, L"-->")))
    {
        body = p + 3;
        while (iswspace(*body)) body++;
    }

    settings = wcsstr(body, L"<Settings");
    while (settings && settings[9] != '>' && !iswspace(settings[9]))
        settings = wcsstr(settings + 9, L"<Settings");
    settings_end = settings ? wcsstr(settings, L"</Settings>") : NULL;
    open = settings ? wcsstr(settings, L"<Enabled>") : NULL;
    if (open && settings_end && open > settings_end) open = NULL;
    close = open ? wcsstr(open, L"</Enabled>") : NULL;

    if (open && close)
    {
        prefix_end = open + 9;
        suffix = close;
    }
    else if (settings && settings_end && (p = wcschr(settings, '>')) && p < settings_end)
    {
        prefix_end = suffix = p + 1;
        before = L"<Enabled>";
        after = L"</Enabled>";
    }
    else if (enabled)
    {
        free(xml);
        free(full_name);
        return S_OK;
    }
    else
    {
        if (!(p = wcsstr(body, L"<Actions")) && !(p = wcsstr(body, L"</Task>")))
        {
            free(xml);
            free(full_name);
            return SCHED_E_MALFORMEDXML;
        }
        prefix_end = suffix = p;
        before = L"<Settings><Enabled>";
        after = L"</Enabled></Settings>";
    }

    len = (prefix_end - body) + wcslen(before) + wcslen(value) + wcslen(after) + wcslen(suffix) + 1;
    if (!(new_xml = malloc(len * sizeof(WCHAR))))
    {
        free(xml);
        free(full_name);
        return E_OUTOFMEMORY;
    }
    memcpy(new_xml, body, (prefix_end - body) * sizeof(WCHAR));
    new_xml[prefix_end - body] = 0;
    wcscat(new_xml, before);
    wcscat(new_xml, value);
    wcscat(new_xml, after);
    wcscat(new_xml, suffix);

    hr = write_xml_utf8(full_name, CREATE_ALWAYS, new_xml);

    free(new_xml);
    free(xml);
    free(full_name);
    return hr;
#else
    FIXME("%s,%lu: stub\n", debugstr_w(path), enabled);
    return E_NOTIMPL;
#endif
}
