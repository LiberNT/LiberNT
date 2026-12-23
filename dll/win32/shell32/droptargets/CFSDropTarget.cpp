
/*
 * file system folder drop target
 *
 * Copyright 1997             Marcus Meissner
 * Copyright 1998, 1999, 2002 Juergen Schmied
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

#include <precomp.h>
#include <menuglyphs.h>
#include <libernt/netfolder.h>

WINE_DEFAULT_DEBUG_CHANNEL (shell);

#define D_NONE DROPEFFECT_NONE
#define D_COPY DROPEFFECT_COPY
#define D_MOVE DROPEFFECT_MOVE
#define D_LINK DROPEFFECT_LINK

static bool IsAltShortcutDrag(DWORD keyState)
{
    return (keyState & (MK_ALT | MK_CONTROL | MK_SHIFT)) == MK_ALT;
}

static void SHELL_StripIllegalFsNameCharacters(_Inout_ LPWSTR Buf)
{
    for (LPWSTR src = Buf, dst = src;;)
    {
        *dst = *src;
        if (!*dst)
            break;
        else if (wcschr(INVALID_FILETITLE_CHARACTERSW, *dst))
            src = CharNextW(src);
        else
            ++src, ++dst;
    }
}

static bool PathIsSameDrive(LPCWSTR Path1, LPCWSTR Path2)
{
    int d1 = PathGetDriveNumberW(Path1), d2 = PathGetDriveNumberW(Path2);
    return d1 == d2 && d2 >= 0;
}

static bool PathIsDriveRoot(LPCWSTR Path)
{
    return PathIsRootW(Path) && PathGetDriveNumberW(Path) >= 0;
}

static HRESULT
SHELL_LimitDropEffectToItemAttributes(_In_ IDataObject *pDataObject, _Inout_ PDWORD pdwEffect)
{
    DWORD att = *pdwEffect & (SFGAO_CANCOPY | SFGAO_CANMOVE | SFGAO_CANLINK); // DROPEFFECT maps perfectly to these SFGAO bits
    HRESULT hr = SHGetAttributesFromDataObject(pDataObject, att, &att, NULL);
    if (FAILED(hr))
        return S_FALSE;
    *pdwEffect &= ~(SFGAO_CANCOPY | SFGAO_CANMOVE | SFGAO_CANLINK) | att;
    return hr;
}

static void GetDefaultCopyMoveEffect()
{
    // FIXME: When the source is on a different volume than the target, change default from move to copy
}

UINT g_cf_FileOpFlags = 0;

static inline DWORD GetDefaultFileOpFlags(IDataObject *pDO, DWORD fDefault = FOF_ALLOWUNDO | FOF_NOCONFIRMMKDIR)
{
	if (!g_cf_FileOpFlags)
		g_cf_FileOpFlags = RegisterClipboardFormatW(L"FileOpFlags"); // github.com/dotnet/winforms/issues/5884?timeline_page=1
	return DataObj_GetDWORD(pDO, g_cf_FileOpFlags, fDefault);
}

struct ClipboardFileOperation
{
    SHFILEOPSTRUCTW operation;
    WCHAR destination[MAX_PATH + 1];
    IUnknown *processReference;
};

static DWORD WINAPI PerformClipboardFileOperation(void *parameter)
{
    ClipboardFileOperation *data = static_cast<ClipboardFileOperation *>(parameter);
    SHFILEOPSTRUCTW &operation = data->operation;
    CComPtr<IUnknown> processReference;
    processReference.Attach(data->processReference);

    int result = SHFileOperationW(&operation);
    if (result)
        ERR("SHFileOperationW failed with 0x%x\n", result);
    HeapFree(GetProcessHeap(), 0, const_cast<PWSTR>(operation.pFrom));
    HeapFree(GetProcessHeap(), 0, data);
    return 0;
}

/* Whether a thread can finish its work after the window that started it is gone */
static bool HoldProcess(IUnknown **processReference)
{
    DWORD shellProcess = 0;

    *processReference = NULL;
    if (SUCCEEDED(GetProcessReference(processReference)))
        return true;
    GetWindowThreadProcessId(GetShellWindow(), &shellProcess);
    return shellProcess == GetCurrentProcessId();
}

static bool QueueClipboardFileOperation(const SHFILEOPSTRUCTW &operation, const WCHAR (&destination)[MAX_PATH + 1])
{
    ClipboardFileOperation *data = static_cast<ClipboardFileOperation *>(
        HeapAlloc(GetProcessHeap(), 0, sizeof(*data)));
    if (!data)
        return false;

    if (!HoldProcess(&data->processReference))
    {
        HeapFree(GetProcessHeap(), 0, data);
        return false;
    }
    data->operation = operation;
    data->operation.hwnd = NULL;
    CopyMemory(data->destination, destination, sizeof(data->destination));
    data->operation.pTo = data->destination;

    if (SHCreateThread(PerformClipboardFileOperation, data, CTF_COINIT, NULL))
        return true;

    if (data->processReference)
        data->processReference->Release();
    HeapFree(GetProcessHeap(), 0, data);
    return false;
}

static HRESULT CopyDropPaths(const DROPFILES *drop, SIZE_T size, PWSTR *paths)
{
    if (size < sizeof(*drop) || drop->pFiles < sizeof(*drop) || drop->pFiles >= size)
        return DV_E_FORMATETC;

    const BYTE *list = reinterpret_cast<const BYTE *>(drop) + drop->pFiles;
    SIZE_T available = size - drop->pFiles;
    SIZE_T width = drop->fWide ? sizeof(WCHAR) : sizeof(char);
    const WCHAR end[2] = {};
    if (available < 2 * width)
        return DV_E_FORMATETC;

    SIZE_T length = 0;
    while (length <= available - 2 * width && memcmp(list + length, end, 2 * width))
        length += width;
    if (length > available - 2 * width)
        return DV_E_FORMATETC;
    if (!length)
        return S_FALSE;
    length += 2 * width;

    if (drop->fWide)
    {
        *paths = static_cast<PWSTR>(HeapAlloc(GetProcessHeap(), 0, length));
        if (!*paths)
            return E_OUTOFMEMORY;
        CopyMemory(*paths, list, length);
        return S_OK;
    }

    if (length > INT_MAX)
        return E_OUTOFMEMORY;
    PCSTR source = reinterpret_cast<PCSTR>(list);
    int chars = MultiByteToWideChar(CP_ACP, 0, source, static_cast<int>(length), NULL, 0);
    if (!chars)
        return HRESULT_FROM_WIN32(GetLastError());
    *paths = static_cast<PWSTR>(HeapAlloc(GetProcessHeap(), 0, static_cast<SIZE_T>(chars) * sizeof(WCHAR)));
    if (!*paths)
        return E_OUTOFMEMORY;
    if (!MultiByteToWideChar(CP_ACP, 0, source, static_cast<int>(length), *paths, chars))
    {
        HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
        HeapFree(GetProcessHeap(), 0, *paths);
        *paths = NULL;
        return hr;
    }
    return S_OK;
}

static HRESULT RunFileDrop(SHFILEOPSTRUCTW &operation, const WCHAR (&destination)[MAX_PATH + 1], bool useWorker)
{
    if (useWorker && QueueClipboardFileOperation(operation, destination))
        return S_OK;
    int result = SHFileOperationW(&operation);
    HeapFree(GetProcessHeap(), 0, const_cast<PWSTR>(operation.pFrom));
    return result ? E_FAIL : S_OK;
}

