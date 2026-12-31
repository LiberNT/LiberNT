/*
 *
 *      Copyright 1997  Marcus Meissner
 *      Copyright 1998  Juergen Schmied
 *      Copyright 2005  Mike McCormack
 *      Copyright 2009  Andrew Hill
 *      Copyright 2013  Dominik Hornung
 *      Copyright 2017  Hermes Belusca-Maito
 *      Copyright 2018-2024 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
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
 *
 * NOTES
 *   Nearly complete information about the binary formats
 *   of .lnk files available at http://www.wotsit.org
 *
 *  You can use winedump to examine the contents of a link file:
 *   winedump lnk sc.lnk
 *
 *  MSI advertised shortcuts are totally undocumented.  They provide an
 *   icon for a program that is not yet installed, and invoke MSI to
 *   install the program when the shortcut is clicked on.  They are
 *   created by passing a special string to SetPath, and the information
 *   in that string is parsed an stored.
 */
/*
 * In the following is listed more documentation about the Shell Link file format,
 * as well as its interface.
 *
 * General introduction about "Shell Links" (MSDN):
 *   https://learn.microsoft.com/en-us/windows/win32/shell/links
 *
 *
 * Details of the file format:
 *
 * - Official MSDN documentation "[MS-SHLLINK]: Shell Link (.LNK) Binary File Format":
 *   https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-shllink/16cb4ca1-9339-4d0c-a68d-bf1d6cc0f943
 *
 * - Forensics:
 *   http://forensicswiki.org/wiki/LNK
 *   http://computerforensics.parsonage.co.uk/downloads/TheMeaningofLIFE.pdf
 *   https://ithreats.files.wordpress.com/2009/05/lnk_the_windows_shortcut_file_format.pdf
 *   https://github.com/libyal/liblnk/blob/master/documentation/Windows%20Shortcut%20File%20(LNK)%20format.asciidoc
 *
 * - List of possible shell link header flags (SHELL_LINK_DATA_FLAGS enumeration):
 *   https://learn.microsoft.com/en-us/windows/win32/api/shlobj_core/ne-shlobj_core-shell_link_data_flags
 *   https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-shllink/ae350202-3ba9-4790-9e9e-98935f4ee5af
 *
 *
 * In addition to storing its target by using a PIDL, a shell link file also
 * stores metadata to make the shell able to track the link target, in situations
 * where the link target is moved amongst local or network directories, or moved
 * to different volumes. For this, two structures are used:
 *
 * - The first and oldest one (from NewShell/WinNT4) is the "LinkInfo" structure,
 *   stored in a serialized manner at the beginning of the shell link file:
 *   https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-shllink/6813269d-0cc8-4be2-933f-e96e8e3412dc
 *   The official API for manipulating this is located in LINKINFO.DLL .
 *
 * - The second, more recent one, is an extra binary block appended to the
 *   extra-data list of the shell link file: this is the "TrackerDataBlock":
 *   https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-shllink/df8e3748-fba5-4524-968a-f72be06d71fc
 *   Its purpose is for link tracking, and works in coordination with the
 *   "Distributed Link Tracking" service ('TrkWks' client, 'TrkSvr' server).
 *   See a detailed explanation at:
 *   http://www.serverwatch.com/tutorials/article.php/1476701/Searching-for-the-Missing-Link-Distributed-Link-Tracking.htm
 *
 *
 * MSI installations most of the time create so-called "advertised shortcuts".
 * They provide an icon for a program that may not be installed yet, and invoke
 * MSI to install the program when the shortcut is opened (resolved).
 * The philosophy of this approach is explained in detail inside the MSDN article
 * "Application Resiliency: Unlock the Hidden Features of Windows Installer"
 * (by Michael Sanford), here:
 *   https://learn.microsoft.com/en-us/previous-versions/dotnet/articles/aa302344(v=msdn.10)
 *
 * This functionality is implemented by adding a binary "Darwin" data block
 * of type "EXP_DARWIN_LINK", signature EXP_DARWIN_ID_SIG == 0xA0000006,
 * to the shell link file:
 *   https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-shllink/48f8a4c4-99fe-4787-a39f-b1367103eba8
 * or, this could be done more simply by specifying a special link target path
 * with the IShellLink::SetPath() function. Defining the following GUID:
 *   SHELL32_AdvtShortcutComponent = "::{9db1186e-40df-11d1-aa8c-00c04fb67863}:"
 * setting a target of the form:
 *   "::{SHELL32_AdvtShortcutComponent}:<MSI_App_ID>"
 * would automatically create the necessary binary block.
 *
 * With that, the target of the shortcut now becomes the MSI data. The latter
 * is parsed from MSI and retrieved by the shell that then can run the program.
 *
 * This MSI functionality, dubbed "link blessing", actually originates from an
 * older technology introduced in Internet Explorer 3 (and now obsolete since
 * Internet Explorer 7), called "MS Internet Component Download (MSICD)", see
 * this MSDN introductory article:
 *   https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741198(v=vs.85)
 * and leveraged in Internet Explorer 4 with "Software Update Channels", see:
 *   https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa740931(v=vs.85)
 * Applications supporting this technology could present shell links having
 * a special target, see subsection "Modifying the Shortcut" in the article:
 *   https://learn.microsoft.com/en-us/previous-versions/windows/internet-explorer/ie-developer/platform-apis/aa741201(v=vs.85)#pub_shor
 *
 * Similarly as for the MSI shortcuts, these MSICD shortcuts are created by
 * specifying a special link target path with the IShellLink::SetPath() function,
 * defining the following GUID:
 *   SHELL32_AdvtShortcutProduct = "::{9db1186f-40df-11d1-aa8c-00c04fb67863}:"
 * and setting a target of the form:
 *   "::{SHELL32_AdvtShortcutProduct}:<AppName>::<Path>" .
 * A tool, called "blesslnk.exe", was also provided for automatizing the process;
 * its ReadMe can be found in the (now outdated) MS "Internet Client SDK" (INetSDK,
 * for MS Windows 95 and NT), whose contents can be read at:
 *   http://www.msfn.org/board/topic/145352-new-windows-lnk-vulnerability/?page=4#comment-944223
 * The MS INetSDK can be found at:
 *   https://web.archive.org/web/20100924000013/http://support.microsoft.com/kb/177877
 *
 * Internally the shell link target of these MSICD shortcuts is converted into
 * a binary data block of a type similar to Darwin / "EXP_DARWIN_LINK", but with
 * a different signature EXP_LOGO3_ID_SIG == 0xA0000007 . Such shell links are
 * called "Logo3" shortcuts. They were evoked in this user comment in "The Old
 * New Thing" blog:
 *   https://web.archive.org/web/20190110073640/https://blogs.msdn.microsoft.com/oldnewthing/20121210-00/?p=5883#comment-1025083
 *
 * The shell exports the API 'SoftwareUpdateMessageBox' (in shdocvw.dll) that
 * displays a message when an update for an application supporting this
 * technology is available.
 *
 */

#include "precomp.h"

#include <appmgmt.h>
#include <errhandlingapi.h>
#include <propvarutil.h>
#include <propkey.h>
#include <libernt/netfolder.h>

WINE_DEFAULT_DEBUG_CHANNEL(shell);

/*
 * Allows to define whether or not Windows-compatible behaviour
 * should be adopted when setting and retrieving icon location paths.
 * See CShellLink::SetIconLocation(LPCWSTR pszIconPath, INT iIcon)
 * for more details.
 */
#define ICON_LINK_WINDOWS_COMPAT

#define SHLINK_LOCAL  0
#define SHLINK_REMOTE 1

/* link file formats */

#pragma pack(push, 1)

struct LOCATION_INFO
{
    DWORD        dwTotalSize;
    DWORD        dwHeaderSize;
    DWORD        dwFlags;
    DWORD        dwVolTableOfs;
    DWORD        dwLocalPathOfs;
    DWORD        dwNetworkVolTableOfs;
    DWORD        dwFinalPathOfs;
};

struct LOCAL_VOLUME_INFO
{
    DWORD        dwSize;
    DWORD        dwType;
    DWORD        dwVolSerial;
    DWORD        dwVolLabelOfs;
};

struct volume_info
{
    DWORD        type;
    DWORD        serial;
    WCHAR        label[12];  /* assume 8.3 */
};

#pragma pack(pop)

/* IShellLink Implementation */

static HRESULT ShellLink_UpdatePath(LPCWSTR sPathRel, LPCWSTR path, LPCWSTR sWorkDir, LPWSTR* psPath);

/* strdup on the process heap */
static LPWSTR __inline HEAP_strdupAtoW(HANDLE heap, DWORD flags, LPCSTR str)
{
    INT len;
    LPWSTR p;

    assert(str);

    len = MultiByteToWideChar(CP_ACP, 0, str, -1, NULL, 0);
    p = (LPWSTR)HeapAlloc(heap, flags, len * sizeof(WCHAR));
    if (!p)
        return p;
    MultiByteToWideChar(CP_ACP, 0, str, -1, p, len);
    return p;
}

static LPWSTR __inline strdupW(LPCWSTR src)
{
    LPWSTR dest;
    if (!src) return NULL;
    dest = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, (wcslen(src) + 1) * sizeof(WCHAR));
    if (dest)
        wcscpy(dest, src);
    return dest;
}

static BOOL PathEnvSubstIsDirectory(LPCWSTR pszPath)
{
    // Note: Don't call SHExpandEnvironmentStringsW here, we need the required length
    WCHAR szStack[MAX_PATH];
    DWORD cch = ExpandEnvironmentStringsW(pszPath, szStack, _countof(szStack));
    if (cch <= _countof(szStack))
        return cch && PathIsDirectory(szStack);

    PWSTR szHeap = (PWSTR)SHAlloc(cch);
    if (!szHeap)
        return FALSE;
    BOOL bResult = ExpandEnvironmentStringsW(pszPath, szHeap, cch) && PathIsDirectory(szHeap);
    SHFree(szHeap);
    return bResult;
}

// TODO: Use it for constructor & destructor too
VOID CShellLink::Reset()
{
    ILFree(m_pPidl);
    m_pPidl = NULL;

    m_pPropertyStore.Release();
    m_pHiddenStorages.Free();
    m_cbHiddenStorages = 0;
    m_pTargetExtractIcon.Release();
    m_pszExtractIconFile.Free();
    m_iExtractIconIndex = 0;
    m_bExtractIconChosen = FALSE;

    HeapFree(GetProcessHeap(), 0, m_sPath);
    m_sPath = NULL;
    ZeroMemory(&volume, sizeof(volume));

    HeapFree(GetProcessHeap(), 0, m_sDescription);
    m_sDescription = NULL;
    HeapFree(GetProcessHeap(), 0, m_sPathRel);
    m_sPathRel = NULL;
    HeapFree(GetProcessHeap(), 0, m_sWorkDir);
    m_sWorkDir = NULL;
    HeapFree(GetProcessHeap(), 0, m_sArgs);
    m_sArgs = NULL;
    HeapFree(GetProcessHeap(), 0, m_sIcoPath);
    m_sIcoPath = NULL;

    m_bRunAs = FALSE;
    m_bDirty = FALSE;

    if (m_pDBList)
        SHFreeDataBlockList(m_pDBList);
    m_pDBList = NULL;

    /**/sProduct = sComponent = NULL;/**/
}

CShellLink::CShellLink()
{
    m_Header.dwSize = sizeof(m_Header);
    m_Header.clsid = CLSID_ShellLink;
    m_Header.dwFlags = 0;

    m_Header.dwFileAttributes = 0;
    ZeroMemory(&m_Header.ftCreationTime, sizeof(m_Header.ftCreationTime));
    ZeroMemory(&m_Header.ftLastAccessTime, sizeof(m_Header.ftLastAccessTime));
    ZeroMemory(&m_Header.ftLastWriteTime, sizeof(m_Header.ftLastWriteTime));
    m_Header.nFileSizeLow = 0;

    m_Header.nIconIndex = 0;
    m_Header.nShowCommand = SW_SHOWNORMAL;
    m_Header.wHotKey = 0;

    m_pPidl = NULL;
    m_iExtractIconIndex = 0;
    m_bExtractIconChosen = FALSE;

    m_sPath = NULL;
    ZeroMemory(&volume, sizeof(volume));

    m_sDescription = NULL;
    m_sPathRel = NULL;
    m_sWorkDir = NULL;
    m_sArgs = NULL;
    m_sIcoPath = NULL;
    m_bRunAs = FALSE;
    m_bDirty = FALSE;
    m_pDBList = NULL;
    m_cbHiddenStorages = 0;

    m_sLinkPath = NULL;

    /**/sProduct = sComponent = NULL;/**/
}

CShellLink::~CShellLink()
{
    TRACE("-- destroying IShellLink(%p)\n", this);

    ILFree(m_pPidl);

    HeapFree(GetProcessHeap(), 0, m_sPath);

    HeapFree(GetProcessHeap(), 0, m_sDescription);
    HeapFree(GetProcessHeap(), 0, m_sPathRel);
    HeapFree(GetProcessHeap(), 0, m_sWorkDir);
    HeapFree(GetProcessHeap(), 0, m_sArgs);
    HeapFree(GetProcessHeap(), 0, m_sIcoPath);
    HeapFree(GetProcessHeap(), 0, m_sLinkPath);
    SHFreeDataBlockList(m_pDBList);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetClassID(CLSID *pclsid)
{
    TRACE("%p %p\n", this, pclsid);

    if (pclsid == NULL)
        return E_POINTER;
    *pclsid = CLSID_ShellLink;
    return S_OK;
}

/************************************************************************
 * IPersistStream_IsDirty (IPersistStream)
 */
HRESULT STDMETHODCALLTYPE CShellLink::IsDirty()
{
    TRACE("(%p)\n", this);
    return (m_bDirty ? S_OK : S_FALSE);
}

HRESULT STDMETHODCALLTYPE CShellLink::Load(LPCOLESTR pszFileName, DWORD dwMode)
{
    TRACE("(%p, %s, %x)\n", this, debugstr_w(pszFileName), dwMode);

    if (dwMode == 0)
        dwMode = STGM_READ;

    CComPtr<IStream> stm;
    HRESULT hr = SHCreateStreamOnFileW(pszFileName, dwMode, &stm);
    if (SUCCEEDED(hr))
    {
        HeapFree(GetProcessHeap(), 0, m_sLinkPath);
        m_sLinkPath = strdupW(pszFileName);
        hr = Load(stm);
        ShellLink_UpdatePath(m_sPathRel, pszFileName, m_sWorkDir, &m_sPath);
        m_bDirty = FALSE;
    }
    TRACE("-- returning hr %08x\n", hr);
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Save(LPCOLESTR pszFileName, BOOL fRemember)
{
    BOOL bAlreadyExists;
    WCHAR szFullPath[MAX_PATH];

    TRACE("(%p)->(%s)\n", this, debugstr_w(pszFileName));

    if (!pszFileName)
    {
        if (!m_sLinkPath)
            return S_OK;
        pszFileName = m_sLinkPath;
    }

    bAlreadyExists = PathFileExistsW(pszFileName);

    CComPtr<IStream> stm;
    HRESULT hr = SHCreateStreamOnFileW(pszFileName, STGM_READWRITE | STGM_CREATE | STGM_SHARE_DENY_WRITE, &stm);
    if (SUCCEEDED(hr))
    {
        hr = Save(stm, FALSE);

        if (SUCCEEDED(hr))
        {
            GetFullPathNameW(pszFileName, _countof(szFullPath), szFullPath, NULL);
            if (bAlreadyExists)
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, szFullPath, NULL);
            else
                SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, szFullPath, NULL);

            if (pszFileName != m_sLinkPath)
            {
                if (m_sLinkPath)
                    HeapFree(GetProcessHeap(), 0, m_sLinkPath);

                m_sLinkPath = strdupW(pszFileName);
            }
            m_bDirty = FALSE;
        }
        else
        {
            DeleteFileW(pszFileName);
            WARN("Failed to create shortcut %s\n", debugstr_w(pszFileName));
        }
    }

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::SaveCompleted(LPCOLESTR pszFileName)
{
    TRACE("(%p)->(%s)\n", this, debugstr_w(pszFileName));
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetCurFile(LPOLESTR *ppszFileName)
{
    *ppszFileName = NULL;

    if (!m_sLinkPath)
    {
        /* IPersistFile::GetCurFile called before IPersistFile::Save */
        return S_FALSE;
    }

    *ppszFileName = (LPOLESTR)CoTaskMemAlloc((wcslen(m_sLinkPath) + 1) * sizeof(WCHAR));
    if (!*ppszFileName)
    {
        /* out of memory */
        return E_OUTOFMEMORY;
    }

    /* copy last saved filename */
    wcscpy(*ppszFileName, m_sLinkPath);

    return S_OK;
}

static HRESULT Stream_LoadString(IStream* stm, BOOL unicode, LPWSTR *pstr)
{
    TRACE("%p\n", stm);

    USHORT length;
    DWORD count = 0;
    HRESULT hr = stm->Read(&length, sizeof(length), &count);
    if (FAILED(hr) || count != sizeof(length))
        return E_FAIL;

    DWORD len = length;
    if (unicode)
        len *= sizeof(WCHAR);

    TRACE("reading %d\n", len);
    LPSTR temp = (LPSTR)HeapAlloc(GetProcessHeap(), 0, len + sizeof(WCHAR));
    if (!temp)
        return E_OUTOFMEMORY;
    count = 0;
    hr = stm->Read(temp, len, &count);
    if (FAILED(hr) || count != len)
    {
        HeapFree(GetProcessHeap(), 0, temp);
        return E_FAIL;
    }

    TRACE("read %s\n", debugstr_an(temp, len));

    /* convert to unicode if necessary */
    LPWSTR str;
    if (!unicode)
    {
        count = MultiByteToWideChar(CP_ACP, 0, temp, len, NULL, 0);
        str = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, (count + 1) * sizeof(WCHAR));
        if (!str)
        {
            HeapFree(GetProcessHeap(), 0, temp);
            return E_OUTOFMEMORY;
        }
        MultiByteToWideChar(CP_ACP, 0, temp, len, str, count);
        HeapFree(GetProcessHeap(), 0, temp);
    }
    else
    {
        count /= sizeof(WCHAR);
        str = (LPWSTR)temp;
    }
    str[count] = 0;

    *pstr = str;

    return S_OK;
}


/* What the item list says of a file that another computer may take long to describe, and what the disk says of any other */
static void GetTargetData(PCIDLIST_ABSOLUTE pidl, PCWSTR path, WIN32_FIND_DATAW *data)
{
    CComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child;
    HRESULT hr = E_FAIL;

    if (LntIsSlowPath(path))
    {
        if (pidl && SUCCEEDED(SHBindToParent(pidl, IID_PPV_ARG(IShellFolder, &parent), &child)))
            hr = SHGetDataFromIDListW(parent, child, SHGDFIL_FINDDATA, data, sizeof(*data));
    }
    else
    {
        HANDLE find = FindFirstFileW(path, data);

        if (find != INVALID_HANDLE_VALUE)
        {
            FindClose(find);
            hr = S_OK;
        }
    }
    if (FAILED(hr))
        ZeroMemory(data, sizeof(*data));
}

/*
 * NOTE: The following 5 functions are part of LINKINFO.DLL
 */
static BOOL ShellLink_GetVolumeInfo(LPCWSTR path, CShellLink::volume_info *volume)
{
    WCHAR drive[4] = { path[0], ':', '\\', 0 };

    volume->type = GetDriveTypeW(drive);
    BOOL bRet = volume->type != DRIVE_REMOTE && GetVolumeInformationW(drive, volume->label, _countof(volume->label), &volume->serial, NULL, NULL, NULL, 0);
    TRACE("ret = %d type %d serial %08x name %s\n", bRet,
          volume->type, volume->serial, debugstr_w(volume->label));
    return bRet;
}

static HRESULT Stream_ReadChunk(IStream* stm, LPVOID *data)
{
    struct sized_chunk
    {
        DWORD size;
        unsigned char data[1];
    } *chunk;

    TRACE("%p\n", stm);

    DWORD size;
    ULONG count;
    HRESULT hr = stm->Read(&size, sizeof(size), &count);
    if (FAILED(hr) || count != sizeof(size))
        return E_FAIL;
    if (size < sizeof(size))
        return S_FALSE;

    chunk = static_cast<sized_chunk *>(HeapAlloc(GetProcessHeap(), 0, size));
    if (!chunk)
        return E_OUTOFMEMORY;

    chunk->size = size;
    hr = stm->Read(chunk->data, size - sizeof(size), &count);
    if (FAILED(hr) || count != (size - sizeof(size)))
    {
        HeapFree(GetProcessHeap(), 0, chunk);
        return E_FAIL;
    }

    TRACE("Read %d bytes\n", chunk->size);

    *data = chunk;

    return S_OK;
}

static BOOL Stream_LoadVolume(LOCAL_VOLUME_INFO *vol, DWORD avail, CShellLink::volume_info *volume)
{
    DWORD size = min(vol->dwSize, avail);

    volume->serial = vol->dwVolSerial;
    volume->type = vol->dwType;

    if (!vol->dwVolLabelOfs)
        return FALSE;
    if (size <= vol->dwVolLabelOfs)
        return FALSE;
    DWORD maxlen = min(size - vol->dwVolLabelOfs, (DWORD)_countof(volume->label) - 1);
    INT len = 0;

    LPSTR label = (LPSTR)vol;
    label += vol->dwVolLabelOfs; // FIXME: 0x14 Unicode
    while ((DWORD)len < maxlen && label[len])
        len++;
    len = MultiByteToWideChar(CP_ACP, 0, label, len, volume->label, _countof(volume->label) - 1);
    volume->label[len] = UNICODE_NULL;

    return TRUE;
}

static LPWSTR Stream_LoadPath(LPCSTR p, DWORD maxlen)
{
    UINT len = 0;

    while (len < maxlen && p[len])
        len++;

    UINT wlen = MultiByteToWideChar(CP_ACP, 0, p, len, NULL, 0);
    LPWSTR path = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, (wlen + 1) * sizeof(WCHAR));
    if (!path)
        return NULL;
    MultiByteToWideChar(CP_ACP, 0, p, len, path, wlen);
    path[wlen] = 0;

    return path;
}

