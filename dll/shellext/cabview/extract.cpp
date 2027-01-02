/*
 * PROJECT:     ReactOS CabView Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FDI API wrapper
 * COPYRIGHT:   Copyright 2024 Whindmar Saksit <whindsaks@proton.me>
 */

#include "precomp.h"
#include "cabview.h"
#include "util.h"
#include <fcntl.h>

#define CABINET_DIRECTORY_ALIAS "*"
#define CABINET_ALIAS "\\*"

struct CABINETPATHSLOT
{
    const DWORD index = TlsAlloc();
    ~CABINETPATHSLOT() { TlsFree(index); }
};
static CABINETPATHSLOT g_CabinetPath;

struct EXTRACTCABINETINTERNALDATA
{
    LPCWSTR destination;
    EXTRACTCALLBACK callback;
    LPVOID cookie;
};

static LPWSTR BuildPath(LPCWSTR Dir, LPCSTR File, UINT Attr)
{
    UINT cp = Attr & _A_NAME_IS_UTF ? CP_UTF8 : CP_ACP;
    UINT cchfile = MultiByteToWideChar(cp, 0, File, -1, 0, 0);
    SIZE_T lendir = lstrlenW(Dir), cch = lendir + 1 + cchfile;
    LPWSTR path = (LPWSTR)SHAlloc(cch * sizeof(*path));
    if (path)
    {
        lstrcpyW(path, Dir);
        if (lendir && !IsPathSep(path[lendir - 1]))
            path[lendir++] = '\\';

        LPWSTR dst = &path[lendir];
        MultiByteToWideChar(cp, 0, File + IsPathSep(*File), -1, dst, cchfile);
        for (SIZE_T i = 0; dst[i]; ++i)
        {
            if (dst[i] == L':' && lendir) // Don't allow absolute paths
                dst[i] = L'_';
            if (dst[i] == L'/') // Normalize
                dst[i] = L'\\';
        }
    }
    return path;
}