/****************************************************************************
 * CFSDropTarget::_CopyItems
 *
 * copies or moves items to this folder
 */
HRESULT CFSDropTarget::_CopyItems(IDataObject *pDO, IShellFolder * pSFFrom,
                                  UINT cidl, LPCITEMIDLIST * apidl, BOOL bCopy, bool useWorker)
{
    SIZE_T itemCount = cidl;
    if (!itemCount)
        return S_OK;
    if (itemCount > (MAXSIZE_T / sizeof(WCHAR) - 1) / MAX_PATH)
        return E_OUTOFMEMORY;

    HRESULT ret;
    WCHAR wszDstPath[MAX_PATH + 1] = {0};
    SIZE_T sourceCharacters = itemCount * MAX_PATH + 1;
    PWCHAR pwszSrcPathsList = static_cast<PWCHAR>(HeapAlloc(GetProcessHeap(), 0, sourceCharacters * sizeof(WCHAR)));
    if (!pwszSrcPathsList)
        return E_OUTOFMEMORY;

    PWCHAR pwszListPos = pwszSrcPathsList;
    STRRET strretFrom;
    SHFILEOPSTRUCTW fop;
    BOOL bRenameOnCollision = FALSE;

    /* Build a double null terminated list of C strings from source paths */
    for (UINT i = 0; i < cidl; i++)
    {
        ret = pSFFrom->GetDisplayNameOf(apidl[i], SHGDN_FORPARSING, &strretFrom);
        if (FAILED(ret))
            goto cleanup;

        ret = StrRetToBufW(&strretFrom, NULL, pwszListPos, MAX_PATH);
        if (FAILED(ret))
            goto cleanup;

        pwszListPos += lstrlenW(pwszListPos) + 1;
    }
    /* Append the final null. */
    *pwszListPos = L'\0';

    /* Build a double null terminated target (this path) */
    ret = StringCchCopyW(wszDstPath, MAX_PATH, m_sPathTarget);
    if (FAILED(ret))
        goto cleanup;

    wszDstPath[lstrlenW(wszDstPath) + 1] = UNICODE_NULL;

    /* Set bRenameOnCollision to TRUE if necesssary */
    if (bCopy)
    {
        WCHAR szPath1[MAX_PATH], szPath2[MAX_PATH];
        GetFullPathNameW(pwszSrcPathsList, _countof(szPath1), szPath1, NULL);
        GetFullPathNameW(wszDstPath, _countof(szPath2), szPath2, NULL);
        PathRemoveFileSpecW(szPath1);
        if (_wcsicmp(szPath1, szPath2) == 0)
            bRenameOnCollision = TRUE;
    }

    ZeroMemory(&fop, sizeof(fop));
    fop.hwnd = m_hwndSite;
    fop.wFunc = bCopy ? FO_COPY : FO_MOVE;
    fop.pFrom = pwszSrcPathsList;
    fop.pTo = wszDstPath;
    fop.fFlags = GetDefaultFileOpFlags(pDO);
    if (bRenameOnCollision)
        fop.fFlags |= FOF_RENAMEONCOLLISION;

    return RunFileDrop(fop, wszDstPath, useWorker);

cleanup:
    HeapFree(GetProcessHeap(), 0, pwszSrcPathsList);
    return ret;
}

int SHELL_ConfirmMsgBox(HWND hWnd, LPWSTR lpszText, LPWSTR lpszCaption, HICON hIcon, BOOL bYesToAll);

static bool SHELL_IsSafeRelativeName(LPCWSTR Name)
{
    if (!*Name || *Name == L'\\' || *Name == L'/' || wcschr(Name, L':'))
        return false;

    for (LPCWSTR Part = Name; *Part;)
    {
        size_t Length = wcscspn(Part, L"\\/");
        if (Length == 0 ||
            (Length == 1 && Part[0] == L'.') ||
            (Length == 2 && Part[0] == L'.' && Part[1] == L'.'))
        {
            return false;
        }
        Part += Length;
        if (*Part)
            ++Part;
    }
    return true;
}

static int SHELL_ConfirmOverwriteFile(HWND hWnd, LPCWSTR pszPath, BOOL bYesToAll)
{
    WCHAR szCaption[255], szText[255], szBuffer[MAX_PATH + 256];
    DWORD_PTR args[1] = { (DWORD_PTR)PathFindFileNameW(pszPath) };

    LoadStringW(shell32_hInstance, IDS_OVERWRITEFILE_CAPTION, szCaption, _countof(szCaption));
    LoadStringW(shell32_hInstance, IDS_OVERWRITEFILE_TEXT, szText, _countof(szText));
    FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY,
                   szText, 0, 0, szBuffer, _countof(szBuffer), (va_list*)args);
    HICON hIcon = LoadIconW(shell32_hInstance, MAKEINTRESOURCEW(IDI_SHELL_FOLDER_MOVE2));
    return SHELL_ConfirmMsgBox(hWnd, szBuffer, szCaption, hIcon, bYesToAll);
}

struct FILECONTENTS_PROGRESS
{
    IOperationsProgressDialog *pDialog;
    ULONGLONG TotalSize;
    ULONGLONG TotalItems;
    ULONGLONG DoneSize;
    ULONGLONG DoneItems;

    void Update()
    {
        if (!pDialog)
            return;
        pDialog->UpdateProgress(TotalSize ? DoneSize : DoneItems, TotalSize ? TotalSize : TotalItems,
                                DoneSize, TotalSize, DoneItems, TotalItems);
    }

    bool Cancelled()
    {
        if (!pDialog)
            return false;

        PDOPSTATUS Status = PDOPS_RUNNING;
        while (SUCCEEDED(pDialog->GetOperationStatus(&Status)) && Status == PDOPS_PAUSED)
            Sleep(50);
        return Status == PDOPS_CANCELLED || Status == PDOPS_STOPPED;
    }

    void Block(BOOL bBlocked)
    {
        if (!pDialog)
            return;

        if (bBlocked)
        {
            pDialog->SetMode((PDMODE)(PDM_RUN | PDM_ERRORSBLOCKING));
            pDialog->PauseTimer();
        }
        else
        {
            pDialog->ResumeTimer();
            pDialog->SetMode(PDM_RUN);
        }
    }
};