static HRESULT Stream_LoadLocation(IStream *stm,
                                   CShellLink::volume_info *volume, LPWSTR *path)
{
    char *p = NULL;
    HRESULT hr = Stream_ReadChunk(stm, (LPVOID*) &p);
    if (hr != S_OK)
        return FAILED(hr) ? hr : S_OK;

    LOCATION_INFO *loc = reinterpret_cast<LOCATION_INFO *>(p);
    if (loc->dwTotalSize < sizeof(LOCATION_INFO))
    {
        HeapFree(GetProcessHeap(), 0, p);
        return E_FAIL;
    }

    /* if there's valid local volume information, load it */
    if (loc->dwVolTableOfs && loc->dwVolTableOfs <= loc->dwTotalSize &&
        loc->dwTotalSize - loc->dwVolTableOfs >= sizeof(LOCAL_VOLUME_INFO))
    {
        LOCAL_VOLUME_INFO *volume_info;

        volume_info = (LOCAL_VOLUME_INFO*) &p[loc->dwVolTableOfs];
        Stream_LoadVolume(volume_info, loc->dwTotalSize - loc->dwVolTableOfs, volume);
    }

    /* if there's a local path, load it */
    DWORD n = loc->dwLocalPathOfs;
    if (n && n < loc->dwTotalSize)
        *path = Stream_LoadPath(&p[n], loc->dwTotalSize - n); // FIXME: Unicode offset (if present)

    TRACE("type %d serial %08x name %s path %s\n", volume->type,
          volume->serial, debugstr_w(volume->label), debugstr_w(*path));

    HeapFree(GetProcessHeap(), 0, p);
    return S_OK;
}


static void ShellLink_TerminateStrings(LPDBLIST pList)
{
    static const DWORD Signatures[] = { EXP_SZ_LINK_SIG, EXP_SZ_ICON_SIG, EXP_DARWIN_ID_SIG };

    C_ASSERT(sizeof(EXP_DARWIN_LINK) == sizeof(EXP_SZ_LINK));
    C_ASSERT(FIELD_OFFSET(EXP_DARWIN_LINK, szwDarwinID) == FIELD_OFFSET(EXP_SZ_LINK, szwTarget));
    for (UINT i = 0; i < _countof(Signatures); i++)
    {
        LPEXP_SZ_LINK pInfo = (LPEXP_SZ_LINK)SHFindDataBlock(pList, Signatures[i]);
        if (pInfo && pInfo->cbSize == sizeof(*pInfo))
        {
            pInfo->szTarget[_countof(pInfo->szTarget) - 1] = ANSI_NULL;
            pInfo->szwTarget[_countof(pInfo->szwTarget) - 1] = UNICODE_NULL;
        }
    }
}

/*
 * The format of the advertised shortcut info is:
 *
 *  Offset     Description
 *  ------     -----------
 *    0          Length of the block (4 bytes, usually 0x314)
 *    4          tag (dword)
 *    8          string data in ASCII
 *    8+0x104    string data in UNICODE
 *
 * In the original Win32 implementation the buffers are not initialized
 * to zero, so data trailing the string is random garbage.
 */
HRESULT CShellLink::GetAdvertiseInfo(LPWSTR *str, DWORD dwSig)
{
    LPEXP_DARWIN_LINK pInfo;

    *str = NULL;

    pInfo = (LPEXP_DARWIN_LINK)SHFindDataBlock(m_pDBList, dwSig);
    if (!pInfo)
        return E_FAIL;

    /* Make sure that the size of the structure is valid */
    if (pInfo->dbh.cbSize != sizeof(*pInfo))
    {
        ERR("Ooops. This structure is not as expected...\n");
        return E_FAIL;
    }

    TRACE("dwSig %08x  string = '%s'\n", pInfo->dbh.dwSignature, debugstr_w(pInfo->szwDarwinID));

    *str = pInfo->szwDarwinID;
    return S_OK;
}

static BOOL ILIsItemBoundary(LPCITEMIDLIST pidl, UINT offset)
{
    UINT pos = 0;

    while (pos < offset)
    {
        USHORT cb = ((LPCITEMIDLIST)((const BYTE *)pidl + pos))->mkid.cb;

        if (!cb)
            return FALSE;
        pos += cb;
    }
    return pos == offset;
}

/************************************************************************
 * IPersistStream_Load (IPersistStream)
 */
HRESULT STDMETHODCALLTYPE CShellLink::Load(IStream *stm)
{
    TRACE("%p %p\n", this, stm);

    if (!stm)
        return STG_E_INVALIDPOINTER;

    /* Free all the old stuff */
    Reset();

    ULONG dwBytesRead = 0;
    HRESULT hr = stm->Read(&m_Header, sizeof(m_Header), &dwBytesRead);
    if (FAILED(hr))
        return hr;

    if (dwBytesRead != sizeof(m_Header))
        return E_FAIL;
    if (m_Header.dwSize != sizeof(m_Header))
        return E_FAIL;
    if (!IsEqualIID(m_Header.clsid, CLSID_ShellLink))
        return E_FAIL;

    /* Load the new data in order */

    if (TRACE_ON(shell))
    {
        SYSTEMTIME stCreationTime;
        SYSTEMTIME stLastAccessTime;
        SYSTEMTIME stLastWriteTime;
        WCHAR sTemp[MAX_PATH];

        FileTimeToSystemTime(&m_Header.ftCreationTime, &stCreationTime);
        FileTimeToSystemTime(&m_Header.ftLastAccessTime, &stLastAccessTime);
        FileTimeToSystemTime(&m_Header.ftLastWriteTime, &stLastWriteTime);

        GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &stCreationTime,
                       NULL, sTemp, _countof(sTemp));
        TRACE("-- stCreationTime: %s\n", debugstr_w(sTemp));
        GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &stLastAccessTime,
                       NULL, sTemp, _countof(sTemp));
        TRACE("-- stLastAccessTime: %s\n", debugstr_w(sTemp));
        GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &stLastWriteTime,
                       NULL, sTemp, _countof(sTemp));
        TRACE("-- stLastWriteTime: %s\n", debugstr_w(sTemp));
    }

    /* load all the new stuff */
    if (m_Header.dwFlags & SLDF_HAS_ID_LIST)
    {
        hr = ILLoadFromStream(stm, &m_pPidl);
        if (FAILED(hr))
            return hr;
    }
    pdump(m_pPidl);

    /* Load the location information... */
    if (m_Header.dwFlags & SLDF_HAS_LINK_INFO)
    {
        hr = Stream_LoadLocation(stm, &volume, &m_sPath);
        if (FAILED(hr))
            return hr;
    }
    /* ... but if it is required not to use it, clear it */
    if (m_Header.dwFlags & SLDF_FORCE_NO_LINKINFO)
    {
        HeapFree(GetProcessHeap(), 0, m_sPath);
        m_sPath = NULL;
        ZeroMemory(&volume, sizeof(volume));
    }

    BOOL unicode = !!(m_Header.dwFlags & SLDF_UNICODE);

    if (m_Header.dwFlags & SLDF_HAS_NAME)
    {
        hr = Stream_LoadString(stm, unicode, &m_sDescription);
        if (FAILED(hr))
            return hr;
        TRACE("Description  -> %s\n", debugstr_w(m_sDescription));
    }

    if (m_Header.dwFlags & SLDF_HAS_RELPATH)
    {
        hr = Stream_LoadString(stm, unicode, &m_sPathRel);
        if (FAILED(hr))
            return hr;
        TRACE("Relative Path-> %s\n", debugstr_w(m_sPathRel));
    }

    if (m_Header.dwFlags & SLDF_HAS_WORKINGDIR)
    {
        hr = Stream_LoadString(stm, unicode, &m_sWorkDir);
        if (FAILED(hr))
            return hr;
        PathRemoveBackslash(m_sWorkDir);
        TRACE("Working Dir  -> %s\n", debugstr_w(m_sWorkDir));
    }

    if (m_Header.dwFlags & SLDF_HAS_ARGS)
    {
        hr = Stream_LoadString(stm, unicode, &m_sArgs);
        if (FAILED(hr))
            return hr;
        TRACE("Arguments    -> %s\n", debugstr_w(m_sArgs));
    }

    if (m_Header.dwFlags & SLDF_HAS_ICONLOCATION)
    {
        hr = Stream_LoadString(stm, unicode, &m_sIcoPath);
        if (FAILED(hr))
            return hr;
        TRACE("Icon file    -> %s\n", debugstr_w(m_sIcoPath));
    }

    /* Now load the optional data block list */
    hr = SHReadDataBlockList(stm, &m_pDBList);
    if (FAILED(hr)) // FIXME: Should we fail?
        return hr;
    ShellLink_TerminateStrings(m_pDBList);

    LPEXP_SPECIAL_FOLDER pSpecial = (LPEXP_SPECIAL_FOLDER)SHFindDataBlock(m_pDBList, EXP_SPECIAL_FOLDER_SIG);
    if (pSpecial && pSpecial->cbSize == sizeof(*pSpecial) && ILGetSize(m_pPidl) > pSpecial->cbOffset &&
        ILIsItemBoundary(m_pPidl, pSpecial->cbOffset))
    {
        if (LPITEMIDLIST folder = SHCloneSpecialIDList(NULL, pSpecial->idSpecialFolder, FALSE))
        {
            LPITEMIDLIST pidl = ILCombine(folder, (LPITEMIDLIST)((char*)m_pPidl + pSpecial->cbOffset));
            if (pidl)
            {
                ILFree(m_pPidl);
                m_pPidl = pidl;
                TRACE("Replaced pidl base with CSIDL %u up to %ub.\n", pSpecial->idSpecialFolder, pSpecial->cbOffset);
            }
            ILFree(folder);
        }
    }

    if (TRACE_ON(shell))
    {
#if (NTDDI_VERSION < NTDDI_LONGHORN)
        if (m_Header.dwFlags & SLDF_HAS_LOGO3ID)
        {
            hr = GetAdvertiseInfo(&sProduct, EXP_LOGO3_ID_SIG);
            if (SUCCEEDED(hr))
                TRACE("Product      -> %s\n", debugstr_w(sProduct));
        }
#endif
        if (m_Header.dwFlags & SLDF_HAS_DARWINID)
        {
            hr = GetAdvertiseInfo(&sComponent, EXP_DARWIN_ID_SIG);
            if (SUCCEEDED(hr))
                TRACE("Component    -> %s\n", debugstr_w(sComponent));
        }
    }

    if (m_Header.dwFlags & SLDF_RUNAS_USER)
        m_bRunAs = TRUE;
    else
        m_bRunAs = FALSE;

    TRACE("OK\n");

    pdump(m_pPidl);

    return S_OK;
}

/************************************************************************
 * Stream_WriteString
 *
 * Helper function for IPersistStream_Save. Writes a unicode string
 *  with terminating nul byte to a stream, preceded by the its length.
 */
static HRESULT Stream_WriteString(IStream* stm, LPCWSTR str)
{
    SIZE_T length;
    USHORT len;
    DWORD count;

    length = wcslen(str) + 1;
    if (length > MAXUSHORT)
    {
        return E_INVALIDARG;
    }

    len = (USHORT)length;
    HRESULT hr = stm->Write(&len, sizeof(len), &count);
    if (FAILED(hr))
        return hr;

    length *= sizeof(WCHAR);

    hr = stm->Write(str, (ULONG)length, &count);
    if (FAILED(hr))
        return hr;

    return S_OK;
}

/************************************************************************
 * Stream_WriteLocationInfo
 *
 * Writes the location info to a stream
 *
 * FIXME: One day we might want to write the network volume information
 *        and the final path.
 *        Figure out how Windows deals with unicode paths here.
 */
static HRESULT Stream_WriteLocationInfo(IStream* stm, LPCWSTR path,
        CShellLink::volume_info *volume) // FIXME: Write Unicode strings
{
    LOCAL_VOLUME_INFO *vol;
    LOCATION_INFO *loc;

    TRACE("%p %s %p\n", stm, debugstr_w(path), volume);

    /* figure out the size of everything */
    DWORD label_size = WideCharToMultiByte(CP_ACP, 0, volume->label, -1,
                                      NULL, 0, NULL, NULL);
    DWORD path_size = WideCharToMultiByte(CP_ACP, 0, path, -1,
                                     NULL, 0, NULL, NULL);
    DWORD volume_info_size = sizeof(*vol) + label_size;
    DWORD final_path_size = 1;
    DWORD total_size = sizeof(*loc) + volume_info_size + path_size + final_path_size;

    /* create pointers to everything */
    loc = static_cast<LOCATION_INFO *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, total_size));
    vol = (LOCAL_VOLUME_INFO*) &loc[1];
    LPSTR szLabel = (LPSTR) &vol[1];
    LPSTR szPath = &szLabel[label_size];
    LPSTR szFinalPath = &szPath[path_size];

    /* fill in the location information header */
    loc->dwTotalSize = total_size;
    loc->dwHeaderSize = sizeof(*loc);
    loc->dwFlags = 1;
    loc->dwVolTableOfs = sizeof(*loc);
    loc->dwLocalPathOfs = sizeof(*loc) + volume_info_size;
    loc->dwNetworkVolTableOfs = 0;
    loc->dwFinalPathOfs = sizeof(*loc) + volume_info_size + path_size;

    /* fill in the volume information */
    vol->dwSize = volume_info_size;
    vol->dwType = volume->type;
    vol->dwVolSerial = volume->serial;
    vol->dwVolLabelOfs = sizeof(*vol);

    /* copy in the strings */
    WideCharToMultiByte(CP_ACP, 0, volume->label, -1,
                         szLabel, label_size, NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, path, -1,
                         szPath, path_size, NULL, NULL);
    *szFinalPath = 0;

    ULONG count = 0;
    HRESULT hr = stm->Write(loc, total_size, &count);
    HeapFree(GetProcessHeap(), 0, loc);

    return hr;
}

