/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Convert local shell file drops to and from clipboard file groups
 * COPYRIGHT:   Copyright 2026 phsb <phsb@nsgpremier.com>
 */

#include "filedrop.h"
#include <stdlib.h>
#include <wchar.h>
#include <strsafe.h>
#include <bcrypt.h>

C_ASSERT(sizeof(FILEDESCRIPTORW) == 592);

static BOOL Component(const WCHAR *s, size_t n)
{
    size_t i, stem;
    if (!n || s[n-1] == '.' || s[n-1] == ' ') return FALSE;
    for (i = 0; i < n; ++i)
        if (s[i] < 32 || wcschr(L"<>:\"/|?*", s[i])) return FALSE;
    for (stem = 0; stem < n && s[stem] != '.'; ++stem) {}
    while (stem && s[stem-1] == ' ') --stem;
    if (stem == 3 && (!_wcsnicmp(s,L"CON",3) || !_wcsnicmp(s,L"PRN",3) ||
                      !_wcsnicmp(s,L"AUX",3) || !_wcsnicmp(s,L"NUL",3))) return FALSE;
    if (stem == 4 && (!_wcsnicmp(s,L"COM",3) || !_wcsnicmp(s,L"LPT",3)) &&
        wcschr(L"0123456789\x00b9\x00b2\x00b3",s[3])) return FALSE;
    return !(stem == 6 && !_wcsnicmp(s,L"CONIN$",6)) && !(stem == 7 && !_wcsnicmp(s,L"CONOUT$",7));
}

static BOOL ValidName(const WCHAR *name)
{
    const WCHAR *p = name, *q;
    unsigned depth = 0;
    if (wcsnlen(name, MAX_PATH) == MAX_PATH) return FALSE;
    do
    {
        q = wcschr(p, L'\\');
        if (++depth > 16 || !Component(p, q ? (size_t)(q-p) : wcslen(p))) return FALSE;
        if (q) p = q + 1;
    } while (q);
    return TRUE;
}