static HRESULT
SHELL_SaveFileContents(LPCWSTR pszPath, DWORD dwDisposition, const FILEDESCRIPTORW &Descriptor,
                       STGMEDIUM &Medium, FILECONTENTS_PROGRESS &Progress)
{
    const ULONG cbBuffer = 0x10000;
    CHeapPtr<BYTE> Buffer;
    if (!Buffer.Allocate(cbBuffer))
        return E_OUTOFMEMORY;

    HANDLE hFile = CreateFileW(pszPath, GENERIC_WRITE, 0, NULL, dwDisposition, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());

    HRESULT hr = S_OK;
    DWORD cbWritten;
    if (Medium.tymed == TYMED_ISTREAM)
    {
        for (;;)
        {
            ULONG cbRead = 0;
            hr = Medium.pstm->Read(Buffer, cbBuffer, &cbRead);
            if (FAILED(hr) || !cbRead)
                break;

            if (!WriteFile(hFile, Buffer, cbRead, &cbWritten, NULL))
            {
                hr = HRESULT_FROM_WIN32(GetLastError());
                break;
            }
            if (cbWritten != cbRead)
            {
                hr = HRESULT_FROM_WIN32(ERROR_DISK_FULL);
                break;
            }

            Progress.DoneSize += cbRead;
            Progress.Update();
            if (Progress.Cancelled())
            {
                hr = HRESULT_FROM_WIN32(ERROR_CANCELLED);
                break;
            }
        }
        if (SUCCEEDED(hr))
            hr = S_OK;
    }
    else if (Medium.tymed == TYMED_HGLOBAL)
    {
        SIZE_T cbData = GlobalSize(Medium.hGlobal);
        if ((Descriptor.dwFlags & FD_FILESIZE) && !Descriptor.nFileSizeHigh && Descriptor.nFileSizeLow < cbData)
            cbData = Descriptor.nFileSizeLow;

        PVOID pData = GlobalLock(Medium.hGlobal);
        if (!pData && cbData)
        {
            hr = E_FAIL;
        }
        else if (cbData > MAXDWORD)
        {
            hr = HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        }
        else if (cbData && !WriteFile(hFile, pData, (DWORD)cbData, &cbWritten, NULL))
        {
            hr = HRESULT_FROM_WIN32(GetLastError());
        }
        else
        {
            Progress.DoneSize += cbData;
            Progress.Update();
        }
        if (pData)
            GlobalUnlock(Medium.hGlobal);
    }
    else
    {
        hr = DV_E_TYMED;
    }

    if (SUCCEEDED(hr))
    {
        SetFileTime(hFile,
                    (Descriptor.dwFlags & FD_CREATETIME) ? &Descriptor.ftCreationTime : NULL,
                    (Descriptor.dwFlags & FD_ACCESSTIME) ? &Descriptor.ftLastAccessTime : NULL,
                    (Descriptor.dwFlags & FD_WRITESTIME) ? &Descriptor.ftLastWriteTime : NULL);
    }
    CloseHandle(hFile);

    if (FAILED(hr))
    {
        DeleteFileW(pszPath);
        return hr;
    }

    const DWORD dwSettable = FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN |
                             FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE;
    if ((Descriptor.dwFlags & FD_ATTRIBUTES) && (Descriptor.dwFileAttributes & dwSettable))
        SetFileAttributesW(pszPath, Descriptor.dwFileAttributes & dwSettable);
    return S_OK;
}

static SRWLOCK fileDropTargetsLock = SRWLOCK_INIT;
static CFSDropTarget *fileDropTargets;

CFSDropTarget::CFSDropTarget():
    m_cfShellIDList(0),
    m_cfFileDescriptor(0),
    m_cfFileContents(0),
    m_fAcceptFmt(FALSE),
    m_sPathTarget(NULL),
    m_hwndSite(NULL),
    m_grfKeyState(0),
    m_AllowedEffects(0)
{
    AcquireSRWLockExclusive(&fileDropTargetsLock);
    m_nextTarget = fileDropTargets;
    m_previousLink = &fileDropTargets;
    if (m_nextTarget)
        m_nextTarget->m_previousLink = &m_nextTarget;
    fileDropTargets = this;
    ReleaseSRWLockExclusive(&fileDropTargetsLock);
}

HRESULT CFSDropTarget::Initialize(LPWSTR PathTarget)
{
    m_cfShellIDList = RegisterClipboardFormatW(CFSTR_SHELLIDLIST);
    if (!m_cfShellIDList)
        return E_FAIL;

    m_cfFileDescriptor = RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    m_cfFileContents = RegisterClipboardFormatW(CFSTR_FILECONTENTSW);

    if (!PathTarget)
        return S_OK;
    return SHStrDupW(PathTarget, &m_sPathTarget);
}

BOOL CFSDropTarget::_HasFileContents(IDataObject *pDataObject)
{
    FORMATETC fmt;

    InitFormatEtc(fmt, CF_HDROP, TYMED_HGLOBAL);
    if (pDataObject->QueryGetData(&fmt) == S_OK)
        return FALSE;

    InitFormatEtc(fmt, m_cfFileDescriptor, TYMED_HGLOBAL);
    if (pDataObject->QueryGetData(&fmt) != S_OK)
        return FALSE;

    InitFormatEtc(fmt, m_cfFileContents, TYMED_ISTREAM);
    if (pDataObject->QueryGetData(&fmt) == S_OK)
        return TRUE;

    InitFormatEtc(fmt, m_cfFileContents, TYMED_HGLOBAL);
    return pDataObject->QueryGetData(&fmt) == S_OK;
}