/************************************************************************
 * IPersistStream_Save (IPersistStream)
 *
 * FIXME: makes assumptions about byte order
 */
HRESULT STDMETHODCALLTYPE CShellLink::Save(IStream *stm, BOOL fClearDirty)
{
    TRACE("%p %p %x\n", this, stm, fClearDirty);

    m_Header.dwSize = sizeof(m_Header);
    m_Header.clsid = CLSID_ShellLink;
    m_Header.dwReserved3 = m_Header.dwReserved2 = m_Header.wReserved1 = 0;

    /* Store target attributes */
    WIN32_FIND_DATAW wfd = {};
    WCHAR FsTarget[MAX_PATH];
    if (GetPath(FsTarget, _countof(FsTarget), NULL, 0) == S_OK)
        GetTargetData(m_pPidl, FsTarget, &wfd);
    m_Header.dwFileAttributes = wfd.dwFileAttributes;
    m_Header.ftCreationTime = wfd.ftCreationTime;
    m_Header.ftLastAccessTime = wfd.ftLastAccessTime;
    m_Header.ftLastWriteTime = wfd.ftLastWriteTime;
    m_Header.nFileSizeLow = wfd.nFileSizeLow;

    /*
     * Reset the flags: keep only the flags related to data blocks as they were
     * already set in accordance by the different mutator member functions.
     * The other flags will be determined now by the presence or absence of data.
     */
    UINT NT6SimpleFlags = 0x00040000 | 0x00400000 | 0x00800000 | 0x02000000;
    m_Header.dwFlags &= (SLDF_RUN_WITH_SHIMLAYER | SLDF_RUNAS_USER | SLDF_RUN_IN_SEPARATE |
                         SLDF_HAS_DARWINID | SLDF_FORCE_NO_LINKINFO | NT6SimpleFlags |
#if (NTDDI_VERSION < NTDDI_LONGHORN)
                         SLDF_HAS_LOGO3ID |
#endif
                         SLDF_HAS_EXP_ICON_SZ | SLDF_HAS_EXP_SZ);
    // TODO: When we will support Vista+ functionality, add other flags to this list.

    /* The stored strings are in UNICODE */
    m_Header.dwFlags |= SLDF_UNICODE;

    if (m_pPidl)
        m_Header.dwFlags |= SLDF_HAS_ID_LIST;
    if (m_sPath && *m_sPath && !(m_Header.dwFlags & SLDF_FORCE_NO_LINKINFO))
        m_Header.dwFlags |= SLDF_HAS_LINK_INFO;
    if (m_sDescription && *m_sDescription)
        m_Header.dwFlags |= SLDF_HAS_NAME;
    if (m_sPathRel && *m_sPathRel)
        m_Header.dwFlags |= SLDF_HAS_RELPATH;
    if (m_sWorkDir && *m_sWorkDir)
        m_Header.dwFlags |= SLDF_HAS_WORKINGDIR;
    if (m_sArgs && *m_sArgs)
        m_Header.dwFlags |= SLDF_HAS_ARGS;
    if (m_sIcoPath && *m_sIcoPath)
        m_Header.dwFlags |= SLDF_HAS_ICONLOCATION;
    if (m_bRunAs)
        m_Header.dwFlags |= SLDF_RUNAS_USER;

    /* Write the shortcut header */
    ULONG count;
    HRESULT hr = stm->Write(&m_Header, sizeof(m_Header), &count);
    if (FAILED(hr))
    {
        ERR("Write failed\n");
        return hr;
    }

    /* Save the data in order */

    if (m_pPidl)
    {
        hr = ILSaveToStream(stm, m_pPidl);
        if (FAILED(hr))
        {
            ERR("Failed to write PIDL\n");
            return hr;
        }
    }

    if (m_Header.dwFlags & SLDF_HAS_LINK_INFO)
    {
        hr = Stream_WriteLocationInfo(stm, m_sPath, &volume);
        if (FAILED(hr))
            return hr;
    }

    if (m_Header.dwFlags & SLDF_HAS_NAME)
    {
        hr = Stream_WriteString(stm, m_sDescription);
        if (FAILED(hr))
            return hr;
    }

    if (m_Header.dwFlags & SLDF_HAS_RELPATH)
    {
        hr = Stream_WriteString(stm, m_sPathRel);
        if (FAILED(hr))
            return hr;
    }

    if (m_Header.dwFlags & SLDF_HAS_WORKINGDIR)
    {
        hr = Stream_WriteString(stm, m_sWorkDir);
        if (FAILED(hr))
            return hr;
    }

    if (m_Header.dwFlags & SLDF_HAS_ARGS)
    {
        hr = Stream_WriteString(stm, m_sArgs);
        if (FAILED(hr))
            return hr;
    }

    if (m_Header.dwFlags & SLDF_HAS_ICONLOCATION)
    {
        hr = Stream_WriteString(stm, m_sIcoPath);
        if (FAILED(hr))
            return hr;
    }

    /*
     * Now save the data block list.
     *
     * NOTE that both advertised Product and Component are already saved
     * inside Logo3 and Darwin data blocks in the m_pDBList list, and the
     * m_Header.dwFlags is suitably initialized.
     */
    hr = SHWriteDataBlockList(stm, m_pDBList);
    if (FAILED(hr))
        return hr;

    /* Clear the dirty bit if requested */
    if (fClearDirty)
        m_bDirty = FALSE;

    return hr;
}

/************************************************************************
 * IPersistStream_GetSizeMax (IPersistStream)
 */
HRESULT STDMETHODCALLTYPE CShellLink::GetSizeMax(ULARGE_INTEGER *pcbSize)
{
    CComPtr<IStream> pStream;
    STATSTG stat;
    HRESULT hr;

    TRACE("(%p)\n", this);

    if (!pcbSize)
        return E_POINTER;
    pStream.Attach(SHCreateMemStream(NULL, 0));
    if (!pStream)
        return E_OUTOFMEMORY;
    hr = Save(pStream.p, FALSE);
    if (FAILED(hr))
        return hr;
    hr = pStream->Stat(&stat, STATFLAG_NONAME);
    if (FAILED(hr))
        return hr;
    pcbSize->QuadPart = stat.cbSize.QuadPart;
    return S_OK;
}

static BOOL SHELL_ExistsFileW(LPCWSTR path)
{
    if (INVALID_FILE_ATTRIBUTES == GetFileAttributesW(path))
        return FALSE;

    return TRUE;
}

/**************************************************************************
 *  ShellLink_UpdatePath
 *    update absolute path in sPath using relative path in sPathRel
 */