static BOOL Add(FILE_DROP *d, const FILEDESCRIPTORW *f)
{
    UINT32 i, bytes;
    const WCHAR *tail;
    BOOL directory = (f->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (d->Count >= DROP_LIMIT || !ValidName(f->cFileName) ||
        (f->dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) ||
        (!directory && (!(f->dwFlags & FD_FILESIZE) || f->nFileSizeHigh))) return FALSE;
    bytes = directory ? 0 : f->nFileSizeLow;
    if (bytes > DROP_BYTES - d->Size) return FALSE;
    tail = wcsrchr(f->cFileName,L'\\');
    for (i = 0; i < d->Count; ++i)
    {
        const FILEDESCRIPTORW *parent = &d->Files[i];
        if (!_wcsicmp(parent->cFileName, f->cFileName)) return FALSE;
        if (tail && (parent->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            wcslen(parent->cFileName) == (size_t)(tail - f->cFileName) &&
            !_wcsnicmp(parent->cFileName, f->cFileName, tail - f->cFileName)) tail = NULL;
    }
    if (tail) return FALSE;
    d->Offset[d->Count] = d->Size;
    d->Files[d->Count] = *f;
    d->Files[d->Count++].nFileSizeLow = bytes;
    d->Size += bytes;
    return TRUE;
}

BOOL DropPrepare(FILE_DROP *d, const BYTE *data, UINT32 length)
{
    UINT32 n, i;
    FILEDESCRIPTORW f;
    if (!data || length < sizeof(n) || d->Count || d->Data) return FALSE;
    memcpy(&n, data, sizeof(n));
    if (!n || n > DROP_LIMIT || length != sizeof(n) + n * sizeof(f)) return FALSE;
    for (i = 0; i < n; ++i)
    {
        memcpy(&f, data + sizeof(n) + i * sizeof(f), sizeof(f));
        if (!Add(d, &f)) return FALSE;
    }
    d->Data = malloc(d->Size ? d->Size : 1);
    return d->Data != NULL;
}

static BOOL Join(WCHAR *path, const WCHAR *root, const WCHAR *name)
{
    return SUCCEEDED(StringCchPrintfW(path, MAX_PATH, L"%s\\%s", root, name));
}

static BOOL LocalTree(const WCHAR *path)
{
    WCHAR part[MAX_PATH], *p;
    if (FAILED(StringCchCopyW(part, MAX_PATH, path)) || part[1] != L':' || part[2] != L'\\')
        return FALSE;
    for (p = part + 3; *p; ++p)
    {
        DWORD attributes;
        if (*p != L'\\') continue;
        *p = 0;
        attributes = GetFileAttributesW(part);
        *p = L'\\';
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return FALSE;
    }
    return TRUE;
}

static BOOL Collect(FILE_DROP *d, const WCHAR *path, const WCHAR *name)
{
    FILEDESCRIPTORW f = {0};
    WIN32_FIND_DATAW info;
    WCHAR pattern[MAX_PATH], child[MAX_PATH], relative[MAX_PATH];
    HANDLE h;
    DWORD read;
    BOOL ok;
    if (!ValidName(name) || FAILED(StringCchCopyW(f.cFileName, MAX_PATH, name))) return FALSE;
    f.dwFlags = FD_ATTRIBUTES | FD_FILESIZE;
    f.dwFileAttributes = GetFileAttributesW(path);
    if (f.dwFileAttributes == INVALID_FILE_ATTRIBUTES ||
        (f.dwFileAttributes & (FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_REPARSE_POINT))) return FALSE;
    if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
    {
        f.dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
        if (!Add(d,&f) || !Join(pattern,path,L"*")) return FALSE;
        h = FindFirstFileW(pattern,&info);
        if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
        do
        {
            if (!wcscmp(info.cFileName,L".") || !wcscmp(info.cFileName,L"..")) continue;
            if (!Join(child,path,info.cFileName) || !Join(relative,name,info.cFileName) ||
                !Collect(d,child,relative)) { FindClose(h); return FALSE; }
        } while (FindNextFileW(h,&info));
        ok = GetLastError() == ERROR_NO_MORE_FILES;
        FindClose(h);
        return ok;
    }
    h = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    f.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    f.nFileSizeLow = GetFileSize(h,&f.nFileSizeHigh);
    ok = GetFileType(h) == FILE_TYPE_DISK && Add(d,&f) &&
         ReadFile(h,d->Data + d->Offset[d->Count-1],f.nFileSizeLow,&read,NULL) && read == f.nFileSizeLow;
    CloseHandle(h);
    return ok;
}

static BOOL Snapshot(FILE_DROP *d, HANDLE token, const BYTE *data, UINT32 length)
{
    const DROPFILES *drop = (const DROPFILES *)data;
    const WCHAR *p, *end;
    WCHAR profile[MAX_PATH];
    size_t prefix;
    if (!data || length < sizeof(*drop) || !drop->fWide || drop->pFiles < sizeof(*drop) ||
        drop->pFiles >= length || (drop->pFiles & 1) ||
        FAILED(SHGetFolderPathW(NULL,CSIDL_PROFILE,token,0,profile)) || profile[1] != L':') return FALSE;
    prefix = wcslen(profile);
    p = (const WCHAR *)(data + drop->pFiles);
    end = p + (length - drop->pFiles) / sizeof(WCHAR);
    d->Data = malloc(DROP_BYTES);
    if (!d->Data) return FALSE;
    while (p < end && *p)
    {
        size_t n = wcsnlen(p,end-p);
        if (n == (size_t)(end-p) || n >= MAX_PATH || n <= prefix + 1 ||
            _wcsnicmp(p,profile,prefix) || p[prefix] != L'\\' ||
            !ValidName(p+prefix+1) || !LocalTree(p) || !Collect(d,p,wcsrchr(p,L'\\')+1)) return FALSE;
        p += n+1;
    }
    return p < end && d->Count > 0;
}

static void ResumeService(void)
{
    if (!RevertToSelf()) abort();
}

BOOL DropCapture(FILE_DROP *d, HANDLE token, const BYTE *data, UINT32 length)
{
    BOOL ok;
    if (!token || d->Count || d->Data || !ImpersonateLoggedOnUser(token)) return FALSE;
    ok = Snapshot(d,token,data,length);
    ResumeService();
    return ok;
}

static BOOL Stage(FILE_DROP *d, HANDLE token, BYTE **data, UINT32 *length)
{
    WCHAR base[MAX_PATH], path[MAX_PATH], *out;
    DWORD random[4], i, written;
    DROPFILES *drop;
    HANDLE h;
    if (!d->Count || !d->Data || *d->Folder ||
        FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,token,0,base)) || base[1] != L':' ||
        BCryptGenRandom(NULL,(BYTE *)random,sizeof(random),BCRYPT_USE_SYSTEM_PREFERRED_RNG) ||
        FAILED(StringCchPrintfW(path,MAX_PATH,L"%s\\RdpClip-%08lx%08lx%08lx%08lx",base,
                                random[0],random[1],random[2],random[3])) ||
        !LocalTree(path) || !CreateDirectoryW(path,NULL)) return FALSE;
    StringCchCopyW(d->Folder,MAX_PATH,path);
    drop = calloc(1,sizeof(*drop)+(d->Count*MAX_PATH+1)*sizeof(WCHAR));
    if (!drop) return FALSE;
    drop->pFiles = sizeof(*drop);
    drop->fWide = TRUE;
    out = (WCHAR *)(drop+1);
    for (i = 0; i < d->Count; ++i)
    {
        FILEDESCRIPTORW *f = &d->Files[i];
        if (!Join(path,d->Folder,f->cFileName) || !LocalTree(path)) goto failed;
        if (f->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (!CreateDirectoryW(path,NULL)) goto failed;
            d->Created++;
        }
        else
        {
            BOOL ok;
            h = CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
            if (h == INVALID_HANDLE_VALUE) goto failed;
            d->Created++;
            ok = WriteFile(h,d->Data+d->Offset[i],f->nFileSizeLow,&written,NULL) &&
                 written == f->nFileSizeLow;
            CloseHandle(h);
            if (!ok) goto failed;
        }
        if (!wcschr(f->cFileName,L'\\'))
        {
            size_t n = wcslen(path)+1;
            memcpy(out,path,n*sizeof(WCHAR));
            out += n;
        }
    }
    *data = (BYTE *)drop;
    *length = (UINT32)((BYTE *)(out+1) - *data);
    return TRUE;
failed:
    free(drop);
    return FALSE;
}

BOOL DropPublish(FILE_DROP *d, HANDLE token, BYTE **data, UINT32 *length)
{
    BOOL ok;
    if (!token || !ImpersonateLoggedOnUser(token)) return FALSE;
    ok = Stage(d,token,data,length);
    ResumeService();
    return ok;
}

void DropClear(FILE_DROP *d, HANDLE token)
{
    if (*d->Folder && token && ImpersonateLoggedOnUser(token))
    {
        WCHAR path[MAX_PATH];
        while (d->Created)
        {
            FILEDESCRIPTORW *f = &d->Files[--d->Created];
            if (!Join(path,d->Folder,f->cFileName) || !LocalTree(path)) continue;
            if (f->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(path);
            else DeleteFileW(path);
        }
        RemoveDirectoryW(d->Folder);
        ResumeService();
    }
    if (d->Data) SecureZeroMemory(d->Data,d->Size);
    free(d->Data);
    ZeroMemory(d,sizeof(*d));
}