HRESULT CFSDropTarget::_CopyFileContents(IDataObject *pDataObject)
{
    FORMATETC fmt;
    STGMEDIUM medium;

    InitFormatEtc(fmt, m_cfFileDescriptor, TYMED_HGLOBAL);
    HRESULT hr = pDataObject->GetData(&fmt, &medium);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    FILEGROUPDESCRIPTORW *pGroup = (FILEGROUPDESCRIPTORW*)GlobalLock(medium.hGlobal);
    SIZE_T cbGroup = GlobalSize(medium.hGlobal);
    if (!pGroup || cbGroup < FIELD_OFFSET(FILEGROUPDESCRIPTORW, fgd) ||
        pGroup->cItems > (cbGroup - FIELD_OFFSET(FILEGROUPDESCRIPTORW, fgd)) / sizeof(FILEDESCRIPTORW))
    {
        if (pGroup)
            GlobalUnlock(medium.hGlobal);
        ReleaseStgMedium(&medium);
        return E_INVALIDARG;
    }

    FILECONTENTS_PROGRESS Progress = {};
    BOOL bProgressUI = FALSE;
    Progress.TotalItems = pGroup->cItems;
    for (UINT i = 0; i < pGroup->cItems; ++i)
    {
        const FILEDESCRIPTORW &Descriptor = pGroup->fgd[i];
        if (Descriptor.dwFlags & FD_PROGRESSUI)
            bProgressUI = TRUE;
        if (Descriptor.dwFlags & FD_FILESIZE)
            Progress.TotalSize += ((ULONGLONG)Descriptor.nFileSizeHigh << 32) | Descriptor.nFileSizeLow;
    }

    CComPtr<IOperationsProgressDialog> pDialog;
    if (bProgressUI &&
        SUCCEEDED(CoCreateInstance(CLSID_ProgressDialog, NULL, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARG(IOperationsProgressDialog, &pDialog))) &&
        SUCCEEDED(pDialog->StartProgressDialog(m_hwndSite, OPPROGDLG_DEFAULT)))
    {
        CComPtr<IShellItem> psiTarget;
        SHCreateItemFromParsingName(m_sPathTarget, NULL, IID_PPV_ARG(IShellItem, &psiTarget));

        pDialog->SetOperation(SPACTION_COPYING);
        pDialog->SetMode(PDM_RUN);
        pDialog->ResetTimer();
        pDialog->UpdateLocations(NULL, psiTarget, NULL);
        Progress.pDialog = pDialog;
        Progress.Update();
    }

    BOOL bYesToAll = FALSE;
    for (UINT i = 0; SUCCEEDED(hr) && i < pGroup->cItems; ++i)
    {
        const FILEDESCRIPTORW &Descriptor = pGroup->fgd[i];
        WCHAR szPath[MAX_PATH], szFolder[MAX_PATH];

        if (wcsnlen(Descriptor.cFileName, _countof(Descriptor.cFileName)) == _countof(Descriptor.cFileName) ||
            !SHELL_IsSafeRelativeName(Descriptor.cFileName) ||
            !PathCombineW(szPath, m_sPathTarget, Descriptor.cFileName))
        {
            hr = HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
            break;
        }

        if ((Descriptor.dwFlags & FD_ATTRIBUTES) && (Descriptor.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        {
            int err = SHCreateDirectoryExW(NULL, szPath, NULL);
            if (err != ERROR_SUCCESS && err != ERROR_ALREADY_EXISTS && err != ERROR_FILE_EXISTS)
                hr = HRESULT_FROM_WIN32(err);
            Progress.DoneItems++;
            Progress.Update();
            continue;
        }

        StringCchCopyW(szFolder, _countof(szFolder), szPath);
        PathRemoveFileSpecW(szFolder);
        if (!PathIsDirectoryW(szFolder))
        {
            int err = SHCreateDirectoryExW(NULL, szFolder, NULL);
            if (err != ERROR_SUCCESS && err != ERROR_ALREADY_EXISTS && err != ERROR_FILE_EXISTS)
            {
                hr = HRESULT_FROM_WIN32(err);
                break;
            }
        }

        ULONGLONG ItemSize = 0;
        if (Descriptor.dwFlags & FD_FILESIZE)
            ItemSize = ((ULONGLONG)Descriptor.nFileSizeHigh << 32) | Descriptor.nFileSizeLow;
        ULONGLONG ItemEnd = Progress.DoneSize + ItemSize;

        DWORD dwDisposition = CREATE_NEW;
        if (PathFileExistsW(szPath))
        {
            if (!bYesToAll)
            {
                Progress.Block(TRUE);
                int Answer = SHELL_ConfirmOverwriteFile(m_hwndSite, szPath, pGroup->cItems > 1);
                Progress.Block(FALSE);
                if (Answer == IDC_YESTOALL)
                {
                    bYesToAll = TRUE;
                }
                else if (Answer == IDNO)
                {
                    Progress.DoneSize = ItemEnd;
                    Progress.DoneItems++;
                    Progress.Update();
                    continue;
                }
                else if (Answer != IDYES)
                {
                    hr = HRESULT_FROM_WIN32(ERROR_CANCELLED);
                    break;
                }
            }
            dwDisposition = CREATE_ALWAYS;
        }

        STGMEDIUM contents;
        FORMATETC fmtContents = { (CLIPFORMAT)m_cfFileContents, NULL, DVASPECT_CONTENT, (LONG)i,
                                  TYMED_ISTREAM | TYMED_HGLOBAL };
        hr = pDataObject->GetData(&fmtContents, &contents);
        if (FAILED(hr))
            break;

        if (dwDisposition == CREATE_ALWAYS)
            SetFileAttributesW(szPath, FILE_ATTRIBUTE_NORMAL);

        hr = SHELL_SaveFileContents(szPath, dwDisposition, Descriptor, contents, Progress);
        ReleaseStgMedium(&contents);
        if (FAILED(hr))
            break;

        SHChangeNotify(dwDisposition == CREATE_NEW ? SHCNE_CREATE : SHCNE_UPDATEITEM, SHCNF_PATHW, szPath, NULL);
        if (Progress.DoneSize < ItemEnd)
            Progress.DoneSize = ItemEnd;
        Progress.DoneItems++;
        Progress.Update();
    }

    if (pDialog)
        pDialog->StopProgressDialog();

    GlobalUnlock(medium.hGlobal);
    ReleaseStgMedium(&medium);

    if (FAILED(hr) && hr != HRESULT_FROM_WIN32(ERROR_CANCELLED))
        SHELL_ErrorBox(m_hwndSite, hr);
    return hr;
}

CFSDropTarget::~CFSDropTarget()
{
    AcquireSRWLockExclusive(&fileDropTargetsLock);
    *m_previousLink = m_nextTarget;
    if (m_nextTarget)
        m_nextTarget->m_previousLink = m_previousLink;
    ReleaseSRWLockExclusive(&fileDropTargetsLock);
    SHFree(m_sPathTarget);
}

BOOL
CFSDropTarget::_GetUniqueFileName(LPCWSTR pwszBasePath, LPCWSTR pwszExt, LPWSTR pwszTarget, BOOL bShortcut)
{
    WCHAR wszLink[40];

    if (!bShortcut)
    {
        if (!LoadStringW(shell32_hInstance, IDS_LNK_FILE, wszLink, _countof(wszLink)))
            wszLink[0] = L'\0';
    }

    if (!bShortcut)
        _swprintf(pwszTarget, L"%s%s%s", wszLink, pwszBasePath, pwszExt);
    else
        _swprintf(pwszTarget, L"%s%s", pwszBasePath, pwszExt);

    for (UINT i = 2; PathFileExistsW(pwszTarget); ++i)
    {
        if (!bShortcut)
            _swprintf(pwszTarget, L"%s%s (%u)%s", wszLink, pwszBasePath, i, pwszExt);
        else
            _swprintf(pwszTarget, L"%s (%u)%s", pwszBasePath, i, pwszExt);
    }

    return TRUE;
}

/****************************************************************************
 * IDropTarget implementation
 */
BOOL CFSDropTarget::_QueryDrop(DWORD dwKeyState, LPDWORD pdwEffect)
{
    /* TODO Windows does different drop effects if dragging across drives.
    i.e., it will copy instead of move if the directories are on different disks. */
    GetDefaultCopyMoveEffect();

    DWORD dwEffect = m_dwDefaultEffect;

    if (IsAltShortcutDrag(dwKeyState))
    {
        *pdwEffect &= m_fAcceptFmt ? m_AllowedEffects & D_LINK : D_NONE;
        return (dwEffect & *pdwEffect) != 0;
    }

    *pdwEffect = DROPEFFECT_NONE;
    if (m_fAcceptFmt) { /* Does our interpretation of the keystate ... */
        *pdwEffect = KeyStateToDropEffect(dwKeyState);

        // Transform disallowed move to a copy
        if ((*pdwEffect & D_MOVE) && (m_AllowedEffects & (D_MOVE | D_COPY)) == D_COPY)
            *pdwEffect = D_COPY;

        *pdwEffect &= m_AllowedEffects;

        if (*pdwEffect == DROPEFFECT_NONE)
            *pdwEffect = dwEffect;

        /* ... matches the desired effect ? */
        if (dwEffect & *pdwEffect) {
            return TRUE;
        }
    }
    return FALSE;
}

UINT CFSDropTarget::TrackPopupMenu(HMENU hMenu, const POINTL &pt)
{
    /* We shouldn't use the site window here because the menu should work even when we don't have a site */
    HWND hwndDummy = CreateWindowEx(0, WC_STATIC, NULL, WS_DISABLED | WS_CLIPSIBLINGS | WS_BORDER,
                                    pt.x, pt.y, 1, 1, NULL, NULL, NULL, NULL);

    SetForegroundWindow(hwndDummy); // Required for aborting by pressing Esc when dragging from Explorer to desktop
    UINT uCommand = ::TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTBUTTON | TPM_RIGHTBUTTON,
                                     pt.x, pt.y, 0, hwndDummy, NULL);
    DestroyWindow(hwndDummy);
    return uCommand;
}

HRESULT CFSDropTarget::_GetEffectFromMenu(IDataObject *pDataObject, POINTL pt, DWORD *pdwEffect, DWORD dwAvailableEffects)
{
    HMENU hmenu = LoadMenuW(shell32_hInstance, MAKEINTRESOURCEW(IDM_DRAGFILE));
    if (!hmenu)
        return E_OUTOFMEMORY;
    HMENU hpopupmenu = GetSubMenu(hmenu, 0);

    SHELL_LimitDropEffectToItemAttributes(pDataObject, &dwAvailableEffects);
    if ((dwAvailableEffects & DROPEFFECT_COPY) == 0)
        DeleteMenu(hpopupmenu, IDM_COPYHERE, MF_BYCOMMAND);
    if ((dwAvailableEffects & DROPEFFECT_MOVE) == 0)
        DeleteMenu(hpopupmenu, IDM_MOVEHERE, MF_BYCOMMAND);
    if ((dwAvailableEffects & DROPEFFECT_LINK) == 0 && (dwAvailableEffects & (DROPEFFECT_COPY | DROPEFFECT_MOVE)))
        DeleteMenu(hpopupmenu, IDM_LINKHERE, MF_BYCOMMAND);

    ShellFrame::SetMenuGlyph(hpopupmenu, IDM_COPYHERE, FALSE, L"copy_16_regular");
    ShellFrame::SetMenuGlyph(hpopupmenu, IDM_MOVEHERE, FALSE, L"folder_arrow_right_16_regular");
    ShellFrame::SetMenuGlyph(hpopupmenu, IDM_LINKHERE, FALSE, L"link_16_regular");
    ShellFrame::SetMenuGlyph(hpopupmenu, GetMenuItemCount(hpopupmenu) - 1, TRUE, L"dismiss_16_regular");

    GetDefaultCopyMoveEffect();
    if (*pdwEffect & dwAvailableEffects & DROPEFFECT_COPY)
        SetMenuDefaultItem(hpopupmenu, IDM_COPYHERE, FALSE);
    else if (*pdwEffect & dwAvailableEffects & DROPEFFECT_MOVE)
        SetMenuDefaultItem(hpopupmenu, IDM_MOVEHERE, FALSE);
    else if (dwAvailableEffects & DROPEFFECT_LINK)
        SetMenuDefaultItem(hpopupmenu, IDM_LINKHERE, FALSE);

    CRegKeyHandleArray keys;
    HDCIA hDCIA = DCIA_Create();
    HDCMA hDCMA = DCMA_Create();
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> pidlFolder(SHELL32_CreateSimpleIDListFromPath(m_sPathTarget, FILE_ATTRIBUTE_DIRECTORY));
    if (hDCMA && hDCIA && pidlFolder)
    {
        AddPidlClassKeysToArray(pidlFolder, keys, keys);
        for (UINT i = 0; i < keys; ++i)
            DCIA_AddShellExSubkey(hDCIA, keys[i], L"DragDropHandlers");

        QCMINFO qcmi = { hpopupmenu, 0, DROPIDM_EXTFIRST, DROPIDM_EXTLAST };
        DCMA_InsertMenuItems(hDCMA, hDCIA, pidlFolder, pDataObject, keys, keys, &qcmi, 0, m_site);
    }

    UINT uCommand = TrackPopupMenu(hpopupmenu, pt);

    HRESULT hr = S_FALSE; // S_FALSE means we did not handle the command
    C_ASSERT(IDM_COPYHERE < DROPIDM_EXTFIRST && IDM_MOVEHERE < DROPIDM_EXTFIRST &&
             IDM_LINKHERE < DROPIDM_EXTFIRST && DROPIDM_EXTFIRST > 0);
    if (uCommand >= DROPIDM_EXTFIRST && uCommand <= DROPIDM_EXTLAST)
    {
        CMINVOKECOMMANDINFO ici = { sizeof(ici), 0, m_hwndSite, MAKEINTRESOURCEA(uCommand - DROPIDM_EXTFIRST) };
        ici.nShow = SW_SHOW;
        if (m_grfKeyState & MK_SHIFT)
            ici.fMask |= CMIC_MASK_SHIFT_DOWN;
        if (m_grfKeyState & MK_CONTROL)
            ici.fMask |= CMIC_MASK_CONTROL_DOWN;
        DCMA_InvokeCommand(hDCMA, &ici);
        hr = S_OK;
        *pdwEffect = DROPEFFECT_NONE;
    }
    else if (uCommand == 0)
    {
        hr = S_OK;
        *pdwEffect = DROPEFFECT_NONE;
    }
    else if (uCommand == IDM_COPYHERE)
        *pdwEffect = DROPEFFECT_COPY;
    else if (uCommand == IDM_MOVEHERE)
        *pdwEffect = DROPEFFECT_MOVE;
    else if (uCommand == IDM_LINKHERE)
        *pdwEffect = DROPEFFECT_LINK;
    else
        hr = E_UNEXPECTED;

    DCMA_Destroy(hDCMA);
    DCIA_Destroy(hDCIA);
    DestroyMenu(hmenu);
    return hr;
}

HRESULT CFSDropTarget::_RepositionItems(IShellFolderView *psfv, IDataObject *pdtobj, POINTL pt)
{
    CComPtr<IFolderView> pfv;
    POINT ptDrag;
    HRESULT hr = psfv->QueryInterface(IID_PPV_ARG(IFolderView, &pfv));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    hr = psfv->GetDragPoint(&ptDrag);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    PIDLIST_ABSOLUTE pidlFolder;
    PUITEMID_CHILD *apidl;
    UINT cidl;
    hr = SH_GetApidlFromDataObject(pdtobj, &pidlFolder, &apidl, &cidl);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    CComHeapPtr<POINT> apt;
    if (!apt.Allocate(cidl))
    {
        SHFree(pidlFolder);
        _ILFreeaPidl(apidl, cidl);
        return E_OUTOFMEMORY;
    }

    for (UINT i = 0; i<cidl; i++)
    {
        pfv->GetItemPosition(apidl[i], &apt[i]);
        apt[i].x += pt.x - ptDrag.x;
        apt[i].y += pt.y - ptDrag.y;
    }

    pfv->SelectAndPositionItems(cidl, apidl, apt, SVSI_SELECT);

    SHFree(pidlFolder);
    _ILFreeaPidl(apidl, cidl);
    return S_OK;
}

HRESULT WINAPI CFSDropTarget::DragEnter(IDataObject *pDataObject,
                                        DWORD dwKeyState, POINTL pt, DWORD *pdwEffect)
{
    TRACE("(%p)->(DataObject=%p)\n", this, pDataObject);

    const BOOL bAnyKeyMod = dwKeyState & (MK_SHIFT | MK_CONTROL);
    m_AllowedEffects = *pdwEffect;

    if (!m_sPathTarget)
    {
        m_fAcceptFmt = FALSE;
        *pdwEffect = DROPEFFECT_NONE;
    }
    if (*pdwEffect == DROPEFFECT_NONE)
        return S_OK;

    FORMATETC fmt;
    FORMATETC fmt2;
    m_fAcceptFmt = FALSE;

    InitFormatEtc (fmt, m_cfShellIDList, TYMED_HGLOBAL);
    InitFormatEtc (fmt2, CF_HDROP, TYMED_HGLOBAL);

    if (SUCCEEDED(pDataObject->QueryGetData(&fmt)))
        m_fAcceptFmt = TRUE;
    else if (SUCCEEDED(pDataObject->QueryGetData(&fmt2)))
        m_fAcceptFmt = TRUE;

    if (_HasFileContents(pDataObject))
    {
        m_fAcceptFmt = TRUE;
        *pdwEffect &= DROPEFFECT_COPY;
    }

    m_grfKeyState = dwKeyState;

    SHELL_LimitDropEffectToItemAttributes(pDataObject, pdwEffect);
    m_AllowedEffects = *pdwEffect;
    m_dwDefaultEffect = m_AllowedEffects;
    switch (*pdwEffect & (D_COPY | D_MOVE | D_LINK))
    {
        case D_COPY | D_MOVE:
            if (dwKeyState & MK_CONTROL)
                m_dwDefaultEffect = D_COPY;
            else
                m_dwDefaultEffect = D_MOVE;
            break;
        case D_COPY | D_MOVE | D_LINK:
            if ((dwKeyState & (MK_SHIFT | MK_CONTROL)) == (MK_SHIFT | MK_CONTROL))
                m_dwDefaultEffect = D_LINK;
            else if ((dwKeyState & (MK_SHIFT | MK_CONTROL)) == MK_CONTROL)
                m_dwDefaultEffect = D_COPY;
            else
                m_dwDefaultEffect = D_MOVE;
            break;
        case D_COPY | D_LINK:
            if ((dwKeyState & (MK_SHIFT | MK_CONTROL)) == (MK_SHIFT | MK_CONTROL))
                m_dwDefaultEffect = D_LINK;
            else
                m_dwDefaultEffect = D_COPY;
            break;
        case D_MOVE | D_LINK:
            if ((dwKeyState & (MK_SHIFT | MK_CONTROL)) == (MK_SHIFT | MK_CONTROL))
                m_dwDefaultEffect = D_LINK;
            else
                m_dwDefaultEffect = D_MOVE;
            break;
    }

    STGMEDIUM medium;
    if (SUCCEEDED(pDataObject->GetData(&fmt2, &medium)))
    {
        WCHAR wstrFirstFile[MAX_PATH];
        if (DragQueryFileW((HDROP)medium.hGlobal, 0, wstrFirstFile, _countof(wstrFirstFile)))
        {
            if (!PathIsSameDrive(wstrFirstFile, m_sPathTarget) && m_dwDefaultEffect != D_LINK)
            {
                m_dwDefaultEffect = DROPEFFECT_COPY;
            }

            if (!bAnyKeyMod && PathIsDriveRoot(wstrFirstFile) && (m_AllowedEffects & DROPEFFECT_LINK))
            {
                m_dwDefaultEffect = DROPEFFECT_LINK; // Don't copy a drive by default
            }
        }
        ReleaseStgMedium(&medium);
    }

    if (!m_fAcceptFmt)
        m_AllowedEffects = DROPEFFECT_NONE;
    else if (IsAltShortcutDrag(dwKeyState))
        *pdwEffect = DROPEFFECT_LINK;
    else
        *pdwEffect = m_dwDefaultEffect;
    *pdwEffect &= m_AllowedEffects;

    return S_OK;
}

HRESULT WINAPI CFSDropTarget::DragOver(DWORD dwKeyState, POINTL pt,
                                       DWORD *pdwEffect)
{
    TRACE("(%p)\n", this);

    if (!pdwEffect)
        return E_INVALIDARG;

    m_grfKeyState = dwKeyState;

    if (!m_sPathTarget)
    {
        *pdwEffect = DROPEFFECT_NONE;
        return S_OK;
    }

    _QueryDrop(dwKeyState, pdwEffect);

    return S_OK;
}

HRESULT WINAPI CFSDropTarget::DragLeave()
{
    TRACE("(%p)\n", this);

    m_fAcceptFmt = FALSE;

    return S_OK;
}

void CFSDropTarget::SimulateClipboardPaste(IDropTarget *target, IDataObject *data, DWORD keyState)
{
    AcquireSRWLockShared(&fileDropTargetsLock);
    CFSDropTarget *folder = fileDropTargets;
    while (folder && static_cast<IDropTarget *>(folder) != target)
        folder = folder->m_nextTarget;
    ReleaseSRWLockShared(&fileDropTargetsLock);

    if (!folder)
    {
        SHSimulateDrop(target, data, keyState, NULL, NULL);
        return;
    }
    POINTL point = {};
    DWORD effect = DROPEFFECT_LINK | DROPEFFECT_MOVE | DROPEFFECT_COPY;
    folder->DragEnter(data, keyState, point, &effect);
    if (effect)
        folder->_Drop(data, keyState, point, &effect, true);
    else
        folder->DragLeave();
}

HRESULT WINAPI CFSDropTarget::Drop(IDataObject *data, DWORD keyState, POINTL point, DWORD *effect)
{
    return _Drop(data, keyState, point, effect, false);
}

BOOL CFSDropTarget::_StartDropThread(IDataObject *pDataObject, DWORD dwKeyState, POINTL pt, DWORD dwEffect)
{
    _DoDropData *data = static_cast<_DoDropData*>(HeapAlloc(GetProcessHeap(), 0, sizeof(_DoDropData)));

    if (!data)
        return FALSE;
    if (FAILED(CoMarshalInterThreadInterfaceInStream(IID_IDataObject, pDataObject, &data->pStream)))
    {
        HeapFree(GetProcessHeap(), 0, data);
        return FALSE;
    }
    // The window may be closed before the thread ends, and a target for a folder in it exists only while something is dropped.
    AddRef();
    data->This = this;
    data->dwKeyState = dwKeyState;
    data->pt = pt;
    data->pdwEffect = dwEffect;
    if (SHCreateThread(CFSDropTarget::_DoDropThreadProc, data, CTF_COINIT | CTF_PROCESS_REF, NULL))
        return TRUE;
    CoReleaseMarshalData(data->pStream);
    data->pStream->Release();
    HeapFree(GetProcessHeap(), 0, data);
    Release();
    return FALSE;
}

/* The source is free to go once Drop returns, unless it offers IAsyncOperation */
HRESULT CFSDropTarget::_CopyDataObject(IDataObject *pDataObject, IDataObject **ppCopy)
{
    CDataObjectHIDA lpcida(pDataObject);
    PIDLIST_ABSOLUTE pidl;
    PITEMID_CHILD *apidl;
    HRESULT hr;

    if (FAILED(lpcida.hr()))
        return lpcida.hr();
    apidl = _ILCopyCidaToaPidl(&pidl, lpcida);
    if (!apidl)
        return E_OUTOFMEMORY;
    hr = SHCreateDataObject(pidl, lpcida->cidl, const_cast<PCUITEMID_CHILD_ARRAY>(apidl), NULL, IID_PPV_ARG(IDataObject, ppCopy));
    if (SUCCEEDED(hr))
    {
        DWORD flags = GetDefaultFileOpFlags(pDataObject);

        hr = DataObj_SetDWORD(*ppCopy, g_cf_FileOpFlags, flags);
    }
    SHFree(pidl);
    _ILFreeaPidl(apidl, lpcida->cidl);
    return hr;
}

HRESULT CFSDropTarget::_Drop(IDataObject *pDataObject, DWORD dwKeyState, POINTL pt, DWORD *pdwEffect,
                             bool fromClipboard)
{
    TRACE("(%p) object dropped, effect %u\n", this, *pdwEffect);

    if (!pdwEffect)
        return E_INVALIDARG;

    if (!m_sPathTarget)
    {
        *pdwEffect = DROPEFFECT_NONE;
        return S_OK;
    }

    IUnknown_GetWindow(m_site, &m_hwndSite);

    DWORD dwAvailableEffects = *pdwEffect;

    _QueryDrop(dwKeyState, pdwEffect);

    TRACE("pdwEffect: 0x%x, m_dwDefaultEffect: 0x%x, dwAvailableEffects: 0x%x\n", *pdwEffect, m_dwDefaultEffect, dwAvailableEffects);

    if (m_grfKeyState & MK_RBUTTON)
    {
        HRESULT hr = _GetEffectFromMenu(pDataObject, pt, pdwEffect, dwAvailableEffects);
        if (FAILED_UNEXPECTEDLY(hr) || hr == S_OK)
            return hr;
    }

    if (IsAltShortcutDrag(dwKeyState) && !*pdwEffect)
        return S_OK;

    if (*pdwEffect == DROPEFFECT_MOVE && m_site)
    {
        CComPtr<IShellFolderView> psfv;
        HRESULT hr = IUnknown_QueryService(m_site, SID_SFolderView, IID_PPV_ARG(IShellFolderView, &psfv));
        if (SUCCEEDED(hr) && psfv->IsDropOnSource(this) == S_OK)
        {
            _RepositionItems(psfv, pDataObject, pt);
            return S_OK;
        }
    }

    BOOL fIsOpAsync = FALSE;
    CComPtr<IAsyncOperation> pAsyncOperation;

    if (SUCCEEDED(pDataObject->QueryInterface(IID_PPV_ARG(IAsyncOperation, &pAsyncOperation))))
    {
        if (SUCCEEDED(pAsyncOperation->GetAsyncMode(&fIsOpAsync)) && fIsOpAsync)
        {
            pAsyncOperation->StartOperation(NULL);
            if (_StartDropThread(pDataObject, dwKeyState, pt, *pdwEffect))
                return S_OK;
            pAsyncOperation->EndOperation(E_FAIL, NULL, DROPEFFECT_NONE);
        }
    }

    CComPtr<IUnknown> processReference;
    if (LntIsSlowPath(m_sPathTarget) && !_HasFileContents(pDataObject) && HoldProcess(&processReference))
    {
        CComPtr<IDataObject> pCopy;

        if (SUCCEEDED(_CopyDataObject(pDataObject, &pCopy)) && _StartDropThread(pCopy, dwKeyState, pt, *pdwEffect))
        {
            /* the source has nothing left to delete */
            if (*pdwEffect & DROPEFFECT_MOVE)
                *pdwEffect = DROPEFFECT_NONE;
            return S_OK;
        }
    }
    return _DoDrop(pDataObject, dwKeyState, pt, pdwEffect, fromClipboard);
}

HRESULT
WINAPI
CFSDropTarget::SetSite(IUnknown *pUnkSite)
{
    m_site = pUnkSite;
    return S_OK;
}

HRESULT
WINAPI
CFSDropTarget::GetSite(REFIID riid, void **ppvSite)
{
    if (!m_site)
        return E_FAIL;

    return m_site->QueryInterface(riid, ppvSite);
}

HRESULT CFSDropTarget::_DoDrop(IDataObject *pDataObject,
                               DWORD dwKeyState, POINTL pt, DWORD *pdwEffect, bool fromClipboard)
{
    TRACE("(%p) performing drop, effect %u\n", this, *pdwEffect);
    FORMATETC fmt;
    FORMATETC fmt2;
    STGMEDIUM medium;

    InitFormatEtc (fmt, m_cfShellIDList, TYMED_HGLOBAL);
    InitFormatEtc (fmt2, CF_HDROP, TYMED_HGLOBAL);

    HRESULT hr;
    bool bCopy = TRUE;
    bool bLinking = FALSE;

    /* Figure out what drop operation we're doing */
    if (pdwEffect)
    {
        TRACE("Current drop effect flag %i\n", *pdwEffect);
        if ((*pdwEffect & DROPEFFECT_MOVE) == DROPEFFECT_MOVE)
            bCopy = FALSE;
        if ((*pdwEffect & DROPEFFECT_LINK) == DROPEFFECT_LINK)
            bLinking = TRUE;
    }

    if (_HasFileContents(pDataObject))
        return _CopyFileContents(pDataObject);

    if (SUCCEEDED(hr = pDataObject->QueryGetData(&fmt)))
    {
        CDataObjectHIDA lpcida(pDataObject);
        if (FAILED(lpcida.hr()))
            return lpcida.hr();

        /* convert the data into pidl */
        LPITEMIDLIST pidl;
        LPITEMIDLIST *apidl = _ILCopyCidaToaPidl(&pidl, lpcida);
        if (!apidl)
        {
            return E_FAIL;
        }

        CComPtr<IShellFolder> psfDesktop;
        CComPtr<IShellFolder> psfFrom = NULL;

        /* Grab the desktop shell folder */
        hr = SHGetDesktopFolder(&psfDesktop);
        if (FAILED(hr))
        {
            ERR("SHGetDesktopFolder failed\n");
            SHFree(pidl);
            _ILFreeaPidl(apidl, lpcida->cidl);
            return E_FAIL;
        }

        /* Find source folder, this is where the clipboard data was copied from */
        if (_ILIsDesktop(pidl))
        {
            /* use desktop shell folder */
            psfFrom = psfDesktop;
        }
        else
        {
            hr = psfDesktop->BindToObject(pidl, NULL, IID_PPV_ARG(IShellFolder, &psfFrom));
            if (FAILED(hr))
            {
                ERR("no IShellFolder\n");
                SHFree(pidl);
                _ILFreeaPidl(apidl, lpcida->cidl);
                return E_FAIL;
            }
        }

        if (bLinking)
        {
            WCHAR wszNewLnk[MAX_PATH];

            TRACE("target path = %s\n", debugstr_w(m_sPathTarget));

            /* We need to create a link for each pidl in the copied items, so step through the pidls from the clipboard */
            for (UINT i = 0; i < lpcida->cidl; i++)
            {
                SFGAOF att = SHGetAttributes(psfFrom, apidl[i], SFGAO_FOLDER | SFGAO_STREAM | SFGAO_FILESYSTEM);
                CComHeapPtr<ITEMIDLIST_ABSOLUTE> pidlFull;
                hr = SHILCombine(pidl, apidl[i], &pidlFull);

                WCHAR targetName[MAX_PATH];
                if (SUCCEEDED(hr))
                {
                    // If the target is a file, we use SHGDN_FORPARSING because "NeverShowExt" will hide the ".lnk" extension.
                    // If the target is a virtual item, we ask for the friendly name because SHGDN_FORPARSING will return a GUID.
                    BOOL UseParsing = (att & (SFGAO_FILESYSTEM | SFGAO_FOLDER)) == SFGAO_FILESYSTEM;
                    DWORD ShgdnFor = UseParsing ? SHGDN_FORPARSING : SHGDN_FOREDITING;
                    hr = DisplayNameOfW(psfFrom, apidl[i], ShgdnFor | SHGDN_INFOLDER, targetName, _countof(targetName));
                }
                if (FAILED_UNEXPECTEDLY(hr))
                {
                    SHELL_ErrorBox(m_hwndSite, hr);
                    break;
                }
                SHELL_StripIllegalFsNameCharacters(targetName);

                WCHAR wszCombined[MAX_PATH + _countof(targetName)];
                PathCombineW(wszCombined, m_sPathTarget, targetName);

                // Check to see if the source is a link
                BOOL fSourceIsLink = FALSE;
                if (!_wcsicmp(PathFindExtensionW(targetName), L".lnk") && (att & (SFGAO_FOLDER | SFGAO_STREAM)) != SFGAO_FOLDER)
                {
                    fSourceIsLink = TRUE;
                    PathRemoveExtensionW(wszCombined);
                }
                else
                {
                    WCHAR wszShortcut[40];
                    if (LoadStringW(shell32_hInstance, IDS_LNK_FILE, wszShortcut, _countof(wszShortcut)))
                    {
                        StringCchCatW(wszCombined, _countof(wszCombined), L" - ");
                        StringCchCatW(wszCombined, _countof(wszCombined), wszShortcut);
                    }
                }

                // Create a pathname to save the new link.
                _GetUniqueFileName(wszCombined, L".lnk", wszNewLnk, TRUE);

                CComPtr<IPersistFile> ppf;
                if (fSourceIsLink)
                {
                    PWSTR pwszTargetFull;
                    hr = SHGetNameFromIDList(pidlFull, SIGDN_DESKTOPABSOLUTEPARSING, &pwszTargetFull);
                    if (!FAILED_UNEXPECTEDLY(hr))
                    {
                        hr = IShellLink_ConstructFromPath(pwszTargetFull, IID_PPV_ARG(IPersistFile, &ppf));
                        FAILED_UNEXPECTEDLY(hr);
                        SHFree(pwszTargetFull);
                    }
                }
                else
                {
                    CComPtr<IShellLinkW> pLink;
                    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &pLink));
                    if (!FAILED_UNEXPECTEDLY(hr))
                    {
                        hr = pLink->SetIDList(pidlFull);
                        if (!FAILED_UNEXPECTEDLY(hr))
                            hr = pLink->QueryInterface(IID_PPV_ARG(IPersistFile, &ppf));

                        PWSTR pwszPath, pSep;
                        if ((att & SFGAO_FILESYSTEM) && SUCCEEDED(SHGetNameFromIDList(pidlFull, SIGDN_FILESYSPATH, &pwszPath)))
                        {
                            if ((pSep = PathFindFileNameW(pwszPath)) > pwszPath)
                            {
                                pSep[-1] = UNICODE_NULL;
                                pLink->SetWorkingDirectory(pwszPath);
                            }
                            SHFree(pwszPath);
                        }
                    }
                }
                if (SUCCEEDED(hr))
                    hr = ppf->Save(wszNewLnk, !fSourceIsLink);
                if (FAILED_UNEXPECTEDLY(hr))
                {
                    SHELL_ErrorBox(m_hwndSite, hr);
                    break;
                }
                SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, wszNewLnk, NULL);
            }
        }
        else
        {
            bool useWorker = fromClipboard && pDataObject->QueryGetData(&fmt2) == S_OK;
            hr = _CopyItems(pDataObject, psfFrom, lpcida->cidl, (LPCITEMIDLIST*)apidl, bCopy, useWorker);
            /* TODO: also report the optimized move through CFSTR_PERFORMEDDROPEFFECT */
            if (hr == S_OK && !bCopy && !useWorker && pdwEffect)
                *pdwEffect = DROPEFFECT_NONE;
        }

        SHFree(pidl);
        _ILFreeaPidl(apidl, lpcida->cidl);
    }
    else if (SUCCEEDED(hr = pDataObject->QueryGetData(&fmt2)))
    {
        hr = pDataObject->GetData(&fmt2, &medium);
        if (FAILED(hr))
            return hr;
        PWSTR paths = NULL;
        const DROPFILES *drop = static_cast<const DROPFILES *>(GlobalLock(medium.hGlobal));
        hr = drop ? CopyDropPaths(drop, GlobalSize(medium.hGlobal), &paths) : DV_E_FORMATETC;
        if (drop)
            GlobalUnlock(medium.hGlobal);
        ReleaseStgMedium(&medium);
        if (hr != S_OK)
            return hr == S_FALSE ? S_OK : hr;

        WCHAR destination[MAX_PATH + 1] = {};
        hr = StringCchCopyW(destination, MAX_PATH, m_sPathTarget);
        if (FAILED(hr))
        {
            HeapFree(GetProcessHeap(), 0, paths);
            return hr;
        }
        SHFILEOPSTRUCTW operation = {};
        operation.pFrom = paths;
        operation.pTo = destination;
        operation.hwnd = m_hwndSite;
        operation.wFunc = bCopy ? FO_COPY : FO_MOVE;
        operation.fFlags = GetDefaultFileOpFlags(pDataObject);
        bool useWorker = !bLinking && (fromClipboard || LntIsSlowPath(m_sPathTarget));
        hr = RunFileDrop(operation, destination, useWorker);
        if (hr == S_OK && !bCopy && !fromClipboard && pdwEffect)
            *pdwEffect = DROPEFFECT_NONE;
        return hr;
    }
    else
    {
        ERR("No viable drop format\n");
        hr = E_FAIL;
    }
    return hr;
}