static HRESULT ShellLink_UpdatePath(LPCWSTR sPathRel, LPCWSTR path, LPCWSTR sWorkDir, LPWSTR* psPath)
{
    if (!path || !psPath)
        return E_INVALIDARG;

    if (!*psPath && sPathRel)
    {
        WCHAR buffer[2*MAX_PATH], abs_path[2*MAX_PATH];
        LPWSTR final = NULL;

        /* first try if [directory of link file] + [relative path] finds an existing file */

        DWORD cch = GetFullPathNameW(path, _countof(buffer), buffer, &final);
        if (!cch || cch >= _countof(buffer))
            *buffer = UNICODE_NULL;
        if (!final || !*buffer)
            final = buffer;

        *abs_path = '\0';

        if (SUCCEEDED(StringCchCopyW(final, _countof(buffer) - (final - buffer), sPathRel)) && SHELL_ExistsFileW(buffer))
        {
            cch = GetFullPathNameW(buffer, _countof(abs_path), abs_path, &final);
            if (!cch || cch >= _countof(abs_path))
                StringCchCopyW(abs_path, _countof(abs_path), buffer);
        }
        else
        {
            /* try if [working directory] + [relative path] finds an existing file */
            if (sWorkDir && SUCCEEDED(StringCchCopyW(buffer, _countof(buffer), sWorkDir)) &&
                PathAddBackslashW(buffer) && SUCCEEDED(StringCchCatW(buffer, _countof(buffer), sPathRel)) &&
                SHELL_ExistsFileW(buffer))
            {
                cch = GetFullPathNameW(buffer, _countof(abs_path), abs_path, &final);
                if (!cch || cch >= _countof(abs_path))
                    StringCchCopyW(abs_path, _countof(abs_path), buffer);
            }
        }

        /* FIXME: This is even not enough - not all shell links can be resolved using this algorithm. */
        if (!*abs_path && FAILED(StringCchCopyW(abs_path, _countof(abs_path), sPathRel)))
            return S_OK;

        *psPath = strdupW(abs_path);
        if (!*psPath)
            return E_OUTOFMEMORY;
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetPath(LPSTR pszFile, INT cchMaxPath, WIN32_FIND_DATAA *pfd, DWORD fFlags)
{
    HRESULT hr;
    LPWSTR pszFileW;
    WIN32_FIND_DATAW wfd;

    TRACE("(%p)->(pfile=%p len=%u find_data=%p flags=%u)(%s)\n",
          this, pszFile, cchMaxPath, pfd, fFlags, debugstr_w(m_sPath));

    /* Allocate a temporary UNICODE buffer */
    pszFileW = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, max(cchMaxPath, MAX_PATH) * sizeof(WCHAR));
    if (!pszFileW)
        return E_OUTOFMEMORY;

    /* Call the UNICODE function */
    hr = GetPath(pszFileW, cchMaxPath, &wfd, fFlags);

    /* Convert the file path back to ANSI */
    WideCharToMultiByte(CP_ACP, 0, pszFileW, -1,
                        pszFile, cchMaxPath, NULL, NULL);

    /* Free the temporary buffer */
    HeapFree(GetProcessHeap(), 0, pszFileW);

    if (pfd)
    {
        ZeroMemory(pfd, sizeof(*pfd));

        /* Copy the file data if a file path was returned */
        if (*pszFile)
        {
            DWORD len;

            /* Copy the fixed part */
            CopyMemory(pfd, &wfd, FIELD_OFFSET(WIN32_FIND_DATAA, cFileName));

            /* Convert the file names to ANSI */
            len = lstrlenW(wfd.cFileName);
            WideCharToMultiByte(CP_ACP, 0, wfd.cFileName, len + 1,
                                pfd->cFileName, sizeof(pfd->cFileName), NULL, NULL);
            len = lstrlenW(wfd.cAlternateFileName);
            WideCharToMultiByte(CP_ACP, 0, wfd.cAlternateFileName, len + 1,
                                pfd->cAlternateFileName, sizeof(pfd->cAlternateFileName), NULL, NULL);
        }
    }

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIDList(PIDLIST_ABSOLUTE *ppidl)
{
    TRACE("(%p)->(ppidl=%p)\n", this, ppidl);

    if (!m_pPidl)
    {
        *ppidl = NULL;
        return S_FALSE;
    }

    *ppidl = ILClone(m_pPidl);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetIDList(PCIDLIST_ABSOLUTE pidl)
{
    TRACE("(%p)->(pidl=%p)\n", this, pidl);
    return SetTargetFromPIDLOrPath(pidl, NULL);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetDescription(LPSTR pszName, INT cchMaxName)
{
    TRACE("(%p)->(%p len=%u)\n", this, pszName, cchMaxName);

    if (cchMaxName)
        *pszName = 0;

    if (m_sDescription)
        WideCharToMultiByte(CP_ACP, 0, m_sDescription, -1,
                             pszName, cchMaxName, NULL, NULL);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetDescription(LPCSTR pszName)
{
    TRACE("(%p)->(pName=%s)\n", this, pszName);

    HeapFree(GetProcessHeap(), 0, m_sDescription);
    m_sDescription = NULL;

    if (pszName)
    {
        m_sDescription = HEAP_strdupAtoW(GetProcessHeap(), 0, pszName);
        if (!m_sDescription)
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetWorkingDirectory(LPSTR pszDir, INT cchMaxPath)
{
    TRACE("(%p)->(%p len=%u)\n", this, pszDir, cchMaxPath);

    if (cchMaxPath)
        *pszDir = 0;

    if (m_sWorkDir)
        WideCharToMultiByte(CP_ACP, 0, m_sWorkDir, -1,
                             pszDir, cchMaxPath, NULL, NULL);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetWorkingDirectory(LPCSTR pszDir)
{
    TRACE("(%p)->(dir=%s)\n", this, pszDir);

    HeapFree(GetProcessHeap(), 0, m_sWorkDir);
    m_sWorkDir = NULL;

    if (pszDir)
    {
        m_sWorkDir = HEAP_strdupAtoW(GetProcessHeap(), 0, pszDir);
        if (!m_sWorkDir)
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetArguments(LPSTR pszArgs, INT cchMaxPath)
{
    TRACE("(%p)->(%p len=%u)\n", this, pszArgs, cchMaxPath);

    if (cchMaxPath)
        *pszArgs = 0;

    if (m_sArgs)
        WideCharToMultiByte(CP_ACP, 0, m_sArgs, -1,
                             pszArgs, cchMaxPath, NULL, NULL);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetArguments(LPCSTR pszArgs)
{
    TRACE("(%p)->(args=%s)\n", this, pszArgs);

    HeapFree(GetProcessHeap(), 0, m_sArgs);
    m_sArgs = NULL;

    if (pszArgs)
    {
        m_sArgs = HEAP_strdupAtoW(GetProcessHeap(), 0, pszArgs);
        if (!m_sArgs)
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetHotkey(WORD *pwHotkey)
{
    TRACE("(%p)->(%p)(0x%08x)\n", this, pwHotkey, m_Header.wHotKey);
    *pwHotkey = m_Header.wHotKey;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetHotkey(WORD wHotkey)
{
    TRACE("(%p)->(hotkey=%x)\n", this, wHotkey);

    m_Header.wHotKey = wHotkey;
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetShowCmd(INT *piShowCmd)
{
    TRACE("(%p)->(%p) %d\n", this, piShowCmd, m_Header.nShowCommand);
    *piShowCmd = m_Header.nShowCommand;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetShowCmd(INT iShowCmd)
{
    TRACE("(%p) %d\n", this, iShowCmd);

    m_Header.nShowCommand = iShowCmd;
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(LPSTR pszIconPath, INT cchIconPath, INT *piIcon)
{
    HRESULT hr;
    LPWSTR pszIconPathW;

    TRACE("(%p)->(%p len=%u iicon=%p)\n", this, pszIconPath, cchIconPath, piIcon);

    /* Allocate a temporary UNICODE buffer */
    pszIconPathW = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, cchIconPath * sizeof(WCHAR));
    if (!pszIconPathW)
        return E_OUTOFMEMORY;

    /* Call the UNICODE function */
    hr = GetIconLocation(pszIconPathW, cchIconPath, piIcon);

    /* Convert the file path back to ANSI */
    WideCharToMultiByte(CP_ACP, 0, pszIconPathW, -1,
                        pszIconPath, cchIconPath, NULL, NULL);

    /* Free the temporary buffer */
    HeapFree(GetProcessHeap(), 0, pszIconPathW);

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(UINT uFlags, PSTR pszIconFile, UINT cchMax, int *piIndex, UINT *pwFlags)
{
    HRESULT hr;
    LPWSTR pszIconFileW;

    TRACE("(%p)->(%u %p len=%u piIndex=%p pwFlags=%p)\n", this, uFlags, pszIconFile, cchMax, piIndex, pwFlags);

    /* Allocate a temporary UNICODE buffer */
    pszIconFileW = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, cchMax * sizeof(WCHAR));
    if (!pszIconFileW)
        return E_OUTOFMEMORY;

    /* Call the UNICODE function */
    hr = GetIconLocation(uFlags, pszIconFileW, cchMax, piIndex, pwFlags);

    /* Convert the file path back to ANSI */
    WideCharToMultiByte(CP_ACP, 0, pszIconFileW, -1,
                        pszIconFile, cchMax, NULL, NULL);

    /* Free the temporary buffer */
    HeapFree(GetProcessHeap(), 0, pszIconFileW);

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Extract(PCSTR pszFile, UINT nIconIndex, HICON *phiconLarge, HICON *phiconSmall, UINT nIconSize)
{
    TRACE("(%p)->(path=%s iicon=%u)\n", this, pszFile, nIconIndex);

    LPWSTR str = NULL;
    if (pszFile)
    {
        str = HEAP_strdupAtoW(GetProcessHeap(), 0, pszFile);
        if (!str)
            return E_OUTOFMEMORY;
    }

    HRESULT hr = Extract(str, nIconIndex, phiconLarge, phiconSmall, nIconSize);

    if (str)
        HeapFree(GetProcessHeap(), 0, str);

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetIconLocation(LPCSTR pszIconPath, INT iIcon)
{
    TRACE("(%p)->(path=%s iicon=%d)\n", this, pszIconPath, iIcon);

    LPWSTR str = NULL;
    if (pszIconPath)
    {
        str = HEAP_strdupAtoW(GetProcessHeap(), 0, pszIconPath);
        if (!str)
            return E_OUTOFMEMORY;
    }

    HRESULT hr = SetIconLocation(str, iIcon);

    if (str)
        HeapFree(GetProcessHeap(), 0, str);

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetRelativePath(LPCSTR pszPathRel, DWORD dwReserved)
{
    TRACE("(%p)->(path=%s %x)\n", this, pszPathRel, dwReserved);

    HeapFree(GetProcessHeap(), 0, m_sPathRel);
    m_sPathRel = NULL;

    if (pszPathRel)
    {
        m_sPathRel = HEAP_strdupAtoW(GetProcessHeap(), 0, pszPathRel);
        m_bDirty = TRUE;
    }

    return ShellLink_UpdatePath(m_sPathRel, m_sPath, m_sWorkDir, &m_sPath);
}

static LPWSTR
shelllink_get_msi_component_path(LPWSTR component)
{
    DWORD Result, sz = 0;

    Result = CommandLineFromMsiDescriptor(component, NULL, &sz);
    if (Result != ERROR_SUCCESS)
        return NULL;

    sz++;
    LPWSTR path = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, sz * sizeof(WCHAR));
    Result = CommandLineFromMsiDescriptor(component, path, &sz);
    if (Result != ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, path);
        path = NULL;
    }

    TRACE("returning %s\n", debugstr_w(path));

    return path;
}

static HRESULT CheckTarget(PWSTR Path)
{
    static const WCHAR Extensions[][5] = { L".pif", L".com", L".exe", L".bat", L".lnk", L".cmd" };
    DWORD Attributes, Error, OldMode;
    size_t Length;

    if ((PathGetDriveNumberW(Path) < 0 && !PathIsUNCW(Path)) || PathIsUNCServerW(Path) || PathIsUNCServerShareW(Path))
        return S_OK;

    SetThreadErrorMode(GetThreadErrorMode() | SEM_FAILCRITICALERRORS, &OldMode);
    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    Length = wcslen(Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES && Error == ERROR_FILE_NOT_FOUND &&
        !*PathFindExtensionW(Path) && Length + _countof(Extensions[0]) <= MAX_PATH)
    {
        for (UINT i = 0; i < _countof(Extensions) && Attributes == INVALID_FILE_ATTRIBUTES; i++)
        {
            StringCchCopyW(Path + Length, _countof(Extensions[0]), Extensions[i]);
            Attributes = GetFileAttributesW(Path);
        }
        if (Attributes == INVALID_FILE_ATTRIBUTES)
            Path[Length] = UNICODE_NULL;
    }
    SetThreadErrorMode(OldMode, NULL);
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        return S_OK;

    switch (Error)
    {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_DRIVE:
        case ERROR_INVALID_NAME:
        case ERROR_BAD_PATHNAME:
        case ERROR_BAD_NETPATH:
        case ERROR_BAD_NET_NAME:
        case ERROR_NETWORK_UNREACHABLE:
        case ERROR_HOST_UNREACHABLE:
            return S_FALSE;
        case ERROR_ACCESS_DENIED:
            return PathIsUNCW(Path) ? S_OK : E_ACCESSDENIED;
        default:
            return S_OK;
    }
}

static void ShowMissingTarget(HWND hwnd, PCWSTR Path)
{
    CStringW Text;
    WCHAR Message[512];

    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, ERROR_FILE_NOT_FOUND,
                        LANG_USER_DEFAULT, Message, _countof(Message), NULL))
    {
        Message[0] = UNICODE_NULL;
    }
    Text.Format(L"%s\n\n%s", Path, Message);
    MessageBoxW(hwnd, Text, NULL, MB_OK | MB_ICONERROR);
}

BOOL CShellLink::GetTargetPath(PWSTR Path)
{
    LPEXP_SZ_LINK Block = NULL;
    DWORD Length;

    if (m_Header.dwFlags & SLDF_HAS_EXP_SZ)
        Block = (LPEXP_SZ_LINK)SHFindDataBlock(m_pDBList, EXP_SZ_LINK_SIG);
    if (Block && Block->cbSize == sizeof(*Block))
    {
        WCHAR Raw[_countof(Block->szwTarget)];

        StringCchCopyNW(Raw, _countof(Raw), Block->szwTarget, _countof(Block->szwTarget) - 1);
        Length = ExpandEnvironmentStringsW(Raw, Path, MAX_PATH);
        if (Length > 1 && Length <= MAX_PATH)
            return TRUE;
    }
    if (m_pPidl)
        return SHGetPathFromIDListW(m_pPidl, Path) && *Path;
    return m_sPath && *m_sPath && SUCCEEDED(StringCchCopyW(Path, MAX_PATH, m_sPath));
}

/* How long a caller without a window waits for the target when it names no time of its own, in milliseconds */
#define LINK_RESOLVE_WAIT 3000

struct TARGET_CHECK
{
    volatile LONG References;
    HANDLE Done;
    HANDLE Token;
    HMODULE Module;
    CComHeapPtr<WCHAR> Stored, Relative, Link;
    WCHAR Path[MAX_PATH];
    BOOL Moved;
    HRESULT Result;

    void Run()
    {
        WCHAR Other[MAX_PATH];
        LPWSTR Beside = NULL;

        Result = CheckTarget(Path);
        /* TODO: search for the moved target and offer to delete the shortcut */
        if (Result != S_FALSE)
            return;
        Moved = Stored && SUCCEEDED(StringCchCopyW(Other, _countof(Other), Stored)) && !PathIsRelativeW(Other) &&
                CheckTarget(Other) == S_OK;
        if (!Moved && Relative && Link)
        {
            ShellLink_UpdatePath(Relative, Link, NULL, &Beside);
            Moved = Beside && SUCCEEDED(StringCchCopyW(Other, _countof(Other), Beside)) && !PathIsRelativeW(Other) &&
                    CheckTarget(Other) == S_OK;
            HeapFree(GetProcessHeap(), 0, Beside);
        }
        if (Moved)
            StringCchCopyW(Path, _countof(Path), Other);
    }

    void Release()
    {
        LONG Left = InterlockedDecrement(&References);

        ATLASSERT(Left >= 0);
        if (Left)
            return;
        if (Done)
            CloseHandle(Done);
        if (Token)
            CloseHandle(Token);
        delete this;
    }
};

static DWORD WINAPI TargetCheckThread(LPVOID Parameter)
{
    TARGET_CHECK *Check = (TARGET_CHECK *)Parameter;
    HMODULE Module = Check->Module;

    if (!Check->Token || SetThreadToken(NULL, Check->Token))
        Check->Run();
    SetEvent(Check->Done);
    Check->Release();
    FreeLibraryAndExitThread(Module, 0);
}

/* FALSE when the time ran out: the check then belongs to its thread */
static BOOL RunInTime(TARGET_CHECK *Check, DWORD Limit)
{
    HANDLE Thread;

    if (Limit == INFINITE ||
        (!LntIsSlowPath(Check->Path) && !(Check->Stored && LntIsSlowPath(Check->Stored)) &&
         !(Check->Relative && Check->Link && LntIsSlowPath(Check->Link))))
    {
        Check->Run();
        return TRUE;
    }
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_IMPERSONATE, TRUE, &Check->Token))
    {
        Check->Token = NULL;
        if (GetLastError() != ERROR_NO_TOKEN)
            return TRUE;
    }
    Check->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Check->Done ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)TargetCheckThread, &Check->Module))
    {
        Check->Result = E_OUTOFMEMORY;
        return TRUE;
    }
    InterlockedIncrement(&Check->References);
    Thread = CreateThread(NULL, 0, TargetCheckThread, Check, 0, NULL);
    if (!Thread)
    {
        FreeLibrary(Check->Module);
        Check->Release();
        Check->Result = E_OUTOFMEMORY;
        return TRUE;
    }
    CloseHandle(Thread);
    return WaitForSingleObject(Check->Done, Limit) == WAIT_OBJECT_0;
}

HRESULT CShellLink::ResolveTarget(PWSTR Path, DWORD Limit)
{
    WCHAR Current[MAX_PATH];
    TARGET_CHECK *Check;
    BOOL Moved = FALSE;
    HRESULT hr;

    if (!GetTargetPath(Path))
        return S_OK;

    Check = new TARGET_CHECK();
    if (!Check)
        return E_OUTOFMEMORY;
    Check->References = 1;
    Check->Result = E_ACCESSDENIED;
    hr = StringCchCopyW(Check->Path, _countof(Check->Path), Path);
    if (SUCCEEDED(hr) && m_sPath && (m_Header.dwFlags & SLDF_HAS_LINK_INFO))
        hr = SHStrDupW(m_sPath, &Check->Stored);
    if (SUCCEEDED(hr) && m_sPathRel && m_sLinkPath)
        hr = SHStrDupW(m_sPathRel, &Check->Relative);
    if (SUCCEEDED(hr) && Check->Relative)
        hr = SHStrDupW(m_sLinkPath, &Check->Link);
    if (SUCCEEDED(hr) && !RunInTime(Check, Limit))
    {
        hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    else if (SUCCEEDED(hr))
    {
        hr = Check->Result;
        Moved = Check->Moved;
        ATLASSERT(!Moved || hr == S_FALSE);
        StringCchCopyW(Path, MAX_PATH, Check->Path);
    }
    Check->Release();

    if (Moved)
    {
        m_Header.dwFlags &= ~SLDF_HAS_EXP_SZ;
        RemoveDataBlock(EXP_SZ_LINK_SIG);
        return SetTargetFromPIDLOrPath(NULL, Path);
    }
    if (hr == S_OK && (m_Header.dwFlags & SLDF_HAS_EXP_SZ) && !PathIsRelativeW(Path) &&
        (!m_pPidl || !SHGetPathFromIDListW(m_pPidl, Current) || lstrcmpiW(Current, Path)))
    {
        return SetTargetFromPIDLOrPath(NULL, Path);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Resolve(HWND hwnd, DWORD fFlags)
{
    DWORD Limit = HIWORD(fFlags);

    if (!(fFlags & SLR_NO_UI))
        Limit = INFINITE;
    else if (!Limit || Limit == 0xFFFF)
        Limit = LINK_RESOLVE_WAIT;
    return ResolveInTime(hwnd, fFlags, Limit);
}

HRESULT CShellLink::ResolveInTime(HWND hwnd, DWORD fFlags, DWORD Limit)
{
    HRESULT hr = S_OK;
    BOOL bSuccess;

    TRACE("(%p)->(hwnd=%p flags=%x)\n", this, hwnd, fFlags);

    /* FIXME: use IResolveShellLink interface? */

    // FIXME: See InvokeCommand().

#if (NTDDI_VERSION < NTDDI_LONGHORN)
    // NOTE: For Logo3 (EXP_LOGO3_ID_SIG), check also for SHRestricted(REST_NOLOGO3CHANNELNOTIFY)
    if (m_Header.dwFlags & SLDF_HAS_LOGO3ID)
    {
        FIXME("Logo3 links are not supported yet!\n");
        return E_FAIL;
    }
#endif

    /* Resolve Darwin (MSI) target */
    if (m_Header.dwFlags & SLDF_HAS_DARWINID)
    {
        LPWSTR component = NULL;
        hr = GetAdvertiseInfo(&component, EXP_DARWIN_ID_SIG);
        if (FAILED(hr))
            return E_FAIL;

        /* Clear the cached path */
        HeapFree(GetProcessHeap(), 0, m_sPath);
        m_sPath = shelllink_get_msi_component_path(component);
        if (!m_sPath)
            return E_FAIL;
    }

    if (!m_sPath && m_pPidl)
    {
        WCHAR buffer[MAX_PATH];

        bSuccess = SHGetPathFromIDListW(m_pPidl, buffer);
        if (bSuccess && *buffer)
        {
            m_sPath = strdupW(buffer);
            if (!m_sPath)
                return E_OUTOFMEMORY;

            m_bDirty = TRUE;
        }
        else
        {
            hr = S_OK;    /* don't report an error occurred while just caching information */
        }
    }

    // FIXME: Strange to do that here...
    if (!m_sIcoPath && m_sPath)
    {
        m_sIcoPath = strdupW(m_sPath);
        if (!m_sIcoPath)
            return E_OUTOFMEMORY;

        m_Header.nIconIndex = 0;
        m_bDirty = TRUE;
    }

    if (hr != S_OK || (m_Header.dwFlags & SLDF_HAS_DARWINID))
        return hr;

    WCHAR Target[MAX_PATH];
    hr = ResolveTarget(Target, Limit);
    if (hr == S_FALSE && !(fFlags & SLR_NO_UI))
        ShowMissingTarget(hwnd, Target);
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetPath(LPCSTR pszFile)
{
    TRACE("(%p)->(path=%s)\n", this, pszFile);

    if (!pszFile)
        return E_INVALIDARG;

    LPWSTR str = HEAP_strdupAtoW(GetProcessHeap(), 0, pszFile);
    if (!str)
        return E_OUTOFMEMORY;

    HRESULT hr = SetPath(str);
    HeapFree(GetProcessHeap(), 0, str);

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetPath(LPWSTR pszFile, INT cchMaxPath, WIN32_FIND_DATAW *pfd, DWORD fFlags)
{
    WCHAR buffer[MAX_PATH];

    TRACE("(%p)->(pfile=%p len=%u find_data=%p flags=%u)(%s)\n",
          this, pszFile, cchMaxPath, pfd, fFlags, debugstr_w(m_sPath));

    if (cchMaxPath)
        *pszFile = 0;
    // FIXME: What if cchMaxPath == 0 , or pszFile == NULL ??

    // FIXME: What about Darwin??

    /*
     * Retrieve the path to the target from the PIDL (if we have one).
     * NOTE: Do NOT use the cached path (m_sPath from link info).
     */
    if (m_pPidl && SHGetPathFromIDListW(m_pPidl, buffer))
    {
        if (fFlags & SLGP_SHORTPATH)
            GetShortPathNameW(buffer, buffer, _countof(buffer));
        // FIXME: Add support for SLGP_UNCPRIORITY
    }
    else
    {
        *buffer = 0;
    }

    /* If we have a FindData structure, initialize it */
    if (pfd)
    {
        ZeroMemory(pfd, sizeof(*pfd));

        /* Copy the file data if the target is a file path */
        if (*buffer)
        {
            pfd->dwFileAttributes = m_Header.dwFileAttributes;
            pfd->ftCreationTime   = m_Header.ftCreationTime;
            pfd->ftLastAccessTime = m_Header.ftLastAccessTime;
            pfd->ftLastWriteTime  = m_Header.ftLastWriteTime;
            pfd->nFileSizeHigh    = 0;
            pfd->nFileSizeLow     = m_Header.nFileSizeLow;

            /*
             * Build temporarily a short path in pfd->cFileName (of size MAX_PATH),
             * then extract and store the short file name in pfd->cAlternateFileName.
             */
            if (!LntIsSlowPath(buffer))
            {
                GetShortPathNameW(buffer, pfd->cFileName, _countof(pfd->cFileName));
                lstrcpynW(pfd->cAlternateFileName,
                          PathFindFileNameW(pfd->cFileName),
                          _countof(pfd->cAlternateFileName));
            }

            /* Now extract and store the long file name in pfd->cFileName */
            lstrcpynW(pfd->cFileName,
                      PathFindFileNameW(buffer),
                      _countof(pfd->cFileName));
        }
    }

    /* Finally check if we have a raw path the user actually wants to retrieve */
    if ((fFlags & SLGP_RAWPATH) && (m_Header.dwFlags & SLDF_HAS_EXP_SZ))
    {
        /* Search for a target environment block */
        LPEXP_SZ_LINK pInfo;
        pInfo = (LPEXP_SZ_LINK)SHFindDataBlock(m_pDBList, EXP_SZ_LINK_SIG);
        if (pInfo && (pInfo->cbSize == sizeof(*pInfo)))
            lstrcpynW(buffer, pInfo->szwTarget, cchMaxPath);
    }

    /* For diagnostics purposes only... */
    // NOTE: SLGP_UNCPRIORITY is unsupported
    fFlags &= ~(SLGP_RAWPATH | SLGP_SHORTPATH);
    if (fFlags) FIXME("(%p): Unsupported flags %lu\n", this, fFlags);

    /* Copy the data back to the user */
    if (*buffer)
        lstrcpynW(pszFile, buffer, cchMaxPath);

    return (*buffer ? S_OK : S_FALSE);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetDescription(LPWSTR pszName, INT cchMaxName)
{
    TRACE("(%p)->(%p len=%u)\n", this, pszName, cchMaxName);

    *pszName = 0;
    if (m_sDescription)
        lstrcpynW(pszName, m_sDescription, cchMaxName);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetDescription(LPCWSTR pszName)
{
    TRACE("(%p)->(desc=%s)\n", this, debugstr_w(pszName));

    HeapFree(GetProcessHeap(), 0, m_sDescription);
    m_sDescription = NULL;

    if (pszName)
    {
        m_sDescription = strdupW(pszName);
        if (!m_sDescription)
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetWorkingDirectory(LPWSTR pszDir, INT cchMaxPath)
{
    TRACE("(%p)->(%p len %u)\n", this, pszDir, cchMaxPath);

    if (cchMaxPath)
        *pszDir = 0;

    if (m_sWorkDir)
        lstrcpynW(pszDir, m_sWorkDir, cchMaxPath);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetWorkingDirectory(LPCWSTR pszDir)
{
    TRACE("(%p)->(dir=%s)\n", this, debugstr_w(pszDir));

    HeapFree(GetProcessHeap(), 0, m_sWorkDir);
    m_sWorkDir = NULL;

    if (pszDir)
    {
        m_sWorkDir = strdupW(pszDir);
        if (!m_sWorkDir)
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetArguments(LPWSTR pszArgs, INT cchMaxPath)
{
    TRACE("(%p)->(%p len=%u)\n", this, pszArgs, cchMaxPath);

    if (cchMaxPath)
        *pszArgs = 0;

    if (m_sArgs)
        lstrcpynW(pszArgs, m_sArgs, cchMaxPath);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetArguments(LPCWSTR pszArgs)
{
    TRACE("(%p)->(args=%s)\n", this, debugstr_w(pszArgs));

    HeapFree(GetProcessHeap(), 0, m_sArgs);
    m_sArgs = NULL;

    if (pszArgs)
    {
        m_sArgs = strdupW(pszArgs);
        if (!m_sArgs)
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(LPWSTR pszIconPath, INT cchIconPath, INT *piIcon)
{
    TRACE("(%p)->(%p len=%u iicon=%p)\n", this, pszIconPath, cchIconPath, piIcon);

    if (cchIconPath)
        *pszIconPath = 0;

    *piIcon = 0;

    /* Update the original icon path location */
    if (m_Header.dwFlags & SLDF_HAS_EXP_ICON_SZ)
    {
        WCHAR szPath[MAX_PATH];

        /* Search for an icon environment block */
        LPEXP_SZ_LINK pInfo;
        pInfo = (LPEXP_SZ_LINK)SHFindDataBlock(m_pDBList, EXP_SZ_ICON_SIG);
        if (pInfo && (pInfo->cbSize == sizeof(*pInfo)))
        {
            SHExpandEnvironmentStringsW(pInfo->szwTarget, szPath, _countof(szPath));

            m_Header.dwFlags &= ~SLDF_HAS_ICONLOCATION;
            HeapFree(GetProcessHeap(), 0, m_sIcoPath);

            m_sIcoPath = strdupW(szPath);
            if (!m_sIcoPath)
                return E_OUTOFMEMORY;

            m_Header.dwFlags |= SLDF_HAS_ICONLOCATION;

            m_bDirty = TRUE;
        }
    }

    *piIcon = m_Header.nIconIndex;

    if (m_sIcoPath)
        lstrcpynW(pszIconPath, m_sIcoPath, cchIconPath);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(UINT uFlags, PWSTR pszIconFile, UINT cchMax, int *piIndex, UINT *pwFlags)
{
    HRESULT hr;

    pszIconFile[0] = UNICODE_NULL;

    /*
     * It is possible for a shell link to point to another shell link,
     * and in particular there is the possibility to point to itself.
     * Now, suppose we ask such a link to retrieve its associated icon.
     * This function would be called, and due to COM would be called again
     * recursively. To solve this issue, we forbid calling GetIconLocation()
     * with GIL_FORSHORTCUT set in uFlags, as done by Windows (shown by tests).
     */
    if (uFlags & GIL_FORSHORTCUT)
        return E_INVALIDARG;

    /*
     * Now, we set GIL_FORSHORTCUT so that: i) we allow the icon extractor
     * of the target to give us a suited icon, and ii) we protect ourselves
     * against recursive call.
     */
    uFlags |= GIL_FORSHORTCUT;

    if (uFlags & GIL_DEFAULTICON)
        return S_FALSE;

    if (!m_bExtractIconChosen)
    {
        WCHAR szIconFile[MAX_PATH];
        INT iIndex;

        hr = GetIconLocation(szIconFile, _countof(szIconFile), &iIndex);
        if (SUCCEEDED(hr) && szIconFile[0] != UNICODE_NULL)
        {
            hr = SHStrDupW(szIconFile, &m_pszExtractIconFile);
            if (FAILED(hr))
                return hr;
            m_iExtractIconIndex = iIndex;
        }
        else
        {
            hr = SHELL_GetUIObjectOfAbsoluteItem(NULL, m_pPidl, IID_PPV_ARG(IExtractIconW, &m_pTargetExtractIcon));
            if (FAILED_UNEXPECTEDLY(hr))
                return hr;
        }
        m_bExtractIconChosen = TRUE;
    }

    if (m_pTargetExtractIcon)
    {
        hr = m_pTargetExtractIcon->GetIconLocation(uFlags, pszIconFile, cchMax, piIndex, pwFlags);
        if (FAILED_UNEXPECTEDLY(hr))
            return hr;
        return S_OK;
    }

    hr = StringCchCopyW(pszIconFile, cchMax, m_pszExtractIconFile);
    if (FAILED(hr))
        return hr;
    *piIndex = m_iExtractIconIndex;
    *pwFlags = GIL_PERINSTANCE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE
CShellLink::Extract(PCWSTR pszFile, UINT nIconIndex, HICON *phiconLarge, HICON *phiconSmall, UINT nIconSize)
{
    HRESULT hr = NOERROR;
    UINT cxyLarge = LOWORD(nIconSize), cxySmall = HIWORD(nIconSize);

    if (m_pTargetExtractIcon)
        return m_pTargetExtractIcon->Extract(pszFile, nIconIndex, phiconLarge, phiconSmall, nIconSize);

    if (phiconLarge)
    {
        *phiconLarge = NULL;
        PrivateExtractIconsW(pszFile, nIconIndex, cxyLarge, cxyLarge, phiconLarge, NULL, 1, 0);

        if (*phiconLarge == NULL)
            hr = S_FALSE;
    }

    if (phiconSmall)
    {
        *phiconSmall = NULL;
        PrivateExtractIconsW(pszFile, nIconIndex, cxySmall, cxySmall, phiconSmall, NULL, 1, 0);

        if (*phiconSmall == NULL)
            hr = S_FALSE;
    }

    if (hr == S_FALSE)
    {
        if (phiconLarge && *phiconLarge)
        {
            DestroyIcon(*phiconLarge);
            *phiconLarge = NULL;
        }
        if (phiconSmall && *phiconSmall)
        {
            DestroyIcon(*phiconSmall);
            *phiconSmall = NULL;
        }
    }

    return hr;
}

#if 0
/* Extends the functionality of PathUnExpandEnvStringsW */
BOOL PathFullyUnExpandEnvStringsW(
    _In_  LPCWSTR pszPath,
    _Out_ LPWSTR  pszBuf,
    _In_  UINT    cchBuf)
{
    BOOL Ret = FALSE; // Set to TRUE as soon as PathUnExpandEnvStrings starts unexpanding.
    BOOL res;
    LPCWSTR p;

    // *pszBuf = L'\0';
    while (*pszPath && cchBuf > 0)
    {
        /* Attempt unexpanding the path */
        res = PathUnExpandEnvStringsW(pszPath, pszBuf, cchBuf);
        if (!res)
        {
            /* The unexpansion failed. Try to find a path delimiter. */
            p = wcspbrk(pszPath, L" /\\:*?\"<>|%");
            if (!p) /* None found, we will copy the remaining path */
                p = pszPath + wcslen(pszPath);
            else    /* Found one, we will copy the delimiter and skip it */
                ++p;
            /* If we overflow, we cannot unexpand more, so return FALSE */
            if (p - pszPath >= cchBuf)
                return FALSE; // *pszBuf = L'\0';

            /* Copy the untouched portion of path up to the delimiter, included */
            wcsncpy(pszBuf, pszPath, p - pszPath);
            pszBuf[p - pszPath] = L'\0'; // NULL-terminate

            /* Advance the pointers and decrease the remaining buffer size */
            cchBuf -= (p - pszPath);
            pszBuf += (p - pszPath);
            pszPath += (p - pszPath);
        }
        else
        {
            /*
             * The unexpansion succeeded. Skip the unexpanded part by trying
             * to find where the original path and the unexpanded string
             * become different.
             * NOTE: An alternative(?) would be to stop also at the last
             * path delimiter encountered in the loop (i.e. would be the
             * first path delimiter in the strings).
             */
            LPWSTR q;

            /*
             * The algorithm starts at the end of the strings and loops back
             * while the characters are equal, until it finds a discrepancy.
             */
            p = pszPath + wcslen(pszPath);
            q = pszBuf + wcslen(pszBuf); // This wcslen should be < cchBuf
            while ((*p == *q) && (p > pszPath) && (q > pszBuf))
            {
                --p; --q;
            }
            /* Skip discrepancy */
            ++p; ++q;

            /* Advance the pointers and decrease the remaining buffer size */
            cchBuf -= (q - pszBuf);
            pszBuf = q;
            pszPath = p;

            Ret = TRUE;
        }
    }

    return Ret;
}
#endif

HRESULT STDMETHODCALLTYPE CShellLink::SetIconLocation(LPCWSTR pszIconPath, INT iIcon)
{
    HRESULT hr = E_FAIL;
    WCHAR szIconPath[MAX_PATH];

    TRACE("(%p)->(path=%s iicon=%d)\n", this, debugstr_w(pszIconPath), iIcon);

    if (pszIconPath)
    {
        /*
         * Check whether the user-given file path contains unexpanded
         * environment variables. If so, create a target environment block.
         * Note that in this block we will store the user-given path.
         * It will contain the unexpanded environment variables, but
         * it can also contain already expanded path that the user does
         * not want to see them unexpanded (e.g. so that they always
         * refer to the same place even if the would-be corresponding
         * environment variable could change).
         */
#ifdef ICON_LINK_WINDOWS_COMPAT
        /* Try to fully unexpand the icon path */
        // if (PathFullyUnExpandEnvStringsW(pszIconPath, szIconPath, _countof(szIconPath)))
        BOOL bSuccess = PathUnExpandEnvStringsW(pszIconPath, szIconPath, _countof(szIconPath));
        if (bSuccess && wcscmp(pszIconPath, szIconPath) != 0)
#else
        /*
         * In some situations, described in http://stackoverflow.com/questions/2976489/ishelllinkseticonlocation-translates-my-icon-path-into-program-files-which-i
         * the result of PathUnExpandEnvStringsW() could be wrong, and instead
         * one would have to store the actual provided icon location path, while
         * creating an icon environment block ONLY if that path already contains
         * environment variables. This is what the present case is trying to implement.
         */
        SHExpandEnvironmentStringsW(pszIconPath, szIconPath, _countof(szIconPath));
        if (wcscmp(pszIconPath, szIconPath) != 0)
#endif
        {
            /*
             * The user-given file path contains unexpanded environment
             * variables, so we need an icon environment block.
             */
            EXP_SZ_LINK buffer;
            LPEXP_SZ_LINK pInfo;

#ifdef ICON_LINK_WINDOWS_COMPAT
            /* Make pszIconPath point to the unexpanded path */
            LPCWSTR pszOrgIconPath = pszIconPath;
            pszIconPath = szIconPath;
#endif
            pInfo = (LPEXP_SZ_LINK)SHFindDataBlock(m_pDBList, EXP_SZ_ICON_SIG);
            if (pInfo)
            {
                /* Make sure that the size of the structure is valid */
                if (pInfo->cbSize != sizeof(*pInfo))
                {
                    ERR("Ooops. This structure is not as expected...\n");

                    /* Invalid structure, remove it altogether */
                    m_Header.dwFlags &= ~SLDF_HAS_EXP_ICON_SZ;
                    RemoveDataBlock(EXP_SZ_ICON_SIG);

                    /* Reset the pointer and go use the static buffer */
                    pInfo = NULL;
                }
            }
            if (!pInfo)
            {
                /* Use the static buffer */
                pInfo = &buffer;
                buffer.cbSize = sizeof(buffer);
                buffer.dwSignature = EXP_SZ_ICON_SIG;
            }

            lstrcpynW(pInfo->szwTarget, pszIconPath, _countof(pInfo->szwTarget));
            WideCharToMultiByte(CP_ACP, 0, pszIconPath, -1,
                                pInfo->szTarget, _countof(pInfo->szTarget), NULL, NULL);

            hr = S_OK;
            if (pInfo == &buffer)
                hr = AddDataBlock(pInfo);
            if (hr == S_OK)
                m_Header.dwFlags |= SLDF_HAS_EXP_ICON_SZ;

#ifdef ICON_LINK_WINDOWS_COMPAT
            /* Set pszIconPath back to the original one */
            pszIconPath = pszOrgIconPath;
#else
            /* Now, make pszIconPath point to the expanded path */
            pszIconPath = szIconPath;
#endif
        }
        else
        {
            /*
             * The user-given file path does not contain unexpanded environment
             * variables, so we need to remove any icon environment block.
             */
            m_Header.dwFlags &= ~SLDF_HAS_EXP_ICON_SZ;
            RemoveDataBlock(EXP_SZ_ICON_SIG);

            /* pszIconPath points to the user path */
        }
    }

#ifdef ICON_LINK_WINDOWS_COMPAT
    /* Store the original icon path location (may contain unexpanded environment strings) */
#endif
    if (pszIconPath)
    {
        m_Header.dwFlags &= ~SLDF_HAS_ICONLOCATION;
        HeapFree(GetProcessHeap(), 0, m_sIcoPath);

        m_sIcoPath = strdupW(pszIconPath);
        if (!m_sIcoPath)
            return E_OUTOFMEMORY;

        m_Header.dwFlags |= SLDF_HAS_ICONLOCATION;
    }
    else
    {
        m_Header.dwFlags &= ~(SLDF_HAS_ICONLOCATION | SLDF_HAS_EXP_ICON_SZ);
        RemoveDataBlock(EXP_SZ_ICON_SIG);
        HeapFree(GetProcessHeap(), 0, m_sIcoPath);
        m_sIcoPath = NULL;
    }

    hr = S_OK;

    m_Header.nIconIndex = iIcon;
    m_bDirty = TRUE;

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetRelativePath(LPCWSTR pszPathRel, DWORD dwReserved)
{
    TRACE("(%p)->(path=%s %x)\n", this, debugstr_w(pszPathRel), dwReserved);

    HeapFree(GetProcessHeap(), 0, m_sPathRel);
    m_sPathRel = NULL;

    if (pszPathRel)
    {
        m_sPathRel = strdupW(pszPathRel);
        if (!m_sPathRel)
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;

    return ShellLink_UpdatePath(m_sPathRel, m_sPath, m_sWorkDir, &m_sPath);
}

static LPWSTR GetAdvertisedArg(LPCWSTR str)
{
    if (!str)
        return NULL;

    LPCWSTR p = wcschr(str, L':');
    if (!p)
        return NULL;

    DWORD len = p - str;
    LPWSTR ret = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, sizeof(WCHAR) * (len + 1));
    if (!ret)
        return ret;

    memcpy(ret, str, sizeof(WCHAR)*len);
    ret[len] = 0;
    return ret;
}

HRESULT CShellLink::WriteAdvertiseInfo(LPCWSTR string, DWORD dwSig)
{
    EXP_DARWIN_LINK buffer;
    LPEXP_DARWIN_LINK pInfo;

    if (   (dwSig != EXP_DARWIN_ID_SIG)
#if (NTDDI_VERSION < NTDDI_LONGHORN)
        && (dwSig != EXP_LOGO3_ID_SIG)
#endif
        )
    {
        return E_INVALIDARG;
    }

    if (!string)
        return S_FALSE;

    pInfo = (LPEXP_DARWIN_LINK)SHFindDataBlock(m_pDBList, dwSig);
    if (pInfo)
    {
        /* Make sure that the size of the structure is valid */
        if (pInfo->dbh.cbSize != sizeof(*pInfo))
        {
            ERR("Ooops. This structure is not as expected...\n");

            /* Invalid structure, remove it altogether */
            if (dwSig == EXP_DARWIN_ID_SIG)
                m_Header.dwFlags &= ~SLDF_HAS_DARWINID;
#if (NTDDI_VERSION < NTDDI_LONGHORN)
            else if (dwSig == EXP_LOGO3_ID_SIG)
                m_Header.dwFlags &= ~SLDF_HAS_LOGO3ID;
#endif
            RemoveDataBlock(dwSig);

            /* Reset the pointer and go use the static buffer */
            pInfo = NULL;
        }
    }
    if (!pInfo)
    {
        /* Use the static buffer */
        pInfo = &buffer;
        buffer.dbh.cbSize = sizeof(buffer);
        buffer.dbh.dwSignature = dwSig;
    }

    lstrcpynW(pInfo->szwDarwinID, string, _countof(pInfo->szwDarwinID));
    WideCharToMultiByte(CP_ACP, 0, string, -1,
                        pInfo->szDarwinID, _countof(pInfo->szDarwinID), NULL, NULL);

    HRESULT hr = S_OK;
    if (pInfo == &buffer)
        hr = AddDataBlock(pInfo);
    if (hr == S_OK)
    {
        if (dwSig == EXP_DARWIN_ID_SIG)
            m_Header.dwFlags |= SLDF_HAS_DARWINID;
#if (NTDDI_VERSION < NTDDI_LONGHORN)
        else if (dwSig == EXP_LOGO3_ID_SIG)
            m_Header.dwFlags |= SLDF_HAS_LOGO3ID;
#endif
    }

    return hr;
}

HRESULT CShellLink::SetAdvertiseInfo(LPCWSTR str)
{
    HRESULT hr;
    LPCWSTR szComponent = NULL, szProduct = NULL, p;
    INT len;
    GUID guid;
    WCHAR szGuid[38+1];

    /**/sProduct = sComponent = NULL;/**/

    while (str[0])
    {
        /* each segment must start with two colons */
        if (str[0] != ':' || str[1] != ':')
            return E_FAIL;

        /* the last segment is just two colons */
        if (!str[2])
            break;
        str += 2;

        /* there must be a colon straight after a guid */
        p = wcschr(str, L':');
        if (!p)
            return E_FAIL;
        len = p - str;
        if (len != 38)
            return E_FAIL;

        /* get the guid, and check if it's validly formatted */
        memcpy(szGuid, str, sizeof(WCHAR)*len);
        szGuid[len] = 0;

        hr = CLSIDFromString(szGuid, &guid);
        if (hr != S_OK)
            return hr;
        str = p + 1;

        /* match it up to a guid that we care about */
        if (IsEqualGUID(guid, SHELL32_AdvtShortcutComponent) && !szComponent)
            szComponent = str; /* Darwin */
        else if (IsEqualGUID(guid, SHELL32_AdvtShortcutProduct) && !szProduct)
            szProduct = str;   /* Logo3  */
        else
            return E_FAIL;

        /* skip to the next field */
        str = wcschr(str, L':');
        if (!str)
            return E_FAIL;
    }

    /* we have to have a component for an advertised shortcut */
    if (!szComponent)
        return E_FAIL;

    szComponent = GetAdvertisedArg(szComponent);
    szProduct = GetAdvertisedArg(szProduct);

    hr = WriteAdvertiseInfo(szComponent, EXP_DARWIN_ID_SIG);
    // if (FAILED(hr))
        // return hr;
#if (NTDDI_VERSION < NTDDI_LONGHORN)
    hr = WriteAdvertiseInfo(szProduct, EXP_LOGO3_ID_SIG);
    // if (FAILED(hr))
        // return hr;
#endif

    HeapFree(GetProcessHeap(), 0, (PVOID)szComponent);
    HeapFree(GetProcessHeap(), 0, (PVOID)szProduct);

    if (TRACE_ON(shell))
    {
        GetAdvertiseInfo(&sComponent, EXP_DARWIN_ID_SIG);
        TRACE("Component = %s\n", debugstr_w(sComponent));
#if (NTDDI_VERSION < NTDDI_LONGHORN)
        GetAdvertiseInfo(&sProduct, EXP_LOGO3_ID_SIG);
        TRACE("Product = %s\n", debugstr_w(sProduct));
#endif
    }

    return S_OK;
}

HRESULT CShellLink::SetTargetFromPIDLOrPath(LPCITEMIDLIST pidl, LPCWSTR pszFile)
{
    HRESULT hr = S_OK;
    LPITEMIDLIST pidlNew = NULL;
    WCHAR szPath[MAX_PATH];

    /*
     * Not both 'pidl' and 'pszFile' should be set.
     * But either one or both can be NULL.
     */
    if (pidl && pszFile)
        return E_FAIL;

    if (pidl)
    {
        /* Clone the PIDL */
        pidlNew = ILClone(pidl);
        if (!pidlNew)
            return E_FAIL;
    }
    else if (pszFile)
    {
        /* Build a PIDL for this path target */
        hr = SHILCreateFromPathW(pszFile, &pidlNew, NULL);
        if (FAILED(hr))
        {
            /* This failed, try to resolve the path, then create a simple PIDL */

            StringCchCopyW(szPath, _countof(szPath), pszFile);
            PathResolveW(szPath, NULL, PRF_TRYPROGRAMEXTENSIONS);

            LPCWSTR pszAfterRoot = PathSkipRootW(szPath);
            if (wcschr(pszAfterRoot ? pszAfterRoot : szPath, L':'))
            {
                hr = E_INVALIDARG;
                szPath[0] = 0;
            }
            else if (PathIsFileSpecW(szPath))
            {
                WCHAR szDesktop[MAX_PATH];
                if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, szDesktop)) &&
                    PathAppendW(szDesktop, szPath))
                {
                    StringCchCopyW(szPath, _countof(szPath), szDesktop);
                    hr = S_OK;
                    pidlNew = SHSimpleIDListFromPathW(szPath);
                }
                else
                {
                    hr = E_INVALIDARG;
                    szPath[0] = 0;
                }
            }
            else
            {
                hr = S_OK;
                pidlNew = SHSimpleIDListFromPathW(szPath);
                // NOTE: Don't make it failed here even if pidlNew was NULL.
                // We don't fail on purpose even if SHSimpleIDListFromPathW returns NULL.
                // This behaviour has been verified with tests.
            }
        }
    }
    // else if (!pidl && !pszFile) { pidlNew = NULL; hr = S_OK; }

    ILFree(m_pPidl);
    m_pPidl = pidlNew;

    if (!pszFile)
    {
        if (SHGetPathFromIDListW(pidlNew, szPath))
            pszFile = szPath;
    }

    // TODO: Fully update link info, tracker, file attribs...

    // if (pszFile)
    if (!pszFile)
    {
        *szPath = L'\0';
        pszFile = szPath;
    }

    WIN32_FIND_DATAW wfd = {};
    WCHAR szTarget[MAX_PATH];
    if (m_pPidl && SHGetPathFromIDListW(m_pPidl, szTarget))
    {
        GetTargetData(m_pPidl, szTarget, &wfd);
    }
    m_Header.dwFileAttributes = wfd.dwFileAttributes;
    m_Header.ftCreationTime = wfd.ftCreationTime;
    m_Header.ftLastAccessTime = wfd.ftLastAccessTime;
    m_Header.ftLastWriteTime = wfd.ftLastWriteTime;
    m_Header.nFileSizeLow = wfd.nFileSizeLow;

    /* Update the cached path (for link info) */
    ShellLink_GetVolumeInfo(pszFile, &volume);

    if (m_sPath)
        HeapFree(GetProcessHeap(), 0, m_sPath);

    m_sPath = strdupW(pszFile);
    if (!m_sPath)
        return E_OUTOFMEMORY;

    m_bDirty = TRUE;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetPath(LPCWSTR pszFile)
{
    LPWSTR unquoted = NULL;
    HRESULT hr = S_OK;

    TRACE("(%p)->(path=%s)\n", this, debugstr_w(pszFile));

    if (!pszFile)
        return E_INVALIDARG;

    /*
     * Allow upgrading Logo3 shortcuts (m_Header.dwFlags & SLDF_HAS_LOGO3ID),
     * but forbid upgrading Darwin ones.
     */
    if (m_Header.dwFlags & SLDF_HAS_DARWINID)
        return S_FALSE;

    /* quotes at the ends of the string are stripped */
    SIZE_T len = wcslen(pszFile);
    if (pszFile[0] == L'"' && pszFile[len-1] == L'"')
    {
        unquoted = strdupW(pszFile);
        PathUnquoteSpacesW(unquoted);
        pszFile = unquoted;
    }

    /* any other quote marks are invalid */
    if (wcschr(pszFile, L'"'))
    {
        hr = S_FALSE;
        goto end;
    }

    /* Clear the cached path */
    HeapFree(GetProcessHeap(), 0, m_sPath);
    m_sPath = NULL;

    /* Check for an advertised target (Logo3 or Darwin) */
    if (SetAdvertiseInfo(pszFile) != S_OK)
    {
        /* This is not an advertised target, but a regular path */
        WCHAR szPath[MAX_PATH];

        /*
         * Check whether the user-given file path contains unexpanded
         * environment variables. If so, create a target environment block.
         * Note that in this block we will store the user-given path.
         * It will contain the unexpanded environment variables, but
         * it can also contain already expanded path that the user does
         * not want to see them unexpanded (e.g. so that they always
         * refer to the same place even if the would-be corresponding
         * environment variable could change).
         */
        if (*pszFile)
            SHExpandEnvironmentStringsW(pszFile, szPath, _countof(szPath));
        else
            *szPath = L'\0';

        if (*pszFile && (wcscmp(pszFile, szPath) != 0))
        {
            /*
             * The user-given file path contains unexpanded environment
             * variables, so we need a target environment block.
             */
            EXP_SZ_LINK buffer;
            LPEXP_SZ_LINK pInfo;

            pInfo = (LPEXP_SZ_LINK)SHFindDataBlock(m_pDBList, EXP_SZ_LINK_SIG);
            if (pInfo)
            {
                /* Make sure that the size of the structure is valid */
                if (pInfo->cbSize != sizeof(*pInfo))
                {
                    ERR("Ooops. This structure is not as expected...\n");

                    /* Invalid structure, remove it altogether */
                    m_Header.dwFlags &= ~SLDF_HAS_EXP_SZ;
                    RemoveDataBlock(EXP_SZ_LINK_SIG);

                    /* Reset the pointer and go use the static buffer */
                    pInfo = NULL;
                }
            }
            if (!pInfo)
            {
                /* Use the static buffer */
                pInfo = &buffer;
                buffer.cbSize = sizeof(buffer);
                buffer.dwSignature = EXP_SZ_LINK_SIG;
            }

            lstrcpynW(pInfo->szwTarget, pszFile, _countof(pInfo->szwTarget));
            WideCharToMultiByte(CP_ACP, 0, pszFile, -1,
                                pInfo->szTarget, _countof(pInfo->szTarget), NULL, NULL);

            hr = S_OK;
            if (pInfo == &buffer)
                hr = AddDataBlock(pInfo);
            if (hr == S_OK)
                m_Header.dwFlags |= SLDF_HAS_EXP_SZ;

            /* Now, make pszFile point to the expanded path */
            pszFile = szPath;
        }
        else
        {
            /*
             * The user-given file path does not contain unexpanded environment
             * variables, so we need to remove any target environment block.
             */
            m_Header.dwFlags &= ~SLDF_HAS_EXP_SZ;
            RemoveDataBlock(EXP_SZ_LINK_SIG);

            /* pszFile points to the user path */
        }

        /* Set the target */
        hr = SetTargetFromPIDLOrPath(NULL, pszFile);
    }

    m_bDirty = TRUE;

end:
    HeapFree(GetProcessHeap(), 0, unquoted);
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::AddDataBlock(void* pDataBlock)
{
    if (SHAddDataBlock(&m_pDBList, (DATABLOCK_HEADER*)pDataBlock))
    {
        ShellLink_TerminateStrings(m_pDBList);
        m_bDirty = TRUE;
        return S_OK;
    }
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CShellLink::CopyDataBlock(DWORD dwSig, void** ppDataBlock)
{
    DATABLOCK_HEADER* pBlock;
    PVOID pDataBlock;

    TRACE("%p %08x %p\n", this, dwSig, ppDataBlock);

    *ppDataBlock = NULL;

    pBlock = SHFindDataBlock(m_pDBList, dwSig);
    if (!pBlock)
    {
        ERR("unknown datablock %08x (not found)\n", dwSig);
        return E_FAIL;
    }

    pDataBlock = LocalAlloc(LMEM_ZEROINIT, pBlock->cbSize);
    if (!pDataBlock)
        return E_OUTOFMEMORY;

    CopyMemory(pDataBlock, pBlock, pBlock->cbSize);

    *ppDataBlock = pDataBlock;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::RemoveDataBlock(DWORD dwSig)
{
    if (SHRemoveDataBlock(&m_pDBList, dwSig))
    {
        m_bDirty = TRUE;
        return S_OK;
    }
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetFlags(DWORD *pdwFlags)
{
    TRACE("%p %p\n", this, pdwFlags);
    *pdwFlags = m_Header.dwFlags;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetFlags(DWORD dwFlags)
{
    m_bRunAs = (dwFlags & SLDF_RUNAS_USER) != 0;
    if (m_Header.dwFlags == dwFlags)
        return S_FALSE;
    m_Header.dwFlags = dwFlags;
    m_bDirty = TRUE;
    return S_OK;
}

/* How long a menu waits for the server of its shortcut, in milliseconds */
#define LINK_MENU_WAIT 500

struct LINK_READ
{
    volatile LONG References;
    HANDLE Done;
    CComHeapPtr<WCHAR> Path;
    CComPtr<IStream> Data;

    void Release()
    {
        LONG Left = InterlockedDecrement(&References);

        ATLASSERT(Left >= 0);
        if (Left)
            return;
        if (Done)
            CloseHandle(Done);
        delete this;
    }
};

static DWORD WINAPI LinkReadThread(LPVOID Parameter)
{
    LINK_READ *Read = (LINK_READ *)Parameter;
    CComPtr<IStream> File, Data;
    LARGE_INTEGER Start = {};
    STATSTG Stat;

    if (SUCCEEDED(SHCreateStreamOnFileW(Read->Path, STGM_READ, &File)) && SUCCEEDED(File->Stat(&Stat, STATFLAG_NONAME)))
    {
        Data.Attach(SHCreateMemStream(NULL, 0));
        if (Data && SUCCEEDED(File->CopyTo(Data, Stat.cbSize, NULL, NULL)) && SUCCEEDED(Data->Seek(Start, STREAM_SEEK_SET, NULL)))
            Read->Data = Data;
    }
    Data.Release();
    SetEvent(Read->Done);
    Read->Release();
    return 0;
}

HRESULT CShellLink::LoadInTime(PCWSTR Path)
{
    LINK_READ *Read = new LINK_READ();
    HRESULT hr = E_FAIL;

    m_pszLatePath.Free();
    if (!Read)
        return E_OUTOFMEMORY;
    Read->References = 1;
    Read->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Read->Done || FAILED(SHStrDupW(Path, &Read->Path)))
    {
        Read->Release();
        return E_OUTOFMEMORY;
    }
    InterlockedIncrement(&Read->References);
    if (!SHCreateThread(LinkReadThread, Read, CTF_PROCESS_REF, NULL))
    {
        Read->Release();
    }
    else if (WaitForSingleObject(Read->Done, LINK_MENU_WAIT) != WAIT_OBJECT_0)
    {
        hr = SHStrDupW(Path, &m_pszLatePath);
    }
    else if (Read->Data)
    {
        HeapFree(GetProcessHeap(), 0, m_sLinkPath);
        m_sLinkPath = strdupW(Path);
        hr = Load(Read->Data);
        ShellLink_UpdatePath(m_sPathRel, Path, m_sWorkDir, &m_sPath);
        m_bDirty = FALSE;
    }
    Read->Release();
    return hr;
}

struct LINK_INVOKE
{
    CMINVOKECOMMANDINFOEX Info;
    CComHeapPtr<WCHAR> Path, Parameters, Directory;
};

static DWORD WINAPI LinkInvokeThread(LPVOID Parameter)
{
    LINK_INVOKE *Invoke = (LINK_INVOKE *)Parameter;
    CComPtr<IPersistFile> File;
    CComPtr<IContextMenu> Menu;

    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IPersistFile, &File))) &&
        SUCCEEDED(File->Load(Invoke->Path, STGM_READ)) && SUCCEEDED(File->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu))))
    {
        Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Invoke->Info);
    }
    delete Invoke;
    return 0;
}

static HRESULT CopyInvokeText(LPCMINVOKECOMMANDINFO Info, PCSTR Text, PCWSTR TextW, CComHeapPtr<WCHAR> &Copy)
{
    if (IsUnicode(*Info) && !StrIsNullOrEmpty(TextW))
        return SHStrDupW(TextW, &Copy);
    return StrIsNullOrEmpty(Text) ? S_OK : SHStrDupA(Text, &Copy);
}

HRESULT CShellLink::InvokeLate(LPCMINVOKECOMMANDINFO Info, UINT Command, PCWSTR Path)
{
    const ULONG Kept = CMIC_MASK_FLAG_NO_UI | CMIC_MASK_HOTKEY | CMIC_MASK_PTINVOKE;
    LPCMINVOKECOMMANDINFOEX InfoEx = (LPCMINVOKECOMMANDINFOEX)Info;
    const BOOL Unicode = IsUnicode(*Info);
    LINK_INVOKE *Invoke = new LINK_INVOKE();

    if (!Invoke)
        return E_OUTOFMEMORY;
    Invoke->Info.cbSize = sizeof(Invoke->Info);
    Invoke->Info.fMask = (Info->fMask & Kept) | CMIC_MASK_NOASYNC | CMIC_MASK_UNICODE;
    Invoke->Info.hwnd = Info->hwnd;
    Invoke->Info.lpVerb = MAKEINTRESOURCEA(Command);
    Invoke->Info.lpVerbW = MAKEINTRESOURCEW(Command);
    Invoke->Info.nShow = Info->nShow;
    Invoke->Info.dwHotKey = Info->dwHotKey;
    if (Info->cbSize >= sizeof(*InfoEx))
        Invoke->Info.ptInvoke = InfoEx->ptInvoke;
    else
        Invoke->Info.fMask &= ~CMIC_MASK_PTINVOKE;
    if (FAILED(SHStrDupW(Path, &Invoke->Path)) ||
        FAILED(CopyInvokeText(Info, Info->lpParameters, Unicode ? InfoEx->lpParametersW : NULL, Invoke->Parameters)) ||
        FAILED(CopyInvokeText(Info, Info->lpDirectory, Unicode ? InfoEx->lpDirectoryW : NULL, Invoke->Directory)))
    {
        delete Invoke;
        return E_OUTOFMEMORY;
    }
    Invoke->Info.lpParametersW = Invoke->Parameters;
    Invoke->Info.lpDirectoryW = Invoke->Directory;
    if (!SHCreateThread(LinkInvokeThread, Invoke, CTF_COINIT | CTF_PROCESS_REF, NULL))
    {
        delete Invoke;
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

/**************************************************************************
 * CShellLink implementation of IShellExtInit::Initialize()
 *
 * Loads the shelllink from the dataobject the shell is pointing to.
 */
HRESULT STDMETHODCALLTYPE CShellLink::Initialize(PCIDLIST_ABSOLUTE pidlFolder, IDataObject *pdtobj, HKEY hkeyProgID)
{
    TRACE("%p %p %p %p\n", this, pidlFolder, pdtobj, hkeyProgID);

    if (!pdtobj)
        return E_FAIL;

    FORMATETC format;
    format.cfFormat = CF_HDROP;
    format.ptd = NULL;
    format.dwAspect = DVASPECT_CONTENT;
    format.lindex = -1;
    format.tymed = TYMED_HGLOBAL;

    STGMEDIUM stgm;
    HRESULT hr = pdtobj->GetData(&format, &stgm);
    if (FAILED(hr))
        return hr;

    UINT count = DragQueryFileW((HDROP)stgm.hGlobal, -1, NULL, 0);
    if (count == 1)
    {
        count = DragQueryFileW((HDROP)stgm.hGlobal, 0, NULL, 0);
        count++;
        LPWSTR path = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, count * sizeof(WCHAR));
        if (path)
        {
            count = DragQueryFileW((HDROP)stgm.hGlobal, 0, path, count);
            hr = LntIsSlowPath(path) ? LoadInTime(path) : Load(path, 0);
            HeapFree(GetProcessHeap(), 0, path);
        }
    }
    ReleaseStgMedium(&stgm);

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::QueryContextMenu(HMENU hMenu, UINT indexMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags)
{
    INT id = 0;

    TRACE("%p %p %u %u %u %u\n", this,
          hMenu, indexMenu, idCmdFirst, idCmdLast, uFlags);

    if (!hMenu || idCmdFirst > idCmdLast)
        return E_INVALIDARG;
    if (uFlags & CMF_NOVERBS)
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 0);

    CStringW strOpen(MAKEINTRESOURCEW(IDS_OPEN_VERB));
    CStringW strOpenFileLoc(MAKEINTRESOURCEW(IDS_OPENFILELOCATION));

    MENUITEMINFOW mii;
    ZeroMemory(&mii, sizeof(mii));
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_TYPE | MIIM_ID | MIIM_STATE;
    mii.dwTypeData = strOpen.GetBuffer();
    mii.cch = wcslen(mii.dwTypeData);
    mii.wID = idCmdFirst + id++;
    mii.fState = MFS_DEFAULT | MFS_ENABLED;
    mii.fType = MFT_STRING;
    if (!InsertMenuItemW(hMenu, indexMenu++, TRUE, &mii))
        return E_FAIL;

    if (idCmdLast - idCmdFirst < IDCMD_OPENFILELOCATION)
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, id);

    mii.fState = MFS_ENABLED;
    if (!(uFlags & CMF_DEFAULTONLY))
    {
        mii.dwTypeData = strOpenFileLoc.GetBuffer();
        mii.cch = wcslen(mii.dwTypeData);
        mii.wID = idCmdFirst + IDCMD_OPENFILELOCATION;
        if (!InsertMenuItemW(hMenu, indexMenu++, TRUE, &mii))
            return E_FAIL;
        id = IDCMD_OPENFILELOCATION + 1;
    }

    WCHAR Target[MAX_PATH];
    if (idCmdLast - idCmdFirst >= IDCMD_RUNAS && GetTargetPath(Target) && !lstrcmpiW(PathFindExtensionW(Target), L".exe"))
    {
        CStringW strRunAs(MAKEINTRESOURCEW(IDS_RUNAS_VERB));
        mii.dwTypeData = strRunAs.GetBuffer();
        mii.cch = strRunAs.GetLength();
        mii.wID = idCmdFirst + IDCMD_RUNAS;
        if (!InsertMenuItemW(hMenu, indexMenu++, TRUE, &mii))
            return E_FAIL;
        id = IDCMD_RUNAS + 1;
    }

    return MAKE_HRESULT(SEVERITY_SUCCESS, 0, id);
}

HRESULT CShellLink::DoOpenFileLocation()
{
    if (m_pPidl)
        return SHOpenFolderAndSelectItems(m_pPidl, 0, NULL, 0);
    CComHeapPtr<ITEMIDLIST> pidl;
    if (m_sPath)
        pidl.Attach(LntIsSlowPath(m_sPath) ? SHELL32_CreateSimpleIDListFromPath(m_sPath, 0) : ILCreateFromPathW(m_sPath));
    return pidl ? SHOpenFolderAndSelectItems(pidl, 0, NULL, 0) : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

HRESULT STDMETHODCALLTYPE CShellLink::InvokeCommand(LPCMINVOKECOMMANDINFO lpici)
{
    TRACE("%p %p\n", this, lpici);

    if (!lpici || lpici->cbSize < sizeof(CMINVOKECOMMANDINFO))
        return E_INVALIDARG;

    UINT idCmd;
    CStringW Verb;
    const CMINVOKECOMMANDINFOEX *pEx = (const CMINVOKECOMMANDINFOEX *)lpici;
    if (IsUnicode(*lpici) && !IS_INTRESOURCE(pEx->lpVerbW))
        Verb = pEx->lpVerbW;
    else if (!IS_INTRESOURCE(lpici->lpVerb))
        Verb = lpici->lpVerb;
    if (!Verb.IsEmpty())
    {
        if (!Verb.CompareNoCase(L"open"))
            idCmd = IDCMD_OPEN;
        else if (!Verb.CompareNoCase(L"opencontaining"))
            idCmd = IDCMD_OPENFILELOCATION;
        else if (!Verb.CompareNoCase(L"runas"))
            idCmd = IDCMD_RUNAS;
        else
            return E_INVALIDARG;
    }
    else if (IS_INTRESOURCE(lpici->lpVerb))
        idCmd = LOWORD(lpici->lpVerb);
    else
        return E_INVALIDARG;
    if (idCmd > IDCMD_RUNAS)
        return E_INVALIDARG;

    // NOTE: We could use lpici->hwnd (certainly in case lpici->fMask doesn't contain CMIC_MASK_FLAG_NO_UI)
    // as the parent window handle... ?
    if (m_pszLatePath)
    {
        BOOL Parameters = IsUnicode(*lpici) ? !StrIsNullOrEmpty(pEx->lpParametersW) : !StrIsNullOrEmpty(lpici->lpParameters);

        if (!Parameters && !(lpici->fMask & CMIC_MASK_NOASYNC))
            return InvokeLate(lpici, idCmd, m_pszLatePath);

        CComHeapPtr<WCHAR> Path(m_pszLatePath.Detach());
        HRESULT hrLoad = Load(Path, STGM_READ);
        if (FAILED(hrLoad))
            return hrLoad;
    }

    WCHAR Target[MAX_PATH];
    if ((lpici->fMask & CMIC_MASK_ASYNCOK) && !(lpici->fMask & CMIC_MASK_NOASYNC) && m_sLinkPath && !m_bDirty &&
        GetTargetPath(Target) && LntIsSlowPath(Target))
    {
        return InvokeLate(lpici, idCmd, m_sLinkPath);
    }

    /* FIXME: get using interface set from IObjectWithSite?? */
    // NOTE: We might need an extended version of Resolve that provides us with paths...
    BOOL bStarts = idCmd != IDCMD_OPENFILELOCATION;
    HRESULT hr = ResolveInTime(lpici->hwnd, (!bStarts || (lpici->fMask & CMIC_MASK_FLAG_NO_UI)) ? SLR_NO_UI : 0, INFINITE);
    if (FAILED(hr) && (bStarts || hr != E_ACCESSDENIED))
    {
        TRACE("failed to resolve component error 0x%08x\n", hr);
        return hr;
    }
    if (hr == S_FALSE && bStarts)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);

    TRACE("idCmd: %d\n", idCmd);

    switch (idCmd)
    {
    case IDCMD_OPEN:
        return DoOpen(lpici);
    case IDCMD_OPENFILELOCATION:
        return DoOpenFileLocation();
    case IDCMD_RUNAS:
        return DoOpen(lpici, L"runas");
    default:
        return E_NOTIMPL;
    }
}

HRESULT CShellLink::DoOpen(LPCMINVOKECOMMANDINFO lpici, PCWSTR pszVerb)
{
    LPCMINVOKECOMMANDINFOEX iciex = (LPCMINVOKECOMMANDINFOEX)lpici;
    const BOOL unicode = IsUnicode(*lpici);

    CStringW args;
    if (m_sArgs)
        args = m_sArgs;

    if (unicode)
    {
        if (!StrIsNullOrEmpty(iciex->lpParametersW))
        {
            args += L' ';
            args += iciex->lpParametersW;
        }
    }
    else
    {
        CComHeapPtr<WCHAR> pszParams;
        if (!StrIsNullOrEmpty(lpici->lpParameters) && __SHCloneStrAtoW(&pszParams, lpici->lpParameters))
        {
            args += L' ';
            args += pszParams;
        }
    }

    WCHAR dir[MAX_PATH];
    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.hwnd = lpici->hwnd;
    sei.lpVerb = pszVerb;
    sei.fMask = SEE_MASK_HASLINKNAME | SEE_MASK_UNICODE | SEE_MASK_DOENVSUBST |
               (lpici->fMask & (SEE_MASK_NOASYNC | SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI));
    sei.lpDirectory = m_sWorkDir;
    if (m_pPidl)
    {
        sei.lpIDList = m_pPidl;
        sei.fMask |= SEE_MASK_INVOKEIDLIST;
    }
    else
    {
        sei.lpFile = m_sPath;
        if (!(m_Header.dwFlags & SLDF_HAS_EXP_SZ))
        {
            sei.fMask &= ~SEE_MASK_DOENVSUBST; // The link does not want to expand lpFile
            if (m_sWorkDir && ExpandEnvironmentStringsW(m_sWorkDir, dir, _countof(dir)) <= _countof(dir))
                sei.lpDirectory = dir;
        }
    }
    sei.lpParameters = args;
    sei.lpClass = m_sLinkPath;
    sei.nShow = m_Header.nShowCommand;
    if (lpici->nShow != SW_SHOWNORMAL && lpici->nShow != SW_SHOW)
        sei.nShow = lpici->nShow; // Allow invoker to override .lnk show mode

    // Use the invoker specified working directory if the link did not specify one
    if (StrIsNullOrEmpty(sei.lpDirectory) || !PathEnvSubstIsDirectory(sei.lpDirectory))
    {
        LPCSTR pszDirA = lpici->lpDirectory;
        if (unicode && !StrIsNullOrEmpty(iciex->lpDirectoryW))
            sei.lpDirectory = iciex->lpDirectoryW;
        else if (pszDirA && SHAnsiToUnicode(pszDirA, dir, _countof(dir)))
            sei.lpDirectory = dir;
    }

    sei.dwHotKey = lpici->dwHotKey;
    sei.fMask |= CmicFlagsToSeeFlags(lpici->fMask & CMIC_MASK_HOTKEY);
    if (m_Header.wHotKey)
    {
        sei.dwHotKey = m_Header.wHotKey;
        sei.fMask |= SEE_MASK_HOTKEY;
    }
    CmicPointToSeeMonitor(lpici, &sei);
    if (ShellExecuteExW(&sei))
        return S_OK;
    DWORD dwError = (lpici->fMask & CMIC_MASK_FLAG_NO_UI) ? GetLastError() : ERROR_CANCELLED;
    return dwError ? HRESULT_FROM_WIN32(dwError) : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetCommandString(UINT_PTR idCmd, UINT uType, UINT* pwReserved, LPSTR pszName, UINT cchMax)
{
    static PCWSTR const Verbs[] = { L"open", L"opencontaining", L"runas" };
    static const UINT HelpIds[] = { IDS_OPEN_VERB, IDS_OPENFILELOCATION, IDS_RUNAS_VERB };
    if (uType == GCS_VALIDATEA || uType == GCS_VALIDATEW)
        return idCmd < _countof(Verbs) ? S_OK : S_FALSE;
    if (idCmd >= _countof(Verbs) || !pszName || !cchMax)
        return E_INVALIDARG;

    CStringW Text;
    if (uType == GCS_VERBA || uType == GCS_VERBW)
        Text = Verbs[idCmd];
    else if (uType == GCS_HELPTEXTA || uType == GCS_HELPTEXTW)
        Text.LoadString(HelpIds[idCmd]);
    else
        return E_NOTIMPL;
    if (uType & GCS_UNICODE)
        return StringCchCopyW((LPWSTR)pszName, cchMax, Text);
    return WideCharToMultiByte(CP_ACP, 0, Text, -1, pszName, cchMax, NULL, NULL) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT STDMETHODCALLTYPE CShellLink::HandleMenuMsg(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::HandleMenuMsg2(UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *plResult)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetInfoTip(DWORD dwFlags, WCHAR **ppwszTip)
{
    CStringW strTip;

    *ppwszTip = NULL;
    if (m_sDescription && *m_sDescription)
    {
        strTip = m_sDescription;
    }
    else if (m_pPidl && !_ILIsDesktop(m_pPidl))
    {
        CComHeapPtr<WCHAR> pszName, pszFolder;
        PIDLIST_ABSOLUTE pidlParent = ILClone(m_pPidl);

        if (!pidlParent)
            return E_OUTOFMEMORY;
        ILRemoveLastID(pidlParent);
        if (SUCCEEDED(SHGetNameFromIDList(m_pPidl, SIGDN_NORMALDISPLAY, &pszName)) &&
            (SUCCEEDED(SHGetNameFromIDList(pidlParent, SIGDN_FILESYSPATH, &pszFolder)) ||
             SUCCEEDED(SHGetNameFromIDList(pidlParent, SIGDN_DESKTOPABSOLUTEEDITING, &pszFolder))))
        {
            strTip.Format(IDS_SHORTCUT_INFOTIP_LOCATION, (PCWSTR)pszName, (PCWSTR)pszFolder);
        }
        ILFree(pidlParent);
    }

    if (strTip.IsEmpty())
        return S_FALSE;
    if (m_pszInfoTipPrefix && *m_pszInfoTipPrefix)
        strTip = CStringW(m_pszInfoTipPrefix) + L"\r\n" + strTip;
    return SHStrDupW(strTip, ppwszTip);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetInfoFlags(DWORD *pdwFlags)
{
    *pdwFlags = 0;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetPrefixText(LPCWSTR pszPrefix)
{
    m_pszInfoTipPrefix.Free();
    if (pszPrefix)
        return SHStrDupW(pszPrefix, &m_pszInfoTipPrefix);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetExtraProperties(const PROPERTYKEY *pkey, UINT cProps)
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetLocation(LPWSTR pszPathBuffer, DWORD cch, DWORD *pdwPriority, const SIZE *prgSize, DWORD dwRecClrDepth, DWORD *pdwFlags)
{
    HRESULT hr = E_FAIL;

    m_pExtractImage.Release();
    if (m_pPidl)
        hr = SHELL_GetUIObjectOfAbsoluteItem(NULL, m_pPidl, IID_PPV_ARG(IExtractImage, &m_pExtractImage));
    if (FAILED(hr))
    {
        m_pExtractImage.Release();
        if (pszPathBuffer && cch)
            *pszPathBuffer = UNICODE_NULL;
        if (pdwPriority)
            *pdwPriority = 0;
        return E_FAIL;
    }
    return m_pExtractImage->GetLocation(pszPathBuffer, cch, pdwPriority, prgSize, dwRecClrDepth, pdwFlags);
}

HRESULT STDMETHODCALLTYPE CShellLink::Extract(HBITMAP *phBmpThumbnail)
{
    if (!m_pExtractImage)
        return E_FAIL;
    return m_pExtractImage->Extract(phBmpThumbnail);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetDateStamp(FILETIME *pDateStamp)
{
    CComPtr<IExtractImage2> pExtractImage2;

    if (!m_pExtractImage || FAILED(m_pExtractImage->QueryInterface(IID_PPV_ARG(IExtractImage2, &pExtractImage2))))
        return E_FAIL;
    return pExtractImage2->GetDateStamp(pDateStamp);
}

HRESULT STDMETHODCALLTYPE CShellLink::InitNew()
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::Load(IPropertyBag *pPropBag, IErrorLog *pErrorLog)
{
    WCHAR szFolder[MAX_PATH], szValue[MAX_PATH], szTarget[MAX_PATH], szPath[MAX_PATH];
    BOOL bHaveFolder = FALSE, bHaveTarget = FALSE;
    INT csidl;

    if (!pPropBag)
        return E_INVALIDARG;

    if (SUCCEEDED(SHPropertyBag_ReadInt(pPropBag, L"TargetSpecialFolder", &csidl)) &&
        SUCCEEDED(SHGetFolderPathW(NULL, csidl, NULL, SHGFP_TYPE_CURRENT, szFolder)))
    {
        bHaveFolder = TRUE;
    }
    if (SUCCEEDED(SHPropertyBag_ReadStr(pPropBag, L"TargetKnownFolder", szValue, _countof(szValue))) && !bHaveFolder)
    {
        KNOWNFOLDERID kfid;
        CComHeapPtr<WCHAR> pszKnownFolder;

        if (SUCCEEDED(CLSIDFromString(szValue, &kfid)) &&
            SUCCEEDED(SHGetKnownFolderPath(kfid, KF_FLAG_DEFAULT, NULL, &pszKnownFolder)) &&
            SUCCEEDED(StringCchCopyW(szFolder, _countof(szFolder), pszKnownFolder)))
        {
            bHaveFolder = TRUE;
        }
    }
    if (SUCCEEDED(SHPropertyBag_ReadStr(pPropBag, L"Target", szValue, _countof(szValue))) && szValue[0])
    {
        if (!ExpandEnvironmentStringsW(szValue, szTarget, _countof(szTarget)))
            return HRESULT_FROM_WIN32(GetLastError());
        if (bHaveFolder)
        {
            if (!PathCombineW(szPath, szFolder, szTarget))
                return E_FAIL;
        }
        else
        {
            StringCchCopyW(szPath, _countof(szPath), szTarget);
        }
        bHaveTarget = TRUE;
    }
    else if (bHaveFolder)
    {
        StringCchCopyW(szPath, _countof(szPath), szFolder);
        bHaveTarget = TRUE;
    }

    if (!bHaveTarget)
        return E_FAIL;
    return SetPath(szPath);
}

HRESULT STDMETHODCALLTYPE CShellLink::Save(IPropertyBag *pPropBag, BOOL fClearDirty, BOOL fSaveAllProperties)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::QueryService(REFGUID guidService, REFIID riid, void **ppvObject)
{
    if (!ppvObject)
        return E_POINTER;
    *ppvObject = NULL;
    if (IsEqualGUID(guidService, SID_LinkSite))
        return QueryInterface(riid, ppvObject);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetUnmarshalClass(REFIID riid, void *pv, DWORD dwDestContext, void *pvDestContext, DWORD mshlflags, CLSID *pCid)
{
    *pCid = CLSID_ShellLink;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetMarshalSizeMax(REFIID riid, void *pv, DWORD dwDestContext, void *pvDestContext, DWORD mshlflags, DWORD *pSize)
{
    ULARGE_INTEGER cbSize;
    HRESULT hr = GetSizeMax(&cbSize);
    if (SUCCEEDED(hr))
        *pSize = cbSize.LowPart;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::MarshalInterface(IStream *pStm, REFIID riid, void *pv, DWORD dwDestContext, void *pvDestContext, DWORD mshlflags)
{
    return Save(pStm, FALSE);
}

HRESULT STDMETHODCALLTYPE CShellLink::UnmarshalInterface(IStream *pStm, REFIID riid, void **ppv)
{
    HRESULT hr;

    *ppv = NULL;
    hr = Load(pStm);
    if (FAILED(hr))
        return hr;
    return QueryInterface(riid, ppv);
}

HRESULT STDMETHODCALLTYPE CShellLink::ReleaseMarshalData(IStream *pStm)
{
    CComPtr<IPersistStream> pPersistStream;

    if (SUCCEEDED(ShellObjectCreator<CShellLink>(IID_PPV_ARG(IPersistStream, &pPersistStream))))
        pPersistStream->Load(pStm);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::DisconnectObject(DWORD dwReserved)
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::Resolve(HWND hwnd, ULONG fFlags, ULONG fRestrictions)
{
    return Resolve(hwnd, (DWORD)fFlags);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIDs(DOMAIN_RELATIVE_OBJECTID *pdroidCurrent, DOMAIN_RELATIVE_OBJECTID *pdroidBirth, MACHINE_ID *pmcid)
{
    const EXP_TRACKER *pTracker = (const EXP_TRACKER *)SHFindDataBlock(m_pDBList, EXP_TRACKER_SIG);

    if (!pTracker || pTracker->dbh.cbSize < sizeof(*pTracker) ||
        pTracker->nLength < sizeof(*pTracker) - sizeof(pTracker->dbh))
    {
        return E_UNEXPECTED;
    }

    if (pdroidCurrent)
    {
        pdroidCurrent->guidVolume = pTracker->guidDroidVolume;
        pdroidCurrent->guidObject = pTracker->guidDroidObject;
    }
    if (pdroidBirth)
    {
        pdroidBirth->guidVolume = pTracker->guidDroidBirthVolume;
        pdroidBirth->guidObject = pTracker->guidDroidBirthObject;
    }
    if (pmcid)
        CopyMemory(pmcid->szMachine, pTracker->szMachineID, sizeof(pmcid->szMachine));
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::CancelSearch()
{
    return S_OK;
}

#define PROPSTORAGE_VERSION 0x53505331

static const FMTID FMTID_NamedProperties =
    {0xd5cdd505, 0x2e9c, 0x101b, {0x93, 0x97, 0x08, 0x00, 0x2b, 0x2c, 0xf9, 0xae}};
static const FMTID FMTID_LinkOwner =
    {0x46588ae2, 0x4cbc, 0x4338, {0xbb, 0xfc, 0x13, 0x93, 0x26, 0x98, 0x6d, 0xce}};

static BOOL IsCommentKey(REFPROPERTYKEY key)
{
    return IsEqualGUID(key.fmtid, FMTID_SummaryInformation) && key.pid == PIDSI_COMMENTS;
}

HRESULT CShellLink::EnsurePropertyStore()
{
    const EXP_PROPERTYSTORAGE *pBlock;
    const BYTE *pb, *pbEnd;
    HRESULT hr;

    if (m_pPropertyStore)
        return S_OK;

    hr = PSCreateMemoryPropertyStore(IID_PPV_ARG(IPropertyStore, &m_pPropertyStore));
    if (FAILED(hr))
        return hr;

    pBlock = (const EXP_PROPERTYSTORAGE *)SHFindDataBlock(m_pDBList, EXP_PROPERTYSTORAGE_SIG);
    if (!pBlock || pBlock->cbSize < FIELD_OFFSET(EXP_PROPERTYSTORAGE, abPropertyStorage))
        return S_OK;

    pb = pBlock->abPropertyStorage;
    pbEnd = (const BYTE *)pBlock + pBlock->cbSize;
    while (pbEnd - pb >= (LONG_PTR)sizeof(DWORD))
    {
        DWORD cbStorage, dwVersion;
        FMTID fmtid;

        CopyMemory(&cbStorage, pb, sizeof(cbStorage));
        if (!cbStorage)
            break;
        if (cbStorage < 2 * sizeof(DWORD) + sizeof(FMTID) || cbStorage > (ULONG)(pbEnd - pb))
            break;
        CopyMemory(&dwVersion, pb + sizeof(DWORD), sizeof(dwVersion));
        if (dwVersion != PROPSTORAGE_VERSION)
            break;
        CopyMemory(&fmtid, pb + 2 * sizeof(DWORD), sizeof(fmtid));

        if (IsEqualGUID(fmtid, FMTID_NamedProperties) || IsEqualGUID(fmtid, FMTID_LinkOwner))
        {
            BYTE *pNew = (BYTE *)CoTaskMemRealloc(m_pHiddenStorages, m_cbHiddenStorages + cbStorage);
            if (!pNew)
                return E_OUTOFMEMORY;
            m_pHiddenStorages.Detach();
            m_pHiddenStorages.Attach(pNew);
            CopyMemory(pNew + m_cbHiddenStorages, pb, cbStorage);
            m_cbHiddenStorages += cbStorage;
        }
        else
        {
            const BYTE *pv = pb + 2 * sizeof(DWORD) + sizeof(FMTID);
            const BYTE *pvEnd = pb + cbStorage;

            while (pvEnd - pv >= (LONG_PTR)sizeof(DWORD))
            {
                const ULONG cbHeader = 2 * sizeof(DWORD) + sizeof(BYTE);
                DWORD cbValue;
                PROPERTYKEY key;
                PROPVARIANT var;

                CopyMemory(&cbValue, pv, sizeof(cbValue));
                if (!cbValue || cbValue <= cbHeader || cbValue > (ULONG)(pvEnd - pv))
                    break;
                key.fmtid = fmtid;
                CopyMemory(&key.pid, pv + sizeof(DWORD), sizeof(key.pid));
                if (SUCCEEDED(StgDeserializePropVariant((const SERIALIZEDPROPERTYVALUE *)(pv + cbHeader),
                                                        cbValue - cbHeader, &var)))
                {
                    m_pPropertyStore->SetValue(key, var);
                    PropVariantClear(&var);
                }
                pv += cbValue;
            }
        }
        pb += cbStorage;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetCount(DWORD *cProps)
{
    HRESULT hr;

    if (!cProps)
        return E_POINTER;
    *cProps = 0;
    hr = EnsurePropertyStore();
    if (FAILED(hr))
        return hr;
    hr = m_pPropertyStore->GetCount(cProps);
    if (SUCCEEDED(hr) && m_sDescription && *m_sDescription)
        ++*cProps;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetAt(DWORD iProp, PROPERTYKEY *pkey)
{
    DWORD cStored = 0;
    HRESULT hr;

    if (!pkey)
        return E_POINTER;
    hr = EnsurePropertyStore();
    if (FAILED(hr))
        return hr;
    m_pPropertyStore->GetCount(&cStored);
    if (iProp < cStored)
        return m_pPropertyStore->GetAt(iProp, pkey);
    if (iProp == cStored && m_sDescription && *m_sDescription)
    {
        pkey->fmtid = FMTID_SummaryInformation;
        pkey->pid = PIDSI_COMMENTS;
        return S_OK;
    }
    return E_INVALIDARG;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetValue(REFPROPERTYKEY key, PROPVARIANT *pv)
{
    HRESULT hr;

    if (!pv)
        return E_POINTER;
    PropVariantInit(pv);
    if (IsCommentKey(key))
    {
        if (m_sDescription && *m_sDescription)
            return InitPropVariantFromString(m_sDescription, pv);
        return S_OK;
    }
    if (IsEqualPropertyKey(key, PKEY_Link_Arguments))
    {
        if (m_sArgs)
            return InitPropVariantFromString(m_sArgs, pv);
        return S_OK;
    }
    hr = EnsurePropertyStore();
    if (FAILED(hr))
        return hr;
    return m_pPropertyStore->GetValue(key, pv);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetValue(REFPROPERTYKEY key, REFPROPVARIANT propvar)
{
    HRESULT hr;

    if (IsCommentKey(key))
    {
        if (propvar.vt == VT_EMPTY)
            return SetDescription(L"");
        if (propvar.vt == VT_LPWSTR)
            return SetDescription(propvar.pwszVal ? propvar.pwszVal : L"");
        return E_INVALIDARG;
    }
    hr = EnsurePropertyStore();
    if (FAILED(hr))
        return hr;
    hr = m_pPropertyStore->SetValue(key, propvar);
    if (SUCCEEDED(hr))
        m_bDirty = TRUE;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Commit()
{
    CComPtr<IStream> pStream;
    DWORD cProps = 0, dwZero = 0;
    STATSTG stat;
    HRESULT hr;

    hr = EnsurePropertyStore();
    if (FAILED(hr))
        return hr;

    pStream.Attach(SHCreateMemStream(NULL, 0));
    if (!pStream)
        return E_OUTOFMEMORY;

    m_pPropertyStore->GetCount(&cProps);
    CAtlArray<FMTID> Formats;
    for (DWORD i = 0; i < cProps; ++i)
    {
        PROPERTYKEY key;
        BOOL bFound = FALSE;

        if (FAILED(m_pPropertyStore->GetAt(i, &key)))
            continue;
        for (size_t j = 0; j < Formats.GetCount(); ++j)
        {
            if (IsEqualGUID(Formats[j], key.fmtid))
            {
                bFound = TRUE;
                break;
            }
        }
        if (!bFound)
            Formats.Add(key.fmtid);
    }

    for (size_t j = 0; j < Formats.GetCount(); ++j)
    {
        LARGE_INTEGER liZero = {}, liPos;
        ULARGE_INTEGER uliStart, uliEnd;
        DWORD dwVersion = PROPSTORAGE_VERSION, cbStorage;

        pStream->Seek(liZero, STREAM_SEEK_CUR, &uliStart);
        pStream->Write(&dwZero, sizeof(dwZero), NULL);
        pStream->Write(&dwVersion, sizeof(dwVersion), NULL);
        pStream->Write(&Formats[j], sizeof(FMTID), NULL);

        for (DWORD i = 0; i < cProps; ++i)
        {
            PROPERTYKEY key;
            PROPVARIANT var;
            SERIALIZEDPROPERTYVALUE *pSerialized;
            ULONG cbSerialized;
            BYTE bReserved = 0;

            if (FAILED(m_pPropertyStore->GetAt(i, &key)) || !IsEqualGUID(key.fmtid, Formats[j]))
                continue;
            if (FAILED(m_pPropertyStore->GetValue(key, &var)))
                continue;
            hr = StgSerializePropVariant(&var, &pSerialized, &cbSerialized);
            PropVariantClear(&var);
            if (FAILED(hr))
                continue;

            DWORD cbValue = 2 * sizeof(DWORD) + sizeof(BYTE) + cbSerialized;
            pStream->Write(&cbValue, sizeof(cbValue), NULL);
            pStream->Write(&key.pid, sizeof(key.pid), NULL);
            pStream->Write(&bReserved, sizeof(bReserved), NULL);
            pStream->Write(pSerialized, cbSerialized, NULL);
            CoTaskMemFree(pSerialized);
        }
        pStream->Write(&dwZero, sizeof(dwZero), NULL);

        pStream->Seek(liZero, STREAM_SEEK_CUR, &uliEnd);
        cbStorage = (DWORD)(uliEnd.QuadPart - uliStart.QuadPart);
        liPos.QuadPart = uliStart.QuadPart;
        pStream->Seek(liPos, STREAM_SEEK_SET, NULL);
        pStream->Write(&cbStorage, sizeof(cbStorage), NULL);
        liPos.QuadPart = uliEnd.QuadPart;
        pStream->Seek(liPos, STREAM_SEEK_SET, NULL);
    }

    if (m_cbHiddenStorages)
        pStream->Write(m_pHiddenStorages, m_cbHiddenStorages, NULL);

    hr = pStream->Stat(&stat, STATFLAG_NONAME);
    if (FAILED(hr))
        return hr;

    SHRemoveDataBlock(&m_pDBList, EXP_PROPERTYSTORAGE_SIG);
    if (stat.cbSize.QuadPart)
    {
        DWORD cbStore = (DWORD)stat.cbSize.QuadPart + sizeof(dwZero);
        DWORD cbBlock = FIELD_OFFSET(EXP_PROPERTYSTORAGE, abPropertyStorage) + cbStore;
        CComHeapPtr<EXP_PROPERTYSTORAGE> pBlock;
        LARGE_INTEGER liZero = {};

        if (!pBlock.AllocateBytes(cbBlock))
            return E_OUTOFMEMORY;
        pBlock->cbSize = cbBlock;
        pBlock->dwSignature = EXP_PROPERTYSTORAGE_SIG;
        pStream->Write(&dwZero, sizeof(dwZero), NULL);
        pStream->Seek(liZero, STREAM_SEEK_SET, NULL);
        hr = pStream->Read(pBlock->abPropertyStorage, cbStore, NULL);
        if (FAILED(hr))
            return hr;
        if (!SHAddDataBlock(&m_pDBList, (DATABLOCK_HEADER *)(EXP_PROPERTYSTORAGE *)pBlock))
            return E_OUTOFMEMORY;
    }
    m_bDirty = TRUE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetSite(IUnknown *punk)
{
    TRACE("%p %p\n", this, punk);

    m_site = punk;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetSite(REFIID iid, void ** ppvSite)
{
    TRACE("%p %s %p\n", this, debugstr_guid(&iid), ppvSite);

    if (m_site == NULL)
        return E_FAIL;

    return m_site->QueryInterface(iid, ppvSite);
}

HRESULT STDMETHODCALLTYPE CShellLink::DragEnter(IDataObject *pDataObject,
    DWORD dwKeyState, POINTL pt, DWORD *pdwEffect)
{
    TRACE("(%p)->(DataObject=%p)\n", this, pDataObject);

    if (*pdwEffect == DROPEFFECT_NONE)
        return S_OK;

    HRESULT hr = SHELL_GetUIObjectOfAbsoluteItem(NULL, m_pPidl, IID_PPV_ARG(IDropTarget, &m_DropTarget));
    if (SUCCEEDED(hr))
        hr = m_DropTarget->DragEnter(pDataObject, dwKeyState, pt, pdwEffect);
    else
        *pdwEffect = DROPEFFECT_NONE;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::DragOver(DWORD dwKeyState, POINTL pt,
    DWORD *pdwEffect)
{
    TRACE("(%p)\n", this);
    HRESULT hr = S_OK;
    if (m_DropTarget)
        hr = m_DropTarget->DragOver(dwKeyState, pt, pdwEffect);
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::DragLeave()
{
    TRACE("(%p)\n", this);
    HRESULT hr = S_OK;
    if (m_DropTarget)
    {
        hr = m_DropTarget->DragLeave();
        m_DropTarget.Release();
    }

    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Drop(IDataObject *pDataObject,
    DWORD dwKeyState, POINTL pt, DWORD *pdwEffect)
{
    TRACE("(%p)\n", this);
    HRESULT hr = S_OK;
    if (m_DropTarget)
        hr = m_DropTarget->Drop(pDataObject, dwKeyState, pt, pdwEffect);

    return hr;
}

/**************************************************************************
 *      IShellLink_ConstructFromFile
 */
HRESULT WINAPI IShellLink_ConstructFromPath(WCHAR *path, REFIID riid, LPVOID *ppv)
{
    CComPtr<IPersistFile> ppf;
    HRESULT hr = CShellLink::_CreatorClass::CreateInstance(NULL, IID_PPV_ARG(IPersistFile, &ppf));
    if (FAILED(hr))
        return hr;

    hr = ppf->Load(path, 0);
    if (FAILED(hr))
        return hr;

    return ppf->QueryInterface(riid, ppv);
}

HRESULT WINAPI IShellLink_ConstructFromFile(IShellFolder * psf, LPCITEMIDLIST pidl, REFIID riid, LPVOID *ppv)
{
    WCHAR path[MAX_PATH];
    if (!ILGetDisplayNameExW(psf, pidl, path, 0))
        return E_FAIL;

    return IShellLink_ConstructFromPath(path, riid, ppv);
}