static BOOL HasParentComponent(LPCWSTR Path)
{
    for (SIZE_T i = 0; Path[i]; ++i)
    {
        if ((!i || IsPathSep(Path[i - 1])) && Path[i] == L'.' && Path[i + 1] == L'.' &&
            (!Path[i + 2] || IsPathSep(Path[i + 2])))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static HRESULT HResultFrom(const ERF &erf)
{
    switch (erf.fError ? erf.erfOper : FDIERROR_NONE)
    {
        case FDIERROR_NONE:
            return erf.fError ? HRESULT_FROM_WIN32(erf.erfType) : S_OK;
        case FDIERROR_CABINET_NOT_FOUND:
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        case FDIERROR_ALLOC_FAIL:
            return E_OUTOFMEMORY;
        case FDIERROR_USER_ABORT:
            return S_FALSE;
        default:
            return erf.erfType ? HRESULT_FROM_WIN32(erf.erfType) : E_FAIL;
    }
}

FNFREE(CabMemFree)
{
    SHFree(pv);
}

FNALLOC(CabMemAlloc)
{
    return SHAlloc(cb);
}

FNCLOSE(CabClose)
{
    return CloseHandle((HANDLE)hf) ? 0 : -1;
}

static INT_PTR CabOpenEx(LPCWSTR path, UINT access, UINT share, UINT disp, UINT attr)
{
    return (INT_PTR)CreateFileW(path, access, share, NULL, disp, attr, NULL);
}

FNOPEN(CabOpen)
{
    UINT disp = (oflag & _O_CREAT) ? CREATE_ALWAYS : OPEN_EXISTING;
    UINT access = GENERIC_READ;
    if (oflag & _O_RDWR)
        access = GENERIC_READ | GENERIC_WRITE;
    else if (oflag & _O_WRONLY)
        access = GENERIC_WRITE;
    UNREFERENCED_PARAMETER(pmode);
    WCHAR buf[MAX_PATH * 2];
    LPCWSTR cab = (LPCWSTR)TlsGetValue(g_CabinetPath.index), path = cab;
    if (strcmp(pszFile, CABINET_DIRECTORY_ALIAS CABINET_ALIAS))
    {
        const SIZE_T skip = strlen(CABINET_DIRECTORY_ALIAS "\\");
        SIZE_T cchdir = 0;
        for (SIZE_T i = 0; cab[i]; ++i)
        {
            if (IsPathSep(cab[i]))
                cchdir = i + 1;
        }
        if (strncmp(pszFile, CABINET_DIRECTORY_ALIAS "\\", skip) || cchdir >= _countof(buf) ||
            !MultiByteToWideChar(CP_UTF8, 0, pszFile + skip, -1, buf + cchdir, (int)(_countof(buf) - cchdir)))
        {
            return -1;
        }
        CopyMemory(buf, cab, cchdir * sizeof(*buf));
        path = buf;
    }
    return CabOpenEx(path, access, FILE_SHARE_READ, disp, FILE_ATTRIBUTE_NORMAL);
}

FNREAD(CabRead)
{
    DWORD dwBytesRead;
    return ReadFile((HANDLE)hf, pv, cb, &dwBytesRead, NULL) ? dwBytesRead : -1;
}

FNWRITE(CabWrite)
{
    DWORD dwBytesWritten;
    return WriteFile((HANDLE)hf, pv, cb, &dwBytesWritten, NULL) ? dwBytesWritten : -1;
}

FNSEEK(CabSeek)
{
    return SetFilePointer((HANDLE)hf, dist, NULL, seektype);
}

static HRESULT Init(HFDI &hfdi, ERF &erf)
{
    const int cpu = cpuUNKNOWN;
    hfdi = FDICreate(CabMemAlloc, CabMemFree, CabOpen, CabRead, CabWrite, CabClose, CabSeek, cpu, &erf);
    return hfdi ? S_OK : HResultFrom(erf);
}

FNFDINOTIFY(ExtractCabinetCallback)
{
    const UINT attrmask = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE;
    EXTRACTCABINETINTERNALDATA &ecd = *(EXTRACTCABINETINTERNALDATA*)pfdin->pv;
    EXTRACTCALLBACKDATA noti;
    HRESULT hr;
    FILETIME ft;

    noti.pfdin = pfdin;
    switch (fdint)
    {
        case fdintCOPY_FILE:
            hr = ecd.callback(ECM_FILE, noti, ecd.cookie);
            if (hr == S_OK)
            {
                hr = E_OUTOFMEMORY;
                LPWSTR path = BuildPath(ecd.destination, pfdin->psz1, pfdin->attribs);
                if (path)
                {
                    // A name that leads out of the chosen folder is not extracted
                    if (HasParentComponent(path + lstrlenW(ecd.destination)))
                    {
                        SHFree(path);
                        return 0;
                    }

                    // Callee is using SHPPFW_IGNOREFILENAME so we don't need to remove the name.
                    /*LPWSTR file = PathFindFileNameW(path);
                    if (file > path)
                    {
                        file[-1] = L'\0';*/
                        noti.Path = path;
                        ecd.callback(ECM_PREPAREPATH, noti, ecd.cookie);
                    /*  file[-1] = L'\\';
                    }*/
                    UINT attr = pfdin->attribs & attrmask;
                    UINT access = GENERIC_READ | GENERIC_WRITE, share = FILE_SHARE_DELETE;
                    INT_PTR handle = CabOpenEx(path, access, share, CREATE_NEW, attr | FILE_FLAG_SEQUENTIAL_SCAN);
                    noti.hr = HResultFromWin32(GetLastError());
                    SHFree(path);
                    if (handle != (INT_PTR)-1)
                        return handle;
                    if (ecd.callback(ECM_ERROR, noti, ecd.cookie) != E_NOTIMPL)
                        hr = noti.hr;
                }
            }
            return hr == S_FALSE ? 0 : -1;

        case fdintCLOSE_FILE_INFO:
            if (DosDateTimeToFileTime(pfdin->date, pfdin->time, &ft))
                SetFileTime((HANDLE)(pfdin->hf), NULL, NULL, &ft);
            return !CabClose(pfdin->hf);

        case fdintNEXT_CABINET:
            if (pfdin->fdie && pfdin->fdie != FDIERROR_USER_ABORT)
            {
                if (pfdin->fdie == FDIERROR_CABINET_NOT_FOUND)
                    noti.hr = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
                else
                    noti.hr = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                ecd.callback(ECM_ERROR, noti, ecd.cookie);
            }
            return pfdin->fdie ? -1 : 0;

        case fdintPARTIAL_FILE:
            return 0;

        case fdintCABINET_INFO:
            return 0;

        case fdintENUMERATE:
            return 0;
    }
    return -1;
}

HRESULT ExtractCabinet(LPCWSTR cab, LPCWSTR destination, EXTRACTCALLBACK callback, LPVOID cookie)
{
    BOOL quick = !destination;
    if (!destination)
        destination = L"?:"; // Dummy path for callers that enumerate without extracting
    EXTRACTCABINETINTERNALDATA data = { destination, callback, cookie };
    EXTRACTCALLBACKDATA noti;
    ERF erf = { };
    HFDI hfdi;
    UINT total = 0, files = 0;
    HRESULT hr = Init(hfdi, erf);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    UINT share = FILE_SHARE_READ | FILE_SHARE_DELETE;
    INT_PTR hf = quick ? -1 : CabOpenEx(cab, GENERIC_READ, share, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL);
    if (hf != -1)
    {
        FDICABINETINFO ci;
        if (FDIIsCabinet(hfdi, hf, &ci))
        {
            total = ci.cbCabinet;
            files = ci.cFiles;
        }
        CabClose(hf);
    }

    hr = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    LPCWSTR name = NULL;
    for (UINT i = 0; cab[i]; ++i)
    {
        if (IsPathSep(cab[i]))
            name = &cab[i + 1];
    }
    if (name && *name)
    {
        char dir[] = CABINET_DIRECTORY_ALIAS, alias[] = CABINET_ALIAS;

        FDINOTIFICATION fdin;
        fdin.cb = total;
        fdin.hf = files;
        noti.Path = cab;
        noti.pfdin = &fdin;
        callback(ECM_BEGIN, noti, cookie);

        LPVOID previous = TlsGetValue(g_CabinetPath.index);
        hr = E_OUTOFMEMORY;
        if (TlsSetValue(g_CabinetPath.index, (LPVOID)cab))
            hr = FDICopy(hfdi, alias, dir, 0, ExtractCabinetCallback, NULL, &data) ? S_OK : HResultFrom(erf);
        TlsSetValue(g_CabinetPath.index, previous);
    }
    FDIDestroy(hfdi);
    return hr;
}