DWORD WINAPI CFSDropTarget::_DoDropThreadProc(LPVOID lpParameter)
{
    _DoDropData *data = static_cast<_DoDropData*>(lpParameter);
    CComPtr<IDataObject> pDataObject;
    HRESULT hr = CoGetInterfaceAndReleaseStream (data->pStream, IID_PPV_ARG(IDataObject, &pDataObject));

    if (SUCCEEDED(hr))
    {
        CComPtr<IAsyncOperation> pAsyncOperation;
        hr = data->This->_DoDrop(pDataObject, data->dwKeyState, data->pt, &data->pdwEffect);
        if (SUCCEEDED(pDataObject->QueryInterface(IID_PPV_ARG(IAsyncOperation, &pAsyncOperation))))
        {
            pAsyncOperation->EndOperation(hr, NULL, data->pdwEffect);
        }
    }
    //Release the CFSFolder and data object holds in the copying thread.
    data->This->Release();
    //Release the parameter from the heap.
    HeapFree(GetProcessHeap(), 0, data);
    return 0;
}

HRESULT CFSDropTarget_CreateInstance(LPWSTR sPathTarget, REFIID riid, LPVOID * ppvOut)
{
    return ShellObjectCreatorInit<CFSDropTarget>(sPathTarget, riid, ppvOut);
}
