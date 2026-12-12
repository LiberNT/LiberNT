/*
 * SHFileOperation
 *
 * Copyright 2000 Juergen Schmied
 * Copyright 2002 Andriy Palamarchuk
 * Copyright 2004 Dietrich Teickner (from Odin)
 * Copyright 2004 Rolf Kalbermatter
 * Copyright 2019-2023 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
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

#include "precomp.h"

WINE_DEFAULT_DEBUG_CHANNEL(shell);

#define IsAttrib(x, y)  ((INVALID_FILE_ATTRIBUTES != (x)) && ((x) & (y)))
#define IsAttribFile(x) (!((x) & FILE_ATTRIBUTE_DIRECTORY))
#define IsAttribDir(x)  IsAttrib(x, FILE_ATTRIBUTE_DIRECTORY)
#define IsDotDir(x)     ((x[0] == '.') && ((x[1] == 0) || ((x[1] == '.') && (x[2] == 0))))

#define FO_MASK         0xF

#define NEW_FILENAME_ON_COPY_TRIES 100

typedef struct
{
    SHFILEOPSTRUCTW *req;
    DWORD dwYesToAllMask;
    BOOL bManyItems;
    BOOL bManyFiles;
    UINT FileConflictAnswer;
    BOOL bCancelled;
    IOperationsProgressDialog *progress;
    FILEOP_PROGRESS *sharedProgress;
    ULARGE_INTEGER completedSize;
    ULARGE_INTEGER totalSize;
    ULONGLONG currentSize;
    ULONGLONG totalItems;
    ULONGLONG completedItems;
    FILEOPCALLBACK Callback;
    void *CallerCallbackData;
    HWND hWndOwner;
    BOOL bHasDisplayedError;
    DWORD dwFatalError;
} FILE_OPERATION;

#define ERROR_SHELL_INTERNAL_FILE_NOT_FOUND 1026

typedef struct
{
    DWORD attributes;
    LPWSTR szDirectory;
    LPWSTR szFilename;
    LPWSTR szFullPath;
    BOOL bFromWildcard;
    BOOL bFromRelative;
    BOOL bExists;
} FILE_ENTRY;

typedef struct
{
    FILE_ENTRY *feFiles;
    DWORD num_alloc;
    DWORD dwNumFiles;
    BOOL bAnyFromWildcard;
    BOOL bAnyDirectories;
    BOOL bAnyDontExist;
} FILE_LIST;

static DWORD SHNotifyCreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES sec);
static DWORD SHNotifyRemoveDirectoryW(LPCWSTR path);
static DWORD SHNotifyDeleteFileW(FILE_OPERATION *op, LPCWSTR path);
static DWORD SHNotifyMoveFileW(FILE_OPERATION *op, LPCWSTR src, LPCWSTR dest, BOOL isdir);
static DWORD SHNotifyCopyFileW(FILE_OPERATION *op, LPCWSTR src, LPCWSTR dest, BOOL bFailIfExists);
static DWORD SHFindAttrW(LPCWSTR pName, BOOL fileOnly);

DWORD WINAPI _FileOpCountManager(FILE_OPERATION *op, const FILE_LIST *flFrom);
static BOOL _FileOpCount(FILE_OPERATION *op, LPWSTR pwszBuf, BOOL bFolder, DWORD *ticks);

static BOOL _OperationCancelled(FILE_OPERATION *op)
{
    if (!op) return FALSE;
    if (op->progress)
    {
        PDOPSTATUS status = PDOPS_RUNNING;
        do
        {
            if (FAILED(op->progress->GetOperationStatus(&status))) break;
            if (status == PDOPS_CANCELLED || status == PDOPS_STOPPED) op->bCancelled = TRUE;
            if (status == PDOPS_PAUSED && !op->bCancelled) Sleep(50);
        } while (status == PDOPS_PAUSED && !op->bCancelled);
    }
    return op->bCancelled;
}

static void _OperationProgress(FILE_OPERATION *op, ULONGLONG current = 0)
{
    if (!op || !op->progress) return;
    ULONGLONG bytes = op->completedSize.QuadPart + min(current, MAXULONGLONG - op->completedSize.QuadPart);
    ULONGLONG points = op->totalSize.QuadPart ? bytes : op->completedItems;
    ULONGLONG total = op->totalSize.QuadPart ? op->totalSize.QuadPart : op->totalItems;
    op->progress->UpdateProgress(points, total, bytes, op->totalSize.QuadPart, op->completedItems, op->totalItems);
}

static void _OperationBlockUI(FILE_OPERATION *op, BOOL blocked)
{
    if (!op || !op->progress) return;
    if (blocked)
    {
        op->progress->SetMode((PDMODE)(PDM_RUN | PDM_ERRORSBLOCKING));
        op->progress->PauseTimer();
    }
    else
    {
        op->progress->ResumeTimer();
        op->progress->SetMode(PDM_RUN);
    }
}

static void _OperationItemComplete(FILE_OPERATION *op, ULONGLONG size, ULONGLONG items = 1)
{
    if (!op) return;
    op->completedSize.QuadPart += min(size, MAXULONGLONG - op->completedSize.QuadPart);
    op->completedItems += min(items, MAXULONGLONG - op->completedItems);
    if (op->sharedProgress)
    {
        op->sharedProgress->CompletedBytes = op->completedSize.QuadPart;
        op->sharedProgress->CompletedItems = op->completedItems;
    }
    _OperationProgress(op);
}

static HRESULT SHELL32_FileOpErrorToHResult(int err, BOOL AnyOperationsAborted = FALSE)
{
    enum { de_min = DE_SAMEFILE, de_max = 0xB7 /*DE_ERROR_MAX*/ };
    const bool IsDeErr = (err & ~ERRORONDEST) >= de_min && (err & ~ERRORONDEST) <= de_max;
    if (err == DE_OPCANCELLED || AnyOperationsAborted)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (err == DE_ACCESSDENIEDSRC)
        return HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
    if (err == DE_FILENAMETOOLONG)
        return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    if (err == ERROR_SHELL_INTERNAL_FILE_NOT_FOUND)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    if (err == ERROR_ALREADY_EXISTS)
        return HRESULT_FROM_WIN32(err);
    return IsDeErr ? E_FAIL : HRESULT_FROM_WIN32(err);
}

static BOOL CanShowFileOpErrorUI(const SHFILEOPSTRUCTW &fos)
{
    if ((fos.fFlags & FOF_SILENT) && !fos.hwnd)
        return FALSE;
    return !(fos.fFlags & FOF_NOERRORUI);
}

static void HandleDesktopIniOp(PCWSTR Path)
{
    // Refresh the parent folder if somebody changes the desktop.ini inside
    PCWSTR Name = PathFindFileNameW(Path);
    if ((Name[0] | 32) != 'd' || _wcsicmp(Name, L"desktop.ini"))
        return;
    WCHAR Dir[MAX_PATH];
    if (FAILED_UNEXPECTEDLY(StringCchCopyW(Dir, _countof(Dir), Path)))
        return;
    PathRemoveFileSpecW(Dir);
    if (!(GetFileAttributesW(Dir) & (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_READONLY)))
        return;
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, Dir, NULL);
}

/* Confirm dialogs with an optional "Yes To All" as used in file operations confirmations
 */
struct confirm_msg_info
{
    LPWSTR lpszText;
    LPWSTR lpszCaption;
    HICON hIcon;
    BOOL bYesToAll;
    BOOL bApplyToAll;
};

enum { CONFIRM_SKIP_ALL = 0x3208 };

/* as some buttons may be hidden and the dialog height may change we may need
 * to move the controls */
static void confirm_msg_move_button(HWND hDlg, INT iId, INT *xPos, INT yOffset, BOOL bShow)
{
    HWND hButton = GetDlgItem(hDlg, iId);
    RECT r;

    if (bShow)
    {
        POINT pt;
        int width;

        GetWindowRect(hButton, &r);
        width = r.right - r.left;
        pt.x = r.left;
        pt.y = r.top;
        ScreenToClient(hDlg, &pt);
        MoveWindow(hButton, *xPos - width, pt.y - yOffset, width, r.bottom - r.top, FALSE);
        *xPos -= width + 5;
    }
    else
        ShowWindow(hButton, SW_HIDE);
}

/* Note: we paint the text manually and don't use the static control to make
 * sure the text has the same height as the one computed in WM_INITDIALOG
 */
static INT_PTR ConfirmMsgBox_Paint(HWND hDlg)
{
    PAINTSTRUCT ps;
    HFONT hOldFont;
    RECT r;
    HDC hdc;

    BeginPaint(hDlg, &ps);
    hdc = ps.hdc;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));

    GetClientRect(GetDlgItem(hDlg, IDC_YESTOALL_MESSAGE), &r);
    /* this will remap the rect to dialog coords */
    MapWindowPoints(GetDlgItem(hDlg, IDC_YESTOALL_MESSAGE), hDlg, (LPPOINT)&r, 2);
    hOldFont = (HFONT)SelectObject(hdc, (HFONT)SendDlgItemMessageW(hDlg, IDC_YESTOALL_MESSAGE, WM_GETFONT, 0, 0));
    const confirm_msg_info *info = (const confirm_msg_info *)GetWindowLongPtrW(hDlg, DWLP_USER);
    DrawTextW(hdc, info->lpszText, -1, &r, DT_NOPREFIX | DT_PATH_ELLIPSIS | DT_WORDBREAK);
    SelectObject(hdc, hOldFont);
    EndPaint(hDlg, &ps);

    return TRUE;
}

static INT_PTR ConfirmMsgBox_Init(HWND hDlg, LPARAM lParam)
{
    struct confirm_msg_info *info = (struct confirm_msg_info *)lParam;
    INT xPos, yOffset;
    int width, height;
    HFONT hOldFont;
    HDC hdc;
    RECT r;

    SetWindowTextW(hDlg, info->lpszCaption);
    ShowWindow(GetDlgItem(hDlg, IDC_YESTOALL_MESSAGE), SW_HIDE);
    SetWindowLongPtrW(hDlg, DWLP_USER, lParam);
    SendDlgItemMessageW(hDlg, IDC_YESTOALL_ICON, STM_SETICON, (WPARAM)info->hIcon, 0);

    /* compute the text height and resize the dialog */
    GetClientRect(GetDlgItem(hDlg, IDC_YESTOALL_MESSAGE), &r);
    hdc = GetDC(hDlg);
    yOffset = r.bottom;
    hOldFont = (HFONT)SelectObject(hdc, (HFONT)SendDlgItemMessageW(hDlg, IDC_YESTOALL_MESSAGE, WM_GETFONT, 0, 0));
    DrawTextW(hdc, info->lpszText, -1, &r, DT_NOPREFIX | DT_PATH_ELLIPSIS | DT_WORDBREAK | DT_CALCRECT);
    SelectObject(hdc, hOldFont);
    yOffset -= r.bottom;
    yOffset = min(yOffset, 35);  /* don't make the dialog too small */
    ReleaseDC(hDlg, hdc);

    GetClientRect(hDlg, &r);
    xPos = r.right - 7;
    GetWindowRect(hDlg, &r);
    width = r.right - r.left;
    height = r.bottom - r.top - yOffset;
    if (info->bApplyToAll)
    {
        WCHAR label[128];
        HWND checkBox = GetDlgItem(hDlg, IDC_YESTOALL);
        if (LoadStringW(shell32_hInstance, IDS_OVERWRITEFILE_APPLY_ALL, label, _countof(label)))
        {
            RECT checkRect = { 40, 0, 270, 14 };
            RECT buttonRect;
            MapDialogRect(hDlg, &checkRect);
            GetWindowRect(checkBox, &buttonRect);
            POINT top = { buttonRect.left, buttonRect.top };
            ScreenToClient(hDlg, &top);
            LONG_PTR style = GetWindowLongPtrW(checkBox, GWL_STYLE);
            SetWindowLongPtrW(checkBox, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_AUTOCHECKBOX);
            SetWindowTextW(checkBox, label);
            MoveWindow(checkBox, checkRect.left, top.y - yOffset,
                       checkRect.right - checkRect.left, checkRect.bottom, FALSE);
            height += checkRect.bottom + 5;
            yOffset -= checkRect.bottom + 5;
        }
        else
        {
            info->bApplyToAll = FALSE;
        }
    }
    MoveWindow(hDlg, (GetSystemMetrics(SM_CXSCREEN) - width)/2,
        (GetSystemMetrics(SM_CYSCREEN) - height)/2, width, height, FALSE);

    confirm_msg_move_button(hDlg, IDCANCEL,     &xPos, yOffset, info->bYesToAll);
    confirm_msg_move_button(hDlg, IDNO,         &xPos, yOffset, TRUE);
    if (!info->bApplyToAll)
        confirm_msg_move_button(hDlg, IDC_YESTOALL, &xPos, yOffset, info->bYesToAll);
    confirm_msg_move_button(hDlg, IDYES,        &xPos, yOffset, TRUE);

    return TRUE;
}

static INT_PTR CALLBACK ConfirmMsgBoxProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
        case WM_INITDIALOG:
            SetWindowPos(hDlg, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            return ConfirmMsgBox_Init(hDlg, lParam);
        case WM_PAINT:
            return ConfirmMsgBox_Paint(hDlg);
        case WM_COMMAND:
        {
            const confirm_msg_info *info = (const confirm_msg_info *)GetWindowLongPtrW(hDlg, DWLP_USER);
            UINT id = LOWORD(wParam);
            if (info->bApplyToAll)
            {
                if (id == IDC_YESTOALL)
                    return TRUE;
                if ((id == IDYES || id == IDNO) && IsDlgButtonChecked(hDlg, IDC_YESTOALL) == BST_CHECKED)
                    id = id == IDYES ? IDC_YESTOALL : CONFIRM_SKIP_ALL;
            }
            EndDialog(hDlg, id);
            break;
        }
        case WM_CLOSE:
            EndDialog(hDlg, IDCANCEL);
            break;
    }
    return FALSE;
}

static int ConfirmMsgBox(HWND hWnd, LPWSTR lpszText, LPWSTR lpszCaption, HICON hIcon,
                         BOOL bYesToAll, BOOL bApplyToAll)
{
    struct confirm_msg_info info;

    info.lpszText = lpszText;
    info.lpszCaption = lpszCaption;
    info.hIcon = hIcon;
    info.bYesToAll = bYesToAll;
    info.bApplyToAll = bApplyToAll;
    return DialogBoxParamW(shell32_hInstance, MAKEINTRESOURCEW(IDD_YESTOALL_MSGBOX), hWnd, ConfirmMsgBoxProc, (LPARAM)&info);
}

int SHELL_ConfirmMsgBox(HWND hWnd, LPWSTR lpszText, LPWSTR lpszCaption, HICON hIcon, BOOL bYesToAll)
{
    return ConfirmMsgBox(hWnd, lpszText, lpszCaption, hIcon, bYesToAll, FALSE);
}

/* confirmation dialogs content */
typedef struct
{
    HINSTANCE hIconInstance;
    UINT icon_resource_id;
    UINT caption_resource_id, text_resource_id;
} SHELL_ConfirmIDstruc;

static BOOL SHELL_ConfirmIDs(int nKindOfDialog, SHELL_ConfirmIDstruc *ids)
{
    ids->hIconInstance = shell32_hInstance;
    switch (nKindOfDialog)
    {
        case ASK_DELETE_FILE:
            ids->icon_resource_id = IDI_SHELL_CONFIRM_DELETE;
            ids->caption_resource_id  = IDS_DELETEITEM_CAPTION;
            ids->text_resource_id  = IDS_DELETEITEM_TEXT;
            return TRUE;

        case ASK_DELETE_FOLDER:
            ids->icon_resource_id = IDI_SHELL_CONFIRM_DELETE;
            ids->caption_resource_id  = IDS_DELETEFOLDER_CAPTION;
            ids->text_resource_id  = IDS_DELETEITEM_TEXT;
            return TRUE;

        case ASK_DELETE_MULTIPLE_ITEM:
            ids->icon_resource_id = IDI_SHELL_CONFIRM_DELETE;
            ids->caption_resource_id  = IDS_DELETEITEM_CAPTION;
            ids->text_resource_id  = IDS_DELETEMULTIPLE_TEXT;
            return TRUE;

        case ASK_TRASH_FILE:
            ids->icon_resource_id = IDI_SHELL_TRASH_FILE;
            ids->caption_resource_id = IDS_DELETEITEM_CAPTION;
            ids->text_resource_id = IDS_TRASHITEM_TEXT;
            return TRUE;

        case ASK_TRASH_FOLDER:
            ids->icon_resource_id = IDI_SHELL_TRASH_FILE;
            ids->caption_resource_id = IDS_DELETEFOLDER_CAPTION;
            ids->text_resource_id = IDS_TRASHFOLDER_TEXT;
            return TRUE;

        case ASK_TRASH_MULTIPLE_ITEM:
            ids->icon_resource_id = IDI_SHELL_TRASH_FILE;
            ids->caption_resource_id = IDS_DELETEITEM_CAPTION;
            ids->text_resource_id = IDS_TRASHMULTIPLE_TEXT;
            return TRUE;

        case ASK_CANT_TRASH_ITEM:
            ids->icon_resource_id = IDI_SHELL_CONFIRM_DELETE;
            ids->caption_resource_id  = IDS_DELETEITEM_CAPTION;
            ids->text_resource_id  = IDS_CANTTRASH_TEXT;
            return TRUE;

        case ASK_DELETE_SELECTED:
            ids->icon_resource_id = IDI_SHELL_CONFIRM_DELETE;
            ids->caption_resource_id  = IDS_DELETEITEM_CAPTION;
            ids->text_resource_id  = IDS_DELETESELECTED_TEXT;
            return TRUE;

      case ASK_OVERWRITE_FILE:
            ids->icon_resource_id = IDI_SHELL_FOLDER_MOVE2;
            ids->caption_resource_id  = IDS_OVERWRITEFILE_CAPTION;
            ids->text_resource_id  = IDS_OVERWRITEFILE_TEXT;
            return TRUE;

      case ASK_OVERWRITE_FOLDER:
            ids->icon_resource_id = IDI_SHELL_FOLDER_MOVE2;
            ids->caption_resource_id  = IDS_OVERWRITEFILE_CAPTION;
            ids->text_resource_id  = IDS_OVERWRITEFOLDER_TEXT;
            return TRUE;

        default:
            FIXME(" Unhandled nKindOfDialog %d stub\n", nKindOfDialog);
    }
    return FALSE;
}

static BOOL SHELL_ConfirmDialogW(HWND hWnd, int nKindOfDialog, LPCWSTR szDir, FILE_OPERATION *op)
{
    WCHAR szCaption[255], szText[255], szBuffer[MAX_PATH + 256];
    SHELL_ConfirmIDstruc ids;
    DWORD_PTR args[1];
    HICON hIcon;
    int ret;

    assert(nKindOfDialog >= 0 && nKindOfDialog < 32);
    if (op && (op->dwYesToAllMask & (1 << nKindOfDialog)))
        return TRUE;
    UINT *fileAnswer = NULL;
    if (op && nKindOfDialog == ASK_OVERWRITE_FILE)
    {
        fileAnswer = op->sharedProgress ? &op->sharedProgress->FileConflictAnswer : &op->FileConflictAnswer;
        if (*fileAnswer == IDYES)
            return TRUE;
        if (*fileAnswer == IDNO)
        {
            op->req->fAnyOperationsAborted = TRUE;
            if (op->sharedProgress)
                op->sharedProgress->SkippedFileConflict = TRUE;
            return FALSE;
        }
    }

    if (!SHELL_ConfirmIDs(nKindOfDialog, &ids)) return FALSE;

    LoadStringW(shell32_hInstance, ids.caption_resource_id, szCaption, sizeof(szCaption)/sizeof(WCHAR));
    LoadStringW(shell32_hInstance, ids.text_resource_id, szText, sizeof(szText)/sizeof(WCHAR));

    args[0] = (DWORD_PTR)szDir;
    FormatMessageW(FORMAT_MESSAGE_FROM_STRING|FORMAT_MESSAGE_ARGUMENT_ARRAY,
                   szText, 0, 0, szBuffer, sizeof(szBuffer), (va_list*)args);
    hIcon = LoadIconW(ids.hIconInstance, (LPWSTR)MAKEINTRESOURCE(ids.icon_resource_id));

    _OperationBlockUI(op, TRUE);
    const BOOL many = op && (op->bManyItems || (nKindOfDialog == ASK_OVERWRITE_FILE && op->bManyFiles));
    ret = ConfirmMsgBox(hWnd, szBuffer, szCaption, hIcon, many, many && nKindOfDialog == ASK_OVERWRITE_FILE);
    _OperationBlockUI(op, FALSE);
    if (op)
    {
        if (ret == IDC_YESTOALL)
        {
            if (fileAnswer)
                *fileAnswer = IDYES;
            else
                op->dwYesToAllMask |= (1 << nKindOfDialog);
            ret = IDYES;
        }
        if (ret == CONFIRM_SKIP_ALL && fileAnswer)
        {
            *fileAnswer = IDNO;
            ret = IDNO;
        }
        if (ret == IDNO && fileAnswer && op->sharedProgress)
            op->sharedProgress->SkippedFileConflict = TRUE;
        if (ret == IDCANCEL)
            op->bCancelled = TRUE;
        if (ret != IDYES)
            op->req->fAnyOperationsAborted = TRUE;
    }
    return ret == IDYES;
}

BOOL SHELL_ConfirmYesNoW(HWND hWnd, int nKindOfDialog, LPCWSTR szDir)
{
    return SHELL_ConfirmDialogW(hWnd, nKindOfDialog, szDir, NULL);
}

static DWORD SHELL32_AnsiToUnicodeBuf(LPCSTR aPath, LPWSTR *wPath, DWORD minChars)
{
    DWORD len = MultiByteToWideChar(CP_ACP, 0, aPath, -1, NULL, 0);

    if (len < minChars)
      len = minChars;

    *wPath = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, len * sizeof(WCHAR));
    if (*wPath)
    {
      MultiByteToWideChar(CP_ACP, 0, aPath, -1, *wPath, len);
      return NO_ERROR;
    }
    return E_OUTOFMEMORY;
}

static void SHELL32_FreeUnicodeBuf(LPWSTR wPath)
{
    HeapFree(GetProcessHeap(), 0, wPath);
}

EXTERN_C HRESULT WINAPI SHIsFileAvailableOffline(LPCWSTR path, LPDWORD status)
{
    FIXME("(%s, %p) stub\n", debugstr_w(path), status);
    return E_FAIL;
}

static HRESULT FileOpCallback(FILE_OPERATION *op, FILEOPCALLBACKEVENT Event, LPCWSTR Source,
                              LPCWSTR Destination, UINT Attributes, HRESULT hrOp = S_OK)
{
    if (!op) return S_OK;
    if ((Event == FOCE_PRECOPYITEM || Event == FOCE_PREMOVEITEM || Event == FOCE_PREDELETEITEM || Event == FOCE_PRERENAMEITEM) && _OperationCancelled(op))
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if ((Attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM)) == FILE_ATTRIBUTE_SYSTEM)
    {
        if (Event == FOCE_POSTDELETEITEM)
            HandleDesktopIniOp(Source);
        if (Event == FOCE_POSTCOPYITEM)
            HandleDesktopIniOp(Destination);
        if (Event == FOCE_POSTMOVEITEM || Event == FOCE_POSTRENAMEITEM)
        {
            HandleDesktopIniOp(Source);
            HandleDesktopIniOp(Destination);
        }
    }

    HRESULT hr = S_OK;
    if (op->Callback)
    {
        hr = op->Callback(Event, Source, Destination, Attributes, hrOp, op->CallerCallbackData);
        if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED))
            op->bCancelled = TRUE;
    }
    return hr;
}

static CStringW SH32AppendFileOpPath(LPCWSTR pszDir, LPCWSTR pszName)
{
    CStringW strResult(pszDir);
    INT cchResult = strResult.GetLength();

    if (cchResult > 0 && strResult[cchResult - 1] != L'\\' && strResult[cchResult - 1] != L'/')
        strResult += L'\\';
    strResult += pszName;

    if (strResult.GetLength() < MAX_PATH || !StrCmpNW(strResult, L"\\\\?\\", 4) || !StrCmpNW(strResult, L"\\\\.\\", 4))
        return strResult;
    if (strResult[0] == L'\\' && strResult[1] == L'\\')
        strResult = CStringW(L"\\\\?\\UNC\\") + strResult.Mid(2);
    else if (iswalpha(strResult[0]) && strResult[1] == L':' && (strResult[2] == L'\\' || strResult[2] == L'/'))
        strResult = CStringW(L"\\\\?\\") + strResult;
    else
        return strResult;
    strResult.Replace(L'/', L'\\');
    return strResult;
}

/**************************************************************************
 * SHELL_DeleteDirectory()  [internal]
 *
 * Asks for confirmation when bShowUI is true and deletes the directory and
 * all its subdirectories and files if necessary.
 */
BOOL SHELL_DeleteDirectoryW(FILE_OPERATION *op, LPCWSTR pszDir, BOOL bShowUI)
{
    BOOL    ret = TRUE;
    HANDLE  hFind;
    WIN32_FIND_DATAW wfd;

    if (!pszDir || !*pszDir)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* Make sure the directory exists before eventually prompting the user */
    CStringW szPattern = SH32AppendFileOpPath(pszDir, L"*");
    hFind = FindFirstFileW((LPCWSTR)szPattern, &wfd);
    if (hFind == INVALID_HANDLE_VALUE)
      return FALSE;

    if (FAILED(FileOpCallback(op, FOCE_PREDELETEITEM, pszDir, NULL, wfd.dwFileAttributes)))
    {
        FindClose(hFind);
        return FALSE;
    }

    if (!bShowUI || (ret = SHELL_ConfirmDialogW(op->hWndOwner, ASK_DELETE_FOLDER, pszDir, NULL)))
    {
        do
        {
            if (IsDotDir(wfd.cFileName))
                continue;
            CStringW szChild = SH32AppendFileOpPath(pszDir, wfd.cFileName);
            if (FILE_ATTRIBUTE_DIRECTORY & wfd.dwFileAttributes)
                ret = SHELL_DeleteDirectoryW(op, (LPCWSTR)szChild, FALSE);
            else
                ret = (SHNotifyDeleteFileW(op, (LPCWSTR)szChild) == ERROR_SUCCESS);

            _OperationCancelled(op);
        } while (ret && FindNextFileW(hFind, &wfd) && !op->bCancelled);
    }
    FindClose(hFind);
    if (ret)
        ret = (SHNotifyRemoveDirectoryW(pszDir) == ERROR_SUCCESS);
    FileOpCallback(op, FOCE_POSTDELETEITEM, pszDir, NULL, wfd.dwFileAttributes, ret ? S_OK : E_FAIL);
    if (ret) _OperationItemComplete(op, 0);
    return ret;
}

/**************************************************************************
 * Win32CreateDirectory      [SHELL32.93]
 *
 * Creates a directory. Also triggers a change notify if one exists.
 *
 * PARAMS
 *  path       [I]   path to directory to create
 *
 * RETURNS
 *  TRUE if successful, FALSE otherwise
 */

static DWORD SHNotifyCreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES sec)
{
    TRACE("(%s, %p)\n", debugstr_w(path), sec);

    if (CreateDirectoryW(path, sec))
    {
      SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW, path, NULL);
      return ERROR_SUCCESS;
    }
    return GetLastError();
}

/**********************************************************************/

EXTERN_C BOOL WINAPI Win32CreateDirectoryW(LPCWSTR path, LPSECURITY_ATTRIBUTES sec)
{
    return (SHNotifyCreateDirectoryW(path, sec) == ERROR_SUCCESS);
}

/************************************************************************
 * Win32RemoveDirectory      [SHELL32.94]
 *
 * Deletes a directory. Also triggers a change notify if one exists.
 *
 * PARAMS
 *  path       [I]   path to directory to delete
 *
 * RETURNS
 *  TRUE if successful, FALSE otherwise
 */
static DWORD SHNotifyRemoveDirectoryW(LPCWSTR path)
{
    BOOL ret;
    TRACE("(%s)\n", debugstr_w(path));

    ret = RemoveDirectoryW(path);
    if (!ret)
    {
      /* Directory may be write protected */
      DWORD dwAttr = GetFileAttributesW(path);
      if (IsAttrib(dwAttr, FILE_ATTRIBUTE_READONLY))
        if (SetFileAttributesW(path, dwAttr & ~FILE_ATTRIBUTE_READONLY))
          ret = RemoveDirectoryW(path);
    }
    if (ret)
    {
      SHChangeNotify(SHCNE_RMDIR, SHCNF_PATHW, path, NULL);
      return ERROR_SUCCESS;
    }
    return GetLastError();
}

/***********************************************************************/

EXTERN_C BOOL WINAPI Win32RemoveDirectoryW(LPCWSTR path)
{
    return (SHNotifyRemoveDirectoryW(path) == ERROR_SUCCESS);
}

static void _SetOperationTitle(FILE_OPERATION *op)
{
    if (!op->progress) return;
    SPACTION action = SPACTION_COPYING;
    switch (op->req->wFunc)
    {
        case FO_MOVE: action = SPACTION_MOVING; break;
        case FO_DELETE: action = (op->req->fFlags & FOF_ALLOWUNDO) ? SPACTION_RECYCLING : SPACTION_DELETING; break;
        case FO_RENAME: action = SPACTION_RENAMING; break;
    }
    op->progress->SetOperation(action);
    op->progress->SetMode(PDM_PREFLIGHT);
}

static void _SetOperationTexts(FILE_OPERATION *op, LPCWSTR src, LPCWSTR dest)
{
    if (!op) return;
    op->currentSize = 0;
    if (!src) return;
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (GetFileAttributesExW(src, GetFileExInfoStandard, &attributes) && !(attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        op->currentSize = ((ULONGLONG)attributes.nFileSizeHigh << 32) | attributes.nFileSizeLow;
    if (!op->progress) return;

    CComPtr<IShellItem> item, source, target;
    SHCreateItemFromParsingName(src, NULL, IID_PPV_ARG(IShellItem, &item));
    if (item) item->GetParent(&source);
    if (dest)
    {
        WCHAR folder[MAX_PATH];
        if (SUCCEEDED(StringCchCopyW(folder, _countof(folder), dest)) && PathRemoveFileSpecW(folder))
            SHCreateItemFromParsingName(folder, NULL, IID_PPV_ARG(IShellItem, &target));
    }
    op->progress->UpdateLocations(source, target, item);
}


DWORD CALLBACK SHCopyProgressRoutine(
    LARGE_INTEGER TotalFileSize,
    LARGE_INTEGER TotalBytesTransferred,
    LARGE_INTEGER StreamSize,
    LARGE_INTEGER StreamBytesTransferred,
    DWORD dwStreamNumber,
    DWORD dwCallbackReason,
    HANDLE hSourceFile,
    HANDLE hDestinationFile,
    LPVOID lpData
) {
    FILE_OPERATION *op = (FILE_OPERATION *) lpData;

    _OperationProgress(op, TotalBytesTransferred.QuadPart);
    return _OperationCancelled(op) ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}


/************************************************************************
 * SHNotifyDeleteFileW          [internal]
 *
 * Deletes a file. Also triggers a change notify if one exists.
 *
 * PARAMS
 *  op         [I]   File Operation context
 *  path       [I]   path to source file to move
 *
 * RETURNS
 *  ERORR_SUCCESS if successful
 */
static DWORD SHNotifyDeleteFileW(FILE_OPERATION *op, LPCWSTR path)
{
    BOOL ret;

    TRACE("(%s)\n", debugstr_w(path));

    _SetOperationTexts(op, path, NULL);

    LARGE_INTEGER FileSize;
    FileSize.QuadPart = 0;

    WIN32_FIND_DATAW wfd;
    HANDLE hFile = FindFirstFileW(path, &wfd);
    if (hFile != INVALID_HANDLE_VALUE && IsAttribFile(wfd.dwFileAttributes)) {
        ULARGE_INTEGER tmp;
        tmp.u.LowPart  = wfd.nFileSizeLow;
        tmp.u.HighPart = wfd.nFileSizeHigh;
        FileSize.QuadPart = tmp.QuadPart;
    }
    UINT attrib = hFile != INVALID_HANDLE_VALUE ? wfd.dwFileAttributes : 0;
    BOOL aborted = FAILED(FileOpCallback(op, FOCE_PREDELETEITEM, path, NULL, attrib));
    FindClose(hFile);
    if (aborted)
        return ERROR_CANCELLED;

    ret = DeleteFileW(path);
    if (!ret)
    {
      /* File may be write protected or a system file */
      DWORD dwAttr = GetFileAttributesW(path);
      if (IsAttrib(dwAttr, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM))
        if (SetFileAttributesW(path, dwAttr & ~(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM)))
            ret = DeleteFileW(path);
    }
    FileOpCallback(op, FOCE_POSTDELETEITEM, path, NULL, attrib, ret ? S_OK : E_FAIL);
    if (ret)
    {
        _OperationItemComplete(op, FileSize.QuadPart);
        SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW, path, NULL);
        return ERROR_SUCCESS;
    }
    return GetLastError();
}

/************************************************************************
 * Win32DeleteFile           [SHELL32.164]
 *
 * Deletes a file. Also triggers a change notify if one exists.
 *
 * PARAMS
 *  path       [I]   path to file to delete
 *
 * RETURNS
 *  TRUE if successful, FALSE otherwise
 */
EXTERN_C DWORD WINAPI Win32DeleteFileW(LPCWSTR path)
{
    return (SHNotifyDeleteFileW(NULL, path) == ERROR_SUCCESS);
}

/************************************************************************
 * CheckForError          [internal]
 *
 * Show message box if operation failed
 *
 * PARAMS
 *  op         [I]   File Operation context
 *  error      [I]   Error code
 *  src        [I]   Source file full name
 *
 */
static DWORD CheckForError(FILE_OPERATION *op, DWORD error, LPCWSTR src)
{
    CStringW strTitle, strMask, strText;
    LPWSTR lpMsgBuffer;

    if (error == ERROR_SUCCESS || !CanShowFileOpErrorUI(*op->req))
        return error;

    strTitle.LoadStringW(op->req->wFunc == FO_COPY ? IDS_COPYERRORTITLE : IDS_MOVEERRORTITLE);

    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM,
                   NULL,
                   error,
                   MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                   (LPWSTR)&lpMsgBuffer,
                   0,
                   NULL);

    strText.Format(op->req->wFunc == FO_COPY ? IDS_COPYERROR : IDS_MOVEERROR,
                   PathFindFileNameW(src),
                   lpMsgBuffer);

    _OperationBlockUI(op, TRUE);
    MessageBoxW(op->hWndOwner, strText, strTitle, MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    LocalFree(lpMsgBuffer);
    op->bHasDisplayedError++;
    op->bCancelled = TRUE;
    op->dwFatalError = error;
    if (op->req) op->req->fAnyOperationsAborted = TRUE;
    return error;
}

/************************************************************************
 * SHNotifyMoveFile          [internal]
 *
 * Moves a file. Also triggers a change notify if one exists.
 *
 * PARAMS
 *  op         [I]   File Operation context
 *  src        [I]   path to source file to move
 *  dest       [I]   path to target file to move to
 *
 * RETURNS
 *  ERROR_SUCCESS if successful
 */
static DWORD SHNotifyMoveFileW(FILE_OPERATION *op, LPCWSTR src, LPCWSTR dest, BOOL isdir)
{
    BOOL ret;

    TRACE("(%s %s)\n", debugstr_w(src), debugstr_w(dest));

    _SetOperationTexts(op, src, dest);

    const BOOL IsRen = op->req->wFunc == FO_RENAME;
    UINT attrib = GetFileAttributesW(src);
    if (attrib == INVALID_FILE_ATTRIBUTES)
        attrib = isdir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    if (FAILED(FileOpCallback(op, IsRen ? FOCE_PRERENAMEITEM : FOCE_PREMOVEITEM, src, dest, attrib)))
        return ERROR_CANCELLED;

    ret = MoveFileWithProgressW(src, dest, SHCopyProgressRoutine, op,
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);

    // A cancelled move must not be retried by the non-cancellable fallback.
    if (!ret && (op->bCancelled || GetLastError() == ERROR_REQUEST_ABORTED))
        return ERROR_CANCELLED;

    /* MOVEFILE_REPLACE_EXISTING fails with dirs, so try MoveFile */
    if (!ret)
        ret = MoveFileW(src, dest);
    DWORD LastError = GetLastError();

    if (!ret)
    {
        DWORD dwAttr = SHFindAttrW(dest, FALSE);
        if (INVALID_FILE_ATTRIBUTES == dwAttr)
        {
            /* Source file may be write protected or a system file */
            dwAttr = GetFileAttributesW(src);
            if (IsAttrib(dwAttr, FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM))
            {
                if (SetFileAttributesW(src, dwAttr & ~(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM)))
                {
                    ret = MoveFileW(src, dest);
                    LastError = GetLastError();
                    SetFileAttributesW(ret ? dest : src, dwAttr);
                }
            }
        }
    }
    FileOpCallback(op, IsRen ? FOCE_POSTRENAMEITEM : FOCE_POSTMOVEITEM, src, dest, attrib, ret ? S_OK : E_FAIL);
    if (ret) _OperationItemComplete(op, op->currentSize);
    if (ret)
    {
        if (IsRen)
        {
            SHChangeNotify(isdir ? SHCNE_RENAMEFOLDER : SHCNE_RENAMEITEM, SHCNF_PATHW, src, dest);
        }
        else
        {
            SHChangeNotify(isdir ? SHCNE_MKDIR : SHCNE_CREATE, SHCNF_PATHW, dest, NULL);
            SHChangeNotify(isdir ? SHCNE_RMDIR : SHCNE_DELETE, SHCNF_PATHW, src, NULL);
        }
        return ERROR_SUCCESS;
    }
    return CheckForError(op, LastError, src);
}

static BOOL SHIsCdRom(LPCWSTR path)
{
    WCHAR tmp[] = { L"A:\\" };

    if (!path || !path[0])
        return FALSE;

    if (path[1] != UNICODE_NULL && path[1] != ':')
        return FALSE;

    tmp[0] = path[0];

    return GetDriveTypeW(tmp) == DRIVE_CDROM;
}

/************************************************************************
 * SHNotifyCopyFile          [internal]
 *
 * Copies a file. Also triggers a change notify if one exists.
 *
 * PARAMS
 *  src           [I]   path to source file to move
 *  dest          [I]   path to target file to move to
 *  bFailIfExists [I]   if TRUE, the target file will not be overwritten if
 *                      a file with this name already exists
 *
 * RETURNS
 *  ERROR_SUCCESS if successful
 */
static DWORD SHNotifyCopyFileW(FILE_OPERATION *op, LPCWSTR src, LPCWSTR dest, BOOL bFailIfExists)
{
    BOOL ret;
    DWORD attribs;

    TRACE("(%s %s %s)\n", debugstr_w(src), debugstr_w(dest), bFailIfExists ? "failIfExists" : "");

    _SetOperationTexts(op, src, dest);

    /* Destination file may already exist with read only attribute */
    attribs = GetFileAttributesW(dest);
    HRESULT pre = FileOpCallback(op, FOCE_PRECOPYITEM, src, dest, attribs);
    if (FAILED(pre))
    {
        FileOpCallback(op, FOCE_POSTCOPYITEM, src, dest, attribs, pre);
        return ERROR_CANCELLED;
    }

    if (IsAttrib(attribs, FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(dest, attribs & ~FILE_ATTRIBUTE_READONLY);

    if (GetFileAttributesW(dest) & FILE_ATTRIBUTE_READONLY)
    {
        SetFileAttributesW(dest, attribs & ~FILE_ATTRIBUTE_READONLY);
        if (GetFileAttributesW(dest) & FILE_ATTRIBUTE_READONLY)
        {
            TRACE("[shell32, SHNotifyCopyFileW] STILL SHIT\n");
        }
    }

    ret = CopyFileExW(src, dest, SHCopyProgressRoutine, op, &op->bCancelled, bFailIfExists);
    const DWORD error = ret ? 0 : GetLastError();
    FileOpCallback(op, FOCE_POSTCOPYITEM, src, dest, attribs, HRESULT_FROM_WIN32(error));
    if (!error)
    {
        _OperationItemComplete(op, op->currentSize);
        // We are copying from a CD-ROM volume, which is readonly
        if (SHIsCdRom(src))
        {
            attribs = GetFileAttributesW(dest);
            attribs &= ~FILE_ATTRIBUTE_READONLY;
            SetFileAttributesW(dest, attribs);
        }

        SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, dest, NULL);
        return ERROR_SUCCESS;
    }
    return CheckForError(op, error, src);
}

/*************************************************************************
 * SHCreateDirectory         [SHELL32.165]
 *
 * This function creates a file system folder whose fully qualified path is
 * given by path. If one or more of the intermediate folders do not exist,
 * they will be created as well.
 *
 * PARAMS
 *  hWnd       [I]
 *  path       [I]   path of directory to create
 *
 * RETURNS
 *  ERROR_SUCCESS or one of the following values:
 *  ERROR_BAD_PATHNAME if the path is relative
 *  ERROR_FILE_EXISTS when a file with that name exists
 *  ERROR_PATH_NOT_FOUND can't find the path, probably invalid
 *  ERROR_INVALID_NAME if the path contains invalid chars
 *  ERROR_ALREADY_EXISTS when the directory already exists
 *  ERROR_FILENAME_EXCED_RANGE if the filename was to long to process
 *
 * NOTES
 *  exported by ordinal
 *  Win9x exports ANSI
 *  WinNT/2000 exports Unicode
 */
int WINAPI SHCreateDirectory(HWND hWnd, LPCWSTR path)
{
     return SHCreateDirectoryExW(hWnd, path, NULL);
}

/*************************************************************************
 * SHCreateDirectoryExA      [SHELL32.@]
 *
 * This function creates a file system folder whose fully qualified path is
 * given by path. If one or more of the intermediate folders do not exist,
 * they will be created as well.
 *
 * PARAMS
 *  hWnd       [I]
 *  path       [I]   path of directory to create
 *  sec        [I]   security attributes to use or NULL
 *
 * RETURNS
 *  ERROR_SUCCESS or one of the following values:
 *  ERROR_BAD_PATHNAME or ERROR_PATH_NOT_FOUND if the path is relative
 *  ERROR_INVALID_NAME if the path contains invalid chars
 *  ERROR_FILE_EXISTS when a file with that name exists
 *  ERROR_ALREADY_EXISTS when the directory already exists
 *  ERROR_FILENAME_EXCED_RANGE if the filename was too long to process
 *
 *  FIXME: Not implemented yet;
 *  SHCreateDirectoryEx also verifies that the files in the directory will be visible
 *  if the path is a network path to deal with network drivers which might have a limited
 *  but unknown maximum path length. If not:
 *
 *  If hWnd is set to a valid window handle, a message box is displayed warning
 *  the user that the files may not be accessible. If the user chooses not to
 *  proceed, the function returns ERROR_CANCELLED.
 *
 *  If hWnd is set to NULL, no user interface is displayed and the function
 *  returns ERROR_CANCELLED.
 */
int WINAPI SHCreateDirectoryExA(HWND hWnd, LPCSTR path, LPSECURITY_ATTRIBUTES sec)
{
    LPWSTR wPath;
    DWORD retCode;

    TRACE("(%s, %p)\n", debugstr_a(path), sec);

    retCode = SHELL32_AnsiToUnicodeBuf(path, &wPath, 0);
    if (!retCode)
    {
        retCode = SHCreateDirectoryExW(hWnd, wPath, sec);
        SHELL32_FreeUnicodeBuf(wPath);
    }
    return retCode;
}

/*************************************************************************
 * SHCreateDirectoryExW      [SHELL32.@]
 *
 * See SHCreateDirectoryExA.
 */
int WINAPI SHCreateDirectoryExW(HWND hWnd, LPCWSTR path, LPSECURITY_ATTRIBUTES sec)
{
    int ret = ERROR_BAD_PATHNAME;
    TRACE("(%p, %s, %p)\n", hWnd, debugstr_w(path), sec);

    if (PathIsRelativeW(path))
    {
      SetLastError(ret);
    }
    else
    {
        ret = SHNotifyCreateDirectoryW(path, sec);
        /* Refuse to work on certain error codes before trying to create directories recursively */
        if (ret != ERROR_SUCCESS &&
          ret != ERROR_FILE_EXISTS &&
          ret != ERROR_ALREADY_EXISTS &&
          ret != ERROR_FILENAME_EXCED_RANGE)
        {
            WCHAR *pEnd, *pSlash, szTemp[MAX_PATH + 1];  /* extra for PathAddBackslash() */

            lstrcpynW(szTemp, path, MAX_PATH);
            pEnd = PathAddBackslashW(szTemp);
            pSlash = szTemp + 3;

            while (*pSlash)
            {
                while (*pSlash && *pSlash != '\\') pSlash++;
                if (*pSlash)
                {
                    *pSlash = 0;    /* terminate path at separator */

                    ret = SHNotifyCreateDirectoryW(szTemp, pSlash + 1 == pEnd ? sec : NULL);
                }
                *pSlash++ = '\\'; /* put the separator back */
            }
        }

        if (ret && hWnd && (ERROR_CANCELLED != ret && ERROR_ALREADY_EXISTS != ret))
        {
            ShellMessageBoxW(shell32_hInstance, hWnd, MAKEINTRESOURCEW(IDS_CREATEFOLDER_DENIED), MAKEINTRESOURCEW(IDS_CREATEFOLDER_CAPTION),
                                    MB_ICONEXCLAMATION | MB_OK, path);
            ret = ERROR_CANCELLED;
        }
    }

    return ret;
}

/*************************************************************************
 * SHFindAttrW      [internal]
 *
 * Get the Attributes for a file or directory. The difference to GetAttributes()
 * is that this function will also work for paths containing wildcard characters
 * in its filename.

 * PARAMS
 *  path       [I]   path of directory or file to check
 *  fileOnly   [I]   TRUE if only files should be found
 *
 * RETURNS
 *  INVALID_FILE_ATTRIBUTES if the path does not exist, the actual attributes of
 *  the first file or directory found otherwise
 */
static DWORD SHFindAttrW(LPCWSTR pName, BOOL fileOnly)
{
    WIN32_FIND_DATAW wfd;
    BOOL b_FileMask = fileOnly && (NULL != StrPBrkW(pName, L"*?"));
    DWORD dwAttr = INVALID_FILE_ATTRIBUTES;
    HANDLE hFind = FindFirstFileW(pName, &wfd);

    TRACE("%s %d\n", debugstr_w(pName), fileOnly);
    if (INVALID_HANDLE_VALUE != hFind)
    {
        do
        {
            if (b_FileMask && IsAttribDir(wfd.dwFileAttributes))
               continue;
            dwAttr = wfd.dwFileAttributes;
            break;
        } while (FindNextFileW(hFind, &wfd));

      FindClose(hFind);
    }
    return dwAttr;
}

/*************************************************************************
 *
 * _ConvertAtoW  helper function for SHFileOperationA
 *
 * Converts a string or string-list to unicode.
 */
static DWORD _ConvertAtoW(PCSTR strSrc, PCWSTR* pStrDest, BOOL isList)
{
    *pStrDest = NULL;

    // If the input is null, nothing to convert.
    if (!strSrc)
        return 0;

    // Measure the total size, depending on if it's a zero-terminated list.
    int sizeA = 0;
    if (isList)
    {
        PCSTR tmpSrc = strSrc;
        int size;
        do
        {
            size = lstrlenA(tmpSrc) + 1;
            sizeA += size;
            tmpSrc += size;
        } while (size != 1);
    }
    else
    {
        sizeA = lstrlenA(strSrc) + 1;
    }

    // Measure the needed allocation size.
    int sizeW = MultiByteToWideChar(CP_ACP, 0, strSrc, sizeA, NULL, 0);
    if (!sizeW)
        return GetLastError();

    PWSTR strDest = (PWSTR) HeapAlloc(GetProcessHeap(), 0, sizeW * sizeof(WCHAR));
    if (!strDest)
        return ERROR_OUTOFMEMORY;

    int err = MultiByteToWideChar(CP_ACP, 0, strSrc, sizeA, strDest, sizeW);
    if (!err)
    {
        HeapFree(GetProcessHeap(), 0, strDest);
        return GetLastError();
    }

    *pStrDest = strDest;
    return 0;
}

/*************************************************************************
 * SHFileOperationA          [SHELL32.@]
 *
 * Function to copy, move, delete and create one or more files with optional
 * user prompts.
 *
 * PARAMS
 *  lpFileOp   [I/O] pointer to a structure containing all the necessary information
 *
 * RETURNS
 *  Success: ERROR_SUCCESS.
 *  Failure: ERROR_CANCELLED.
 *
 * NOTES
 *  exported by name
 */
int WINAPI SHFileOperationA(LPSHFILEOPSTRUCTA lpFileOp)
{
    int errCode, retCode = 0;
    SHFILEOPSTRUCTW nFileOp = { 0 };

    // Convert A information to W
    nFileOp.hwnd = lpFileOp->hwnd;
    nFileOp.wFunc = lpFileOp->wFunc;
    nFileOp.fFlags = lpFileOp->fFlags;
    nFileOp.fAnyOperationsAborted = lpFileOp->fAnyOperationsAborted;

    errCode = _ConvertAtoW(lpFileOp->pFrom, &nFileOp.pFrom, TRUE);
    if (errCode != 0)
        goto cleanup;

    if (FO_DELETE != (nFileOp.wFunc & FO_MASK))
    {
        errCode = _ConvertAtoW(lpFileOp->pTo, &nFileOp.pTo, TRUE);
        if (errCode != 0)
            goto cleanup;
    }

    if (nFileOp.fFlags & FOF_SIMPLEPROGRESS)
    {
        errCode = _ConvertAtoW(lpFileOp->lpszProgressTitle, &nFileOp.lpszProgressTitle, FALSE);
        if (errCode != 0)
            goto cleanup;
    }

    // Call the actual function
    retCode = SHFileOperationW(&nFileOp);
    if (retCode)
    {
        ERR("SHFileOperationW failed with 0x%x\n", retCode);
    }

    // Cleanup
cleanup:
    if (nFileOp.pFrom)
        HeapFree(GetProcessHeap(), 0, (PVOID) nFileOp.pFrom);
    if (nFileOp.pTo)
        HeapFree(GetProcessHeap(), 0, (PVOID) nFileOp.pTo);
    if (nFileOp.lpszProgressTitle)
        HeapFree(GetProcessHeap(), 0, (PVOID) nFileOp.lpszProgressTitle);

    if (errCode != 0)
    {
        lpFileOp->fAnyOperationsAborted = TRUE;
        SetLastError(errCode);

        return errCode;
    }

    // Thankfully, starting with NT4 the name mappings are always unicode, so no need to convert.
    lpFileOp->hNameMappings = nFileOp.hNameMappings;
    lpFileOp->fAnyOperationsAborted = nFileOp.fAnyOperationsAborted;
    return retCode;
}

static void __inline grow_list(FILE_LIST *list)
{
    FILE_ENTRY *newx = (FILE_ENTRY *)HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, list->feFiles,
                                  list->num_alloc * 2 * sizeof(*newx) );
    list->feFiles = newx;
    list->num_alloc *= 2;
}

/* adds a file to the FILE_ENTRY struct
 */
static void add_file_to_entry(FILE_ENTRY *feFile, LPCWSTR szFile)
{
    DWORD dwLen = lstrlenW(szFile) + 1;
    LPCWSTR ptr;
    LPCWSTR ptr2;

    feFile->szFullPath = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, dwLen * sizeof(WCHAR));
    lstrcpyW(feFile->szFullPath, szFile);

    ptr = StrRChrW(szFile, NULL, '\\');
    ptr2 = StrRChrW(szFile, NULL, '/');
    if (!ptr || ptr < ptr2)
        ptr = ptr2;
    if (ptr)
    {
        dwLen = ptr - szFile + 1;
        feFile->szDirectory = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, dwLen * sizeof(WCHAR));
        lstrcpynW(feFile->szDirectory, szFile, dwLen);

        dwLen = lstrlenW(feFile->szFullPath) - dwLen + 1;
        feFile->szFilename = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, dwLen * sizeof(WCHAR));
        lstrcpyW(feFile->szFilename, ptr + 1); /* skip over backslash */
    }
    feFile->bFromWildcard = FALSE;
}

static LPWSTR wildcard_to_file(LPCWSTR szWildCard, LPCWSTR szFileName)
{
    LPCWSTR ptr;
    LPCWSTR ptr2;
    LPWSTR szFullPath;
    DWORD dwDirLen, dwFullLen;

    ptr = StrRChrW(szWildCard, NULL, '\\');
    ptr2 = StrRChrW(szWildCard, NULL, '/');
    if (!ptr || ptr < ptr2)
        ptr = ptr2;
    dwDirLen = ptr - szWildCard + 1;

    dwFullLen = dwDirLen + lstrlenW(szFileName) + 1;
    szFullPath = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, dwFullLen * sizeof(WCHAR));

    lstrcpynW(szFullPath, szWildCard, dwDirLen + 1);
    lstrcatW(szFullPath, szFileName);

    return szFullPath;
}

static void parse_wildcard_files(FILE_LIST *flList, LPCWSTR szFile, LPDWORD pdwListIndex)
{
    WIN32_FIND_DATAW wfd;
    HANDLE hFile = FindFirstFileW(szFile, &wfd);
    FILE_ENTRY *file;
    LPWSTR szFullPath;
    BOOL res;

    if (hFile == INVALID_HANDLE_VALUE) return;

    for (res = TRUE; res; res = FindNextFileW(hFile, &wfd))
    {
        if (IsDotDir(wfd.cFileName))
            continue;

        if (*pdwListIndex >= flList->num_alloc)
            grow_list( flList );

        szFullPath = wildcard_to_file(szFile, wfd.cFileName);
        file = &flList->feFiles[(*pdwListIndex)++];
        add_file_to_entry(file, szFullPath);
        file->bFromWildcard = TRUE;
        file->attributes = wfd.dwFileAttributes;

        if (IsAttribDir(file->attributes))
            flList->bAnyDirectories = TRUE;

        HeapFree(GetProcessHeap(), 0, szFullPath);
    }

    FindClose(hFile);
}

/* takes the null-separated file list and fills out the FILE_LIST */
static HRESULT parse_file_list(FILE_LIST *flList, LPCWSTR szFiles, BOOL ParseWildcards = TRUE)
{
    LPCWSTR ptr = szFiles;
    WCHAR szCurFile[MAX_PATH];
    DWORD i = 0;

    if (!szFiles)
        return ERROR_INVALID_PARAMETER;

    flList->bAnyFromWildcard = FALSE;
    flList->bAnyDirectories = FALSE;
    flList->bAnyDontExist = FALSE;
    flList->num_alloc = 32;
    flList->dwNumFiles = 0;

    if (!szFiles[0])
        return S_OK;

    flList->feFiles = (FILE_ENTRY *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                flList->num_alloc * sizeof(FILE_ENTRY));

    while (*ptr)
    {
        if (i >= flList->num_alloc) grow_list( flList );

        /* change relative to absolute path */
        if (PathIsRelativeW(ptr))
        {
            GetCurrentDirectoryW(MAX_PATH, szCurFile);
            if (!PathCombineW(szCurFile, szCurFile, ptr))
                szCurFile[0] = UNICODE_NULL;
            flList->feFiles[i].bFromRelative = TRUE;
        }
        else
        {
            if (FAILED(StringCchCopyW(szCurFile, _countof(szCurFile), ptr)))
                szCurFile[0] = UNICODE_NULL;
            flList->feFiles[i].bFromRelative = FALSE;
        }

        /* parse wildcard files if they are in the filename */
        if (ParseWildcards && StrPBrkW(szCurFile, L"*?"))
        {
            parse_wildcard_files(flList, szCurFile, &i);
            flList->bAnyFromWildcard = TRUE;
            i--;
        }
        else
        {
            FILE_ENTRY *file = &flList->feFiles[i];
            add_file_to_entry(file, szCurFile);
            file->bFromWildcard = StrPBrkW(szCurFile, L"*?") != NULL;
            file->attributes = GetFileAttributesW( file->szFullPath );
            file->bExists = (file->attributes != INVALID_FILE_ATTRIBUTES);

            if (file->bFromWildcard)
                flList->bAnyFromWildcard = TRUE;
            else if (!file->bExists && szCurFile[0])
                flList->bAnyDontExist = TRUE;

            if (IsAttribDir(file->attributes))
                flList->bAnyDirectories = TRUE;
        }

        /* advance to the next string */
        ptr += lstrlenW(ptr) + 1;
        i++;
    }
    flList->dwNumFiles = i;

    return S_OK;
}

/* free the FILE_LIST */
static void destroy_file_list(FILE_LIST *flList)
{
    DWORD i;

    if (!flList || !flList->feFiles)
        return;

    for (i = 0; i < flList->dwNumFiles; i++)
    {
        HeapFree(GetProcessHeap(), 0, flList->feFiles[i].szDirectory);
        HeapFree(GetProcessHeap(), 0, flList->feFiles[i].szFilename);
        HeapFree(GetProcessHeap(), 0, flList->feFiles[i].szFullPath);
    }

    HeapFree(GetProcessHeap(), 0, flList->feFiles);
}

static CStringW try_find_new_name(LPCWSTR szDestPath, BOOL IsDir)
{
    CStringW base(szDestPath);
    CStringW ext(IsDir ? L"" : PathFindExtensionW(szDestPath));
    CStringW format;

    if (!ext.IsEmpty())
        base = base.Left(base.GetLength() - ext.GetLength());
    if (!format.LoadString(IDS_COPY_NAME))
        return CStringW();

    CStringW first;
    first.Format(format, (LPCWSTR)base);
    CStringW newName = first + ext;
    if (!PathFileExistsW(newName))
        return newName;

    for (int i = 2; i < NEW_FILENAME_ON_COPY_TRIES; i++)
    {
        newName.Format(L"%s (%d)%s", (LPCWSTR)first, i, (LPCWSTR)ext);
        if (!PathFileExistsW(newName))
            return newName;
    }

    return CStringW();
}

static void create_dest_dirs(LPCWSTR szDestDir)
{
    WCHAR dir[MAX_PATH];
    LPCWSTR ptr = StrChrW(szDestDir, '\\');

    /* make sure all directories up to last one are created */
    while (ptr && (ptr = StrChrW(ptr + 1, '\\')))
    {
        lstrcpynW(dir, szDestDir, ptr - szDestDir + 1);

        if (!PathFileExistsW(dir))
            SHNotifyCreateDirectoryW(dir, NULL);
    }

    /* create last directory */
    if (!PathFileExistsW(szDestDir))
        SHNotifyCreateDirectoryW(szDestDir, NULL);
}

static DWORD copy_move_item(FILE_OPERATION *op, const FILE_ENTRY *feFrom, const FILE_ENTRY *feTo, BOOL Append);

static void free_file_entry(FILE_ENTRY *Entry)
{
    HeapFree(GetProcessHeap(), 0, Entry->szDirectory);
    HeapFree(GetProcessHeap(), 0, Entry->szFilename);
    HeapFree(GetProcessHeap(), 0, Entry->szFullPath);
}

static DWORD copy_move_wildcard(FILE_OPERATION *op, const FILE_ENTRY *feFrom, const FILE_ENTRY *feTo)
{
    WCHAR szFrom[MAX_PATH + 1];
    FILE_LIST Files;
    DWORD i, ret = ERROR_SUCCESS;

    ZeroMemory(szFrom, sizeof(szFrom));
    StringCchCopyW(szFrom, MAX_PATH, feFrom->szFullPath);
    ZeroMemory(&Files, sizeof(Files));
    parse_file_list(&Files, szFrom);
    op->bManyFiles |= Files.dwNumFiles > 1;

    for (i = 0; i < Files.dwNumFiles && ret == ERROR_SUCCESS; i++)
        ret = copy_move_item(op, &Files.feFiles[i], feTo, TRUE);

    destroy_file_list(&Files);
    return ret;
}

static DWORD copy_move_dir(FILE_OPERATION *op, const FILE_ENTRY *feFrom, LPCWSTR szTarget)
{
    FILE_ENTRY FromDir, ToDir;
    WCHAR szPattern[MAX_PATH];
    const UINT attrib = FILE_ATTRIBUTE_DIRECTORY;
    const BOOL IsMove = op->req->wFunc == FO_MOVE;
    DWORD ret;

    if (op->req->fFlags & FOF_FILESONLY)
        return ERROR_SUCCESS;

    if (IsMove && FAILED(FileOpCallback(op, FOCE_PREMOVEITEM, feFrom->szFullPath, szTarget, attrib)))
        return ERROR_CANCELLED;

    ZeroMemory(&FromDir, sizeof(FromDir));
    ZeroMemory(&ToDir, sizeof(ToDir));
    PathCombineW(szPattern, feFrom->szFullPath, L"*.*");
    add_file_to_entry(&FromDir, szPattern);
    FromDir.attributes = INVALID_FILE_ATTRIBUTES;
    FromDir.bFromWildcard = TRUE;
    add_file_to_entry(&ToDir, szTarget);
    ToDir.attributes = GetFileAttributesW(szTarget);

    ret = copy_move_item(op, &FromDir, &ToDir, TRUE);

    if (IsMove)
    {
        BOOL Removed = ret == ERROR_SUCCESS && PathIsDirectoryEmptyW(feFrom->szFullPath) &&
                       Win32RemoveDirectoryW(feFrom->szFullPath);

        FileOpCallback(op, FOCE_POSTMOVEITEM, feFrom->szFullPath, szTarget, attrib, Removed ? S_OK : E_FAIL);
        if (Removed)
            _OperationItemComplete(op, 0);
    }
    else if (ret == ERROR_SUCCESS && !op->bCancelled)
    {
        _OperationItemComplete(op, 0);
    }

    free_file_entry(&ToDir);
    free_file_entry(&FromDir);
    return ret;
}

static DWORD copy_move_item(FILE_OPERATION *op, const FILE_ENTRY *feFrom, const FILE_ENTRY *feTo, BOOL Append)
{
    WCHAR szTarget[MAX_PATH];
    LPCWSTR szTargetDir = Append ? feTo->szFullPath : feTo->szDirectory;
    const BOOL IsMove = op->req->wFunc == FO_MOVE;
    const BOOL IsWildcard = StrPBrkW(feFrom->szFullPath, L"*?") != NULL;

    if (_OperationCancelled(op))
        return ERROR_CANCELLED;

    StringCchCopyW(szTarget, _countof(szTarget), feTo->szFullPath);
    if (Append && feFrom->szFilename)
        PathAppendW(szTarget, feFrom->szFilename);

    if (!IsWildcard && PathFileExistsW(szTarget))
    {
        BOOL TargetIsDir = PathIsDirectoryW(szTarget) != FALSE;

        if (TargetIsDir != IsAttribDir(feFrom->attributes))
            return TargetIsDir ? DE_FILEDESTISFLD : DE_FLDDESTISFILE;

        if (!lstrcmpiW(szTarget, feFrom->szFullPath) &&
            (IsMove || !(op->req->fFlags & FOF_RENAMEONCOLLISION)))
        {
            return TargetIsDir ? DE_DESTSAMETREE : DE_SAMEFILE;
        }

        if (op->req->fFlags & FOF_RENAMEONCOLLISION)
        {
            CStringW NewPath = try_find_new_name(szTarget, TargetIsDir);
            if (!NewPath.IsEmpty())
                StringCchCopyW(szTarget, _countof(szTarget), NewPath);
        }
        else if (!TargetIsDir && !(op->req->fFlags & FOF_NOCONFIRMATION) &&
                 !SHELL_ConfirmDialogW(op->hWndOwner, ASK_OVERWRITE_FILE,
                                       PathFindFileNameW(szTarget), op))
        {
            return op->bCancelled ? ERROR_CANCELLED : ERROR_SUCCESS;
        }
    }

    if (PathIsPrefixW(feFrom->szFullPath, feTo->szFullPath))
        return DE_DESTSUBTREE;

    if (szTargetDir && !PathFileExistsW(szTargetDir))
        create_dest_dirs(szTargetDir);

    if (Append && !PathIsDirectoryW(szTargetDir))
        return DE_INVALIDFILES;

    if (IsWildcard)
        return copy_move_wildcard(op, feFrom, feTo);

    if (IsAttribDir(feFrom->attributes))
        return copy_move_dir(op, feFrom, szTarget);

    if (IsMove)
        return SHNotifyMoveFileW(op, feFrom->szFullPath, szTarget, FALSE);

    return SHNotifyCopyFileW(op, feFrom->szFullPath, szTarget, FALSE);
}

static DWORD copy_move_files(FILE_OPERATION *op, const FILE_LIST *flFrom, const FILE_LIST *flTo)
{
    FILE_ENTRY Current;
    const FILE_ENTRY *Target;
    const BOOL MultiSource = flFrom->dwNumFiles > 1;
    const BOOL MultiDest = (op->req->fFlags & FOF_MULTIDESTFILES) != 0;
    DWORD i, ret = ERROR_SUCCESS;

    if (flFrom->bAnyDontExist)
        return ERROR_SHELL_INTERNAL_FILE_NOT_FOUND;

    for (i = 0; i < flFrom->dwNumFiles; i++)
    {
        if (!flFrom->feFiles[i].szFullPath[0])
        {
            if (MultiSource && !MultiDest && flTo->dwNumFiles && flTo->feFiles[0].szFullPath[0] &&
                !PathFileExistsW(flTo->feFiles[0].szFullPath))
            {
                create_dest_dirs(flTo->feFiles[0].szFullPath);
            }
            return DE_INVALIDFILES;
        }
    }

    for (i = 0; MultiDest && i < flFrom->dwNumFiles && i < flTo->dwNumFiles; i++)
    {
        if (!flTo->feFiles[i].szFullPath[0])
            return ERROR_ACCESS_DENIED;
    }

    ZeroMemory(&Current, sizeof(Current));
    for (i = 0; i < flFrom->dwNumFiles && ret == ERROR_SUCCESS; i++)
    {
        DWORD TargetIndex = MultiDest ? i : 0;
        BOOL Append;

        if (TargetIndex < flTo->dwNumFiles && flTo->feFiles[TargetIndex].szFullPath[0])
        {
            Target = &flTo->feFiles[TargetIndex];
        }
        else
        {
            if (!Current.szFullPath)
            {
                WCHAR szCurrent[MAX_PATH];

                GetCurrentDirectoryW(_countof(szCurrent), szCurrent);
                add_file_to_entry(&Current, szCurrent);
                Current.attributes = GetFileAttributesW(szCurrent);
            }
            Target = &Current;
        }

        Append = flFrom->bAnyFromWildcard ||
                 ((MultiSource || IsAttribDir(Target->attributes)) &&
                  (!MultiDest || flFrom->dwNumFiles != flTo->dwNumFiles));
        ret = copy_move_item(op, &flFrom->feFiles[i], Target, Append);
    }

    free_file_entry(&Current);
    return ret;
}

static BOOL confirm_delete_list(HWND hWnd, DWORD fFlags, BOOL fTrash, const FILE_LIST *flFrom)
{
    if (flFrom->dwNumFiles > 1)
    {
        WCHAR tmp[8];

        wnsprintfW(tmp, sizeof(tmp)/sizeof(tmp[0]), L"%d", flFrom->dwNumFiles);
        return SHELL_ConfirmDialogW(hWnd, (fTrash?ASK_TRASH_MULTIPLE_ITEM:ASK_DELETE_MULTIPLE_ITEM), tmp, NULL);
    }
    else
    {
        const FILE_ENTRY *fileEntry = &flFrom->feFiles[0];

        if (IsAttribFile(fileEntry->attributes))
            return SHELL_ConfirmDialogW(hWnd, (fTrash?ASK_TRASH_FILE:ASK_DELETE_FILE), fileEntry->szFullPath, NULL);
        else if (!(fFlags & FOF_FILESONLY && fileEntry->bFromWildcard))
            return SHELL_ConfirmDialogW(hWnd, (fTrash?ASK_TRASH_FOLDER:ASK_DELETE_FOLDER), fileEntry->szFullPath, NULL);
    }
    return TRUE;
}

/* the FO_DELETE operation */
static HRESULT delete_files(FILE_OPERATION *op, const FILE_LIST *flFrom)
{
    const FILE_ENTRY *fileEntry;
    DWORD i;
    BOOL bPathExists;
    BOOL bTrash;

    if (!flFrom->dwNumFiles)
        return ERROR_SUCCESS;

    /* Windows also checks only the first item */
    bTrash = (op->req->fFlags & FOF_ALLOWUNDO)
        && TRASH_CanTrashFile(flFrom->feFiles[0].szFullPath);

    BOOL confirm = !(op->req->fFlags & FOF_NOCONFIRMATION);
    if (bTrash && SHELL_GetSetting(SSF_NOCONFIRMRECYCLE, fNoConfirmRecycle))
        confirm = FALSE;
    if (confirm || (!bTrash && op->req->fFlags & FOF_WANTNUKEWARNING))
        if (!confirm_delete_list(op->hWndOwner, op->req->fFlags, bTrash, flFrom))
        {
            op->req->fAnyOperationsAborted = TRUE;
            return 0;
        }

    /* Check files. Do not delete one if one file does not exists */
    for (i = 0; i < flFrom->dwNumFiles; i++)
    {
        fileEntry = &flFrom->feFiles[i];

        if (fileEntry->attributes == (ULONG)-1)
        {
            if (fileEntry->szDirectory && !IsAttribDir(GetFileAttributesW(fileEntry->szDirectory)))
                return DE_INVALIDFILES;

            // This is a windows 2003 server specific value which has been removed.
            // Later versions of windows return ERROR_FILE_NOT_FOUND.
            return ERROR_SHELL_INTERNAL_FILE_NOT_FOUND;
        }
    }

    for (i = 0; i < flFrom->dwNumFiles; i++)
    {
        if (_OperationCancelled(op)) return ERROR_CANCELLED;
        bPathExists = TRUE;
        fileEntry = &flFrom->feFiles[i];

        if (!IsAttribFile(fileEntry->attributes) &&
            (op->req->fFlags & FOF_FILESONLY && fileEntry->bFromWildcard))
            continue;

        if (bTrash)
        {
            BOOL bDelete;
            ULONGLONG bytes = 0, items = 1;
            _SetOperationTexts(op, fileEntry->szFullPath, NULL);
            HRESULT hr = SHELL32_CountFileOperation(fileEntry->szFullPath, &bytes, &items, op->progress);
            if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return ERROR_CANCELLED;
            hr = FileOpCallback(op, FOCE_PREDELETEITEM, fileEntry->szFullPath, NULL, fileEntry->attributes);
            if (FAILED(hr))
            {
                FileOpCallback(op, FOCE_POSTDELETEITEM, fileEntry->szFullPath, NULL, fileEntry->attributes, hr);
                return ERROR_CANCELLED;
            }
            if (TRASH_TrashFile(fileEntry->szFullPath))
            {
                FileOpCallback(op, FOCE_POSTDELETEITEM, fileEntry->szFullPath, NULL, fileEntry->attributes, S_OK);
                _OperationItemComplete(op, bytes, items);
                UINT event = IsAttribFile(fileEntry->attributes) ? SHCNE_DELETE : SHCNE_RMDIR;
                SHChangeNotify(event, SHCNF_PATHW, fileEntry->szFullPath, NULL);
                continue;
            }

            /* Note: Windows silently deletes the file in such a situation, we show a dialog */
            if (!(op->req->fFlags & FOF_NOCONFIRMATION) || (op->req->fFlags & FOF_WANTNUKEWARNING))
                bDelete = SHELL_ConfirmDialogW(op->hWndOwner, ASK_CANT_TRASH_ITEM, fileEntry->szFullPath, NULL);
            else
                bDelete = TRUE;

            if (!bDelete)
            {
                op->req->fAnyOperationsAborted = TRUE;
                break;
            }
        }

        /* delete the file or directory */
        if (IsAttribFile(fileEntry->attributes))
            bPathExists = (ERROR_SUCCESS == SHNotifyDeleteFileW(op, fileEntry->szFullPath));
        else
            bPathExists = SHELL_DeleteDirectoryW(op, fileEntry->szFullPath, FALSE);

        if (!bPathExists)
        {
            DWORD err = GetLastError();

            if (ERROR_FILE_NOT_FOUND == err)
            {
                // This is a windows 2003 server specific value which ahs been removed.
                // Later versions of windows return ERROR_FILE_NOT_FOUND.
                return ERROR_SHELL_INTERNAL_FILE_NOT_FOUND;
            }
            else if (ERROR_PATH_NOT_FOUND == err)
            {
                return DE_INVALIDFILES;
            }
            else
            {
                return err;
            }
        }

        _OperationCancelled(op);
        /* Should fire on progress dialog only */
        if (op->bCancelled)
            return ERROR_CANCELLED;
    }

    return ERROR_SUCCESS;
}

/* the FO_RENAME files */
static DWORD merge_renamed_dir(FILE_OPERATION *op, LPCWSTR src, LPCWSTR dest)
{
    CAtlArray<CStringW> Names;
    WCHAR szPattern[MAX_PATH], szFrom[MAX_PATH], szTo[MAX_PATH];
    WIN32_FIND_DATAW wfd;
    DWORD ret = ERROR_SUCCESS;

    if (!PathCombineW(szPattern, src, L"*"))
        return ERROR_FILENAME_EXCED_RANGE;
    HANDLE hFind = FindFirstFileW(szPattern, &wfd);
    if (hFind != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!IsDotDir(wfd.cFileName) && Names.Add(wfd.cFileName) == (SIZE_T)-1)
                ret = ERROR_NOT_ENOUGH_MEMORY;
        } while (ret == ERROR_SUCCESS && FindNextFileW(hFind, &wfd));
        FindClose(hFind);
    }

    for (SIZE_T i = 0; i < Names.GetCount() && ret == ERROR_SUCCESS; i++)
    {
        if (!PathCombineW(szFrom, src, Names[i]) || !PathCombineW(szTo, dest, Names[i]))
            return ERROR_FILENAME_EXCED_RANGE;
        DWORD dwFrom = GetFileAttributesW(szFrom), dwTo = GetFileAttributesW(szTo);
        if (dwFrom == INVALID_FILE_ATTRIBUTES)
            continue;
        if (dwTo != INVALID_FILE_ATTRIBUTES && IsAttribDir(dwFrom) != IsAttribDir(dwTo))
            ret = IsAttribDir(dwTo) ? DE_FILEDESTISFLD : DE_FLDDESTISFILE;
        else if (dwTo != INVALID_FILE_ATTRIBUTES && IsAttribDir(dwTo))
            ret = merge_renamed_dir(op, szFrom, szTo);
        else
            ret = SHNotifyMoveFileW(op, szFrom, szTo, IsAttribDir(dwFrom));
    }

    if (ret == ERROR_SUCCESS)
        ret = SHNotifyRemoveDirectoryW(src);
    return ret;
}

static HRESULT rename_files(FILE_OPERATION *op,  const FILE_LIST *flFrom, const FILE_LIST *flTo)
{
    const FILE_ENTRY *feFrom;
    const FILE_ENTRY *feTo;

    if (flFrom->dwNumFiles != 1 || flFrom->bAnyFromWildcard)
        return DE_MANYSRC1DEST;

    feFrom = &flFrom->feFiles[0];
    if (!feFrom->bExists)
        return ERROR_SHELL_INTERNAL_FILE_NOT_FOUND;

    if (!flTo->dwNumFiles)
        return DE_DIFFDIR;

    feTo = &flTo->feFiles[0];
    if (!feFrom->szDirectory || !feTo->szDirectory || lstrcmpiW(feFrom->szDirectory, feTo->szDirectory))
        return DE_DIFFDIR;

    if (feTo->bExists)
    {
        if (IsAttribDir(feFrom->attributes) != IsAttribDir(feTo->attributes))
            return IsAttribDir(feTo->attributes) ? DE_FILEDESTISFLD : DE_FLDDESTISFILE;

        if (!(op->req->fFlags & FOF_NOCONFIRMATION))
            return ERROR_ALREADY_EXISTS;

        if (IsAttribDir(feFrom->attributes) && lstrcmpiW(feFrom->szFullPath, feTo->szFullPath))
            return merge_renamed_dir(op, feFrom->szFullPath, feTo->szFullPath);
    }

    return SHNotifyMoveFileW(op, feFrom->szFullPath, feTo->szFullPath, IsAttribDir(feFrom->attributes));
}

/* alert the user if an unsupported flag is used */
static void check_flags(FILEOP_FLAGS fFlags)
{
    WORD wUnsupportedFlags = FOF_NO_CONNECTED_ELEMENTS |
        FOF_NORECURSEREPARSE | FOF_WANTMAPPINGHANDLE;

    if (fFlags & wUnsupportedFlags)
        FIXME("Unsupported flags: %04x\n", fFlags);
}

#define GET_FILENAME(fe) ((fe)->szFilename[0] ? (fe)->szFilename : (fe)->szFullPath)

static DWORD check_target_list(const SHFILEOPSTRUCTW *lpFileOp, DWORD SourceCount)
{
    LPCWSTR Target;
    DWORD Count = 1;
    DWORD Index;

    if (lpFileOp->wFunc == FO_DELETE)
        return ERROR_SUCCESS;
    if (!lpFileOp->pTo)
        return ERROR_ACCESS_DENIED;

    if (lpFileOp->fFlags & FOF_MULTIDESTFILES)
    {
        DWORD TargetCount = 0;

        for (Target = lpFileOp->pTo; *Target; Target += lstrlenW(Target) + 1)
            TargetCount++;
        Count = min(SourceCount, TargetCount);
    }

    for (Index = 0, Target = lpFileOp->pTo; Index < Count && *Target; Index++, Target += lstrlenW(Target) + 1)
    {
        if (StrPBrkW(Target, L"*?"))
            return ERROR_INVALID_NAME;
    }

    return ERROR_SUCCESS;
}

static DWORD
validate_operation(FILE_OPERATION &op, FILE_LIST *flFrom, FILE_LIST *flTo)
{
    DWORD i, k, dwNumDest;
    WCHAR szFrom[MAX_PATH], szTo[MAX_PATH];
    CStringW strTitle, strText;
    const FILE_ENTRY *feFrom;
    const FILE_ENTRY *feTo;
    const SHFILEOPSTRUCTW *lpFileOp = op.req;
    UINT wFunc = lpFileOp->wFunc;

    dwNumDest = flTo->dwNumFiles;

    if ((wFunc != FO_COPY && wFunc != FO_MOVE) || !CanShowFileOpErrorUI(*lpFileOp))
        return ERROR_SUCCESS;

    for (k = 0; k < dwNumDest; ++k)
    {
        feTo = &flTo->feFiles[k];
        for (i = 0; i < flFrom->dwNumFiles; ++i)
        {
            feFrom = &flFrom->feFiles[i];
            StringCbCopyW(szFrom, sizeof(szFrom), feFrom->szFullPath);
            StringCbCopyW(szTo, sizeof(szTo), feTo->szFullPath);
            if (IsAttribDir(feTo->attributes))
            {
                PathAppendW(szTo, feFrom->szFilename);
            }

            // same path?
            if (lstrcmpiW(szFrom, szTo) == 0 &&
                (wFunc == FO_MOVE || !(lpFileOp->fFlags & FOF_RENAMEONCOLLISION)))
            {
                if (CanShowFileOpErrorUI(*lpFileOp))
                {
                    if (wFunc == FO_MOVE)
                    {
                        strTitle.LoadStringW(IDS_MOVEERRORTITLE);
                        if (IsAttribDir(feFrom->attributes))
                            strText.Format(IDS_MOVEERRORSAMEFOLDER, GET_FILENAME(feFrom));
                        else
                            strText.Format(IDS_MOVEERRORSAME, GET_FILENAME(feFrom));
                    }
                    else
                    {
                        strTitle.LoadStringW(IDS_COPYERRORTITLE);
                        strText.Format(IDS_COPYERRORSAME, GET_FILENAME(feFrom));
                        return ERROR_SUCCESS;
                    }
                    MessageBoxW(op.hWndOwner, strText, strTitle, MB_ICONERROR);
                    op.bHasDisplayedError++;
                    return DE_SAMEFILE;
                }
                return DE_OPCANCELLED;
            }

            // subfolder?
            if (IsAttribDir(feFrom->attributes))
            {
                size_t cchFrom = PathAddBackslashW(szFrom) - szFrom;
                size_t cchTo = PathAddBackslashW(szTo) - szTo;
                if (cchFrom < cchTo)
                {
                    WCHAR ch = szTo[cchFrom];
                    szTo[cchFrom] = 0;
                    int compare = lstrcmpiW(szFrom, szTo);
                    szTo[cchFrom] = ch;

                    if (compare == 0)
                    {
                        if (CanShowFileOpErrorUI(*lpFileOp))
                        {
                            if (wFunc == FO_MOVE)
                            {
                                strTitle.LoadStringW(IDS_MOVEERRORTITLE);
                                strText.Format(IDS_MOVEERRORSUBFOLDER, GET_FILENAME(feFrom));
                            }
                            else
                            {
                                strTitle.LoadStringW(IDS_COPYERRORTITLE);
                                strText.Format(IDS_COPYERRORSUBFOLDER, GET_FILENAME(feFrom));
                            }
                            MessageBoxW(op.hWndOwner, strText, strTitle, MB_ICONERROR);
                            op.bHasDisplayedError++;
                            return DE_DESTSUBTREE;
                        }
                        return DE_OPCANCELLED;
                    }
                }
            }
        }
    }

    return ERROR_SUCCESS;
}

int SHELL32_FileOperation(LPSHFILEOPSTRUCTW lpFileOp, FILEOPCALLBACK Callback, void *CallerData, FILEOP_PROGRESS *Progress)
{
    FILE_OPERATION op;
    FILE_LIST flFrom, flTo;
    int ret = 0;

    if (!lpFileOp || !lpFileOp->pFrom)
        return ERROR_INVALID_PARAMETER;

    ret = CoInitialize(NULL);
    if (FAILED(ret))
        return ret;

    lpFileOp->fAnyOperationsAborted = FALSE;
    check_flags(lpFileOp->fFlags);

    if (lpFileOp->wFunc != FO_MOVE && lpFileOp->wFunc != FO_COPY &&
        lpFileOp->wFunc != FO_DELETE && lpFileOp->wFunc != FO_RENAME)
    {
        CoUninitialize();
        return ERROR_INVALID_PARAMETER;
    }

    ZeroMemory(&flFrom, sizeof(FILE_LIST));
    ZeroMemory(&flTo, sizeof(FILE_LIST));

    if ((ret = parse_file_list(&flFrom, lpFileOp->pFrom, lpFileOp->wFunc == FO_DELETE)))
    {
        destroy_file_list(&flFrom);
        CoUninitialize();
        return ret;
    }

    if ((ret = check_target_list(lpFileOp, flFrom.dwNumFiles)))
    {
        destroy_file_list(&flFrom);
        CoUninitialize();
        return ret;
    }

    if (lpFileOp->wFunc != FO_DELETE)
        parse_file_list(&flTo, lpFileOp->pTo, FALSE);

    ZeroMemory(&op, sizeof(op));
    op.req = lpFileOp;
    op.totalSize.QuadPart = 0ull;
    op.completedSize.QuadPart = 0ull;
    op.bManyItems = (flFrom.dwNumFiles > 1);
    op.Callback = Callback;
    op.CallerCallbackData = CallerData;
    op.hWndOwner = GetAncestor(lpFileOp->hwnd, GA_ROOT);
    op.sharedProgress = Progress;
    if (Progress)
    {
        op.progress = Progress->Dialog;
        op.totalSize.QuadPart = Progress->TotalBytes;
        op.totalItems = Progress->TotalItems;
        op.bManyFiles = Progress->TotalItems > 1;
        Progress->SkippedFileConflict = FALSE;
        op.completedSize.QuadPart = Progress->CompletedBytes;
        op.completedItems = Progress->CompletedItems;
    }

    ret = validate_operation(op, &flFrom, &flTo);
    if (ret)
        goto cleanup;

    if (!Progress && lpFileOp->wFunc != FO_RENAME && !(lpFileOp->fFlags & FOF_SILENT)) {
        ret = CoCreateInstance(CLSID_ProgressDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IOperationsProgressDialog, &op.progress));
        if (FAILED(ret))
            goto cleanup;

        ret = op.progress->StartProgressDialog(op.hWndOwner, OPPROGDLG_ENABLEPAUSE);
        if (FAILED(ret)) goto cleanup;
        _SetOperationTitle(&op);
        _FileOpCountManager(&op, &flFrom);
        op.progress->SetMode(PDM_RUN);
        op.progress->ResetTimer();
        _OperationProgress(&op);
        if (_OperationCancelled(&op)) { ret = ERROR_CANCELLED; goto cleanup; }
    }
    else if (Progress && op.progress)
    {
        _SetOperationTitle(&op);
        op.progress->SetMode(PDM_RUN);
        _OperationProgress(&op);
    }

    FileOpCallback(&op, FOCE_STARTOPERATIONS, NULL, NULL, 0);

    switch (lpFileOp->wFunc)
    {
        case FO_COPY:
            ret = copy_move_files(&op, &flFrom, &flTo);
            break;
        case FO_DELETE:
            ret = delete_files(&op, &flFrom);
            break;
        case FO_MOVE:
            ret = copy_move_files(&op, &flFrom, &flTo);
            break;
        case FO_RENAME:
            ret = rename_files(&op, &flFrom, &flTo);
            break;
        default:
            ret = ERROR_INVALID_PARAMETER;
            break;
    }

cleanup:
    if (op.progress && !Progress) {
        op.progress->StopProgressDialog();
        op.progress->Release();
    }

    destroy_file_list(&flFrom);

    if (lpFileOp->wFunc != FO_DELETE)
        destroy_file_list(&flTo);
    else if (lpFileOp->fFlags & FOF_ALLOWUNDO)
        SHUpdateRecycleBinIcon();

    if (ret == ERROR_REQUEST_ABORTED) ret = ERROR_CANCELLED;
    if (ret == ERROR_CANCELLED && op.dwFatalError) ret = op.dwFatalError;
    if (ret == ERROR_CANCELLED || op.bCancelled)
        lpFileOp->fAnyOperationsAborted = TRUE;
    if (ret == ERROR_SHELL_INTERNAL_FILE_NOT_FOUND && LOBYTE(GetVersion()) >= 6)
        ret = ERROR_FILE_NOT_FOUND;

    HRESULT hr = SHELL32_FileOpErrorToHResult(ret);
    TRACE("SHFO FINISHOPERATIONS %#x (%d)\n", hr, ret);
    FileOpCallback(&op, FOCE_FINISHOPERATIONS, NULL, NULL, 0, hr);

    if (FAILED(hr) && CanShowFileOpErrorUI(*op.req) && !op.bHasDisplayedError)
        SHELL_ErrorBox(op.hWndOwner, hr);

    CoUninitialize();

    SetLastError(ERROR_SUCCESS);
    return ret;
}

/*************************************************************************
 * SHFileOperationW          [SHELL32.@]
 *
 * See SHFileOperationA
 */
int WINAPI SHFileOperationW(LPSHFILEOPSTRUCTW lpFileOp)
{
    return SHELL32_FileOperation(lpFileOp, NULL, NULL);
}

// Used by SHFreeNameMappings
static int CALLBACK _DestroyCallback(void *p, void *pData)
{
    LPSHNAMEMAPPINGW lp = (SHNAMEMAPPINGW *)p;

    SHFree(lp->pszOldPath);
    SHFree(lp->pszNewPath);

    return TRUE;
}

/*************************************************************************
 * SHFreeNameMappings      [shell32.246]
 *
 * Free the mapping handle returned by SHFileOperation if FOF_WANTSMAPPINGHANDLE
 * was specified.
 *
 * PARAMS
 *  hNameMapping [I] handle to the name mappings used during renaming of files
 *
 * RETURNS
 *  Nothing
 */
void WINAPI SHFreeNameMappings(HANDLE hNameMapping)
{
    if (hNameMapping)
    {
        DSA_DestroyCallback((HDSA) hNameMapping, _DestroyCallback, NULL);
    }
}

/*************************************************************************
 * SheGetDirA [SHELL32.@]
 *
 * drive = 0: returns the current directory path
 * drive > 0: returns the current directory path of the specified drive
 *            drive=1 -> A:  drive=2 -> B:  ...
 * returns 0 if successful
*/
EXTERN_C DWORD WINAPI SheGetDirA(DWORD drive, LPSTR buffer)
{
    WCHAR org_path[MAX_PATH];
    DWORD ret;
    char drv_path[3];

    /* change current directory to the specified drive */
    if (drive) {
        strcpy(drv_path, "A:");
        drv_path[0] += (char)drive-1;

        GetCurrentDirectoryW(MAX_PATH, org_path);

        SetCurrentDirectoryA(drv_path);
    }

    /* query current directory path of the specified drive */
    ret = GetCurrentDirectoryA(MAX_PATH, buffer);

    /* back to the original drive */
    if (drive)
        SetCurrentDirectoryW(org_path);

    if (!ret)
        return GetLastError();

    return 0;
}

/*************************************************************************
 * SheGetDirW [SHELL32.@]
 *
 * drive = 0: returns the current directory path
 * drive > 0: returns the current directory path of the specified drive
 *            drive=1 -> A:  drive=2 -> B:  ...
 * returns 0 if successful
 */
EXTERN_C DWORD WINAPI SheGetDirW(DWORD drive, LPWSTR buffer)
{
    WCHAR org_path[MAX_PATH];
    DWORD ret;
    char drv_path[3];

    /* change current directory to the specified drive */
    if (drive)
    {
        strcpy(drv_path, "A:");
        drv_path[0] += (char)drive-1;

        GetCurrentDirectoryW(MAX_PATH, org_path);

        SetCurrentDirectoryA(drv_path);
    }

    /* query current directory path of the specified drive */
    ret = GetCurrentDirectoryW(MAX_PATH, buffer);

    /* back to the original drive */
    if (drive)
        SetCurrentDirectoryW(org_path);

    if (!ret)
        return GetLastError();

    return 0;
}

/*************************************************************************
 * SheChangeDirA [SHELL32.@]
 *
 * changes the current directory to the specified path
 * and returns 0 if successful
 */
EXTERN_C DWORD WINAPI SheChangeDirA(LPSTR path)
{
    if (SetCurrentDirectoryA(path))
        return 0;
    else
        return GetLastError();
}

/*************************************************************************
 * SheChangeDirW [SHELL32.@]
 *
 * changes the current directory to the specified path
 * and returns 0 if successful
 */
EXTERN_C DWORD WINAPI SheChangeDirW(LPWSTR path)
{
    if (SetCurrentDirectoryW(path))
        return 0;
    else
        return GetLastError();
}

/*************************************************************************
 * IsNetDrive            [SHELL32.66]
 */
EXTERN_C int WINAPI IsNetDrive(int drive)
{
    char root[4];
    strcpy(root, "A:\\");
    root[0] += (char)drive;
    return (GetDriveTypeA(root) == DRIVE_REMOTE);
}


/*************************************************************************
 * RealDriveType                [SHELL32.524]
 */
EXTERN_C INT WINAPI RealDriveType(INT drive, BOOL bQueryNet)
{
    char root[] = "A:\\";
    root[0] += (char)drive;
    return GetDriveTypeA(root);
}

/***********************************************************************
 *              SHPathPrepareForWriteW (SHELL32.@)
 */
EXTERN_C HRESULT WINAPI SHPathPrepareForWriteW(HWND hwnd, IUnknown *modless, LPCWSTR path, DWORD flags)
{
    DWORD res;
    DWORD err;
    LPCWSTR realpath;
    int len;
    WCHAR* last_slash;
    WCHAR* temppath=NULL;

    TRACE("%p %p %s 0x%08x\n", hwnd, modless, debugstr_w(path), flags);

    if (flags & ~(SHPPFW_DIRCREATE|SHPPFW_ASKDIRCREATE|SHPPFW_IGNOREFILENAME))
        FIXME("unimplemented flags 0x%08x\n", flags);

    /* cut off filename if necessary */
    if (flags & SHPPFW_IGNOREFILENAME)
    {
        last_slash = StrRChrW(path, NULL, '\\');
        if (last_slash == NULL)
            len = 1;
        else
            len = last_slash - path + 1;
        temppath = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, len * sizeof(WCHAR));
        if (!temppath)
            return E_OUTOFMEMORY;
        StrCpyNW(temppath, path, len);
        realpath = temppath;
    }
    else
    {
        realpath = path;
    }

    /* try to create the directory if asked to */
    if (flags & (SHPPFW_DIRCREATE|SHPPFW_ASKDIRCREATE))
    {
        if (flags & SHPPFW_ASKDIRCREATE)
            FIXME("treating SHPPFW_ASKDIRCREATE as SHPPFW_DIRCREATE\n");

        SHCreateDirectoryExW(0, realpath, NULL);
    }

    /* check if we can access the directory */
    res = GetFileAttributesW(realpath);

    HeapFree(GetProcessHeap(), 0, temppath);

    if (res == INVALID_FILE_ATTRIBUTES)
    {
        err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND)
            return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
        return HRESULT_FROM_WIN32(err);
    }
    else if (res & FILE_ATTRIBUTE_DIRECTORY)
        return S_OK;
    else
        return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
}

/***********************************************************************
 *              SHPathPrepareForWriteA (SHELL32.@)
 */
EXTERN_C HRESULT WINAPI SHPathPrepareForWriteA(HWND hwnd, IUnknown *modless, LPCSTR path, DWORD flags)
{
    WCHAR wpath[MAX_PATH];
    MultiByteToWideChar( CP_ACP, 0, path, -1, wpath, MAX_PATH);
    return SHPathPrepareForWriteW(hwnd, modless, wpath, flags);
}

static PWSTR SHELL_DupSZZ(PCWSTR Input)
{
    SIZE_T len = wcslen(Input), cb = (len + 2) * sizeof(*Input);
    PWSTR Output = (PWSTR)SHAlloc(cb);
    if (Output)
    {
        CopyMemory(Output, Input, cb - sizeof(*Input));
        Output[len + 1] = UNICODE_NULL;
    }
    return Output;
}

HRESULT SHELL_SingleFileOperation(HWND hWnd, UINT Op, PCWSTR Src, PCWSTR Dest, UINT Flags, PWSTR *ppNewName)
{
    HRESULT hr = S_OK;
    if ((Src = SHELL_DupSZZ(Src)) == NULL)
        hr = E_OUTOFMEMORY;
    if (Dest && (Dest = SHELL_DupSZZ(Dest)) == NULL)
        hr = E_OUTOFMEMORY;

    SHFILEOPSTRUCTW fos = { hWnd, Op, Src, Dest, (FILEOP_FLAGS)Flags };
    if (ppNewName)
    {
        *ppNewName = NULL;
        fos.fFlags |= FOF_WANTMAPPINGHANDLE;
    }

    if (SUCCEEDED(hr))
    {
        int err = SHFileOperationW(&fos);
        hr = SHELL32_FileOpErrorToHResult(err, fos.fAnyOperationsAborted);
    }
    else if (CanShowFileOpErrorUI(fos))
    {
        SHELL_ErrorBox(hWnd, hr);
    }
    SHFree(const_cast<PWSTR>(Src));
    SHFree(const_cast<PWSTR>(Dest));

    if (fos.hNameMappings)
    {
        if (SUCCEEDED(hr) && ppNewName)
        {
            assert(DSA_GetItemCount((HDSA)fos.hNameMappings) == 1);
            SHNAMEMAPPINGW *pMap = (SHNAMEMAPPINGW*)DSA_GetItemPtr((HDSA)fos.hNameMappings, 0);
            if ((*ppNewName = SHELL_DupSZZ(pMap->pszNewPath)) == NULL)
                hr = S_FALSE;
        }
        SHFreeNameMappings(fos.hNameMappings);
    }
    return hr;
}


/*
 * The two following background operations were modified from filedefext.cpp
 * They use an inordinate amount of mutable state across the string functions,
 * so are not easy to follow and care is required when modifying.
 */

DWORD WINAPI
_FileOpCountManager(FILE_OPERATION *op, const FILE_LIST *from)
{
    DWORD ticks = GetTickCount();
    FILE_ENTRY *entryToCount;

    for (UINT i = 0; i < from->dwNumFiles; i++)
    {
        entryToCount = &from->feFiles[i];

        WCHAR theFileName[MAX_PATH];
        StringCchCopyW(theFileName, MAX_PATH, entryToCount->szFullPath);
        _FileOpCount(op, theFileName, IsAttribDir(entryToCount->attributes), &ticks);
        if (op->bCancelled) break;
    }
    return 0;
}

// All path manipulations, even when this function is nested, occur on the one buffer.
static BOOL
_FileOpCount(FILE_OPERATION *op, LPWSTR pwszBuf, BOOL bFolder, DWORD *ticks)
{
    /* Find filename position */
    UINT cchBuf = wcslen(pwszBuf);
    WCHAR *pwszFilename = pwszBuf + cchBuf;
    size_t cchFilenameMax = MAX_PATH - cchBuf;
    if (!cchFilenameMax)
        return FALSE;

    if (bFolder) {
        if (op->totalItems < MAXULONGLONG) ++op->totalItems;
        *(pwszFilename++) = '\\';
        --cchFilenameMax;
        /* Find all files, FIXME: shouldn't be "*"? */
        StringCchCopyW(pwszFilename, cchFilenameMax, L"*");
    }

    WIN32_FIND_DATAW wfd;
    HANDLE hFind = FindFirstFileW(pwszBuf, &wfd);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        ERR("FindFirstFileW %ls failed\n", pwszBuf);
        return FALSE;
    }

    do
    {
        if (wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            /* Don't process "." and ".." items */
            if (!wcscmp(wfd.cFileName, L".") || !wcscmp(wfd.cFileName, L".."))
                continue;

            StringCchCopyW(pwszFilename, cchFilenameMax, wfd.cFileName);
            _FileOpCount(op, pwszBuf, TRUE, ticks);
        }
        else
        {
            ULARGE_INTEGER FileSize;
            FileSize.u.LowPart  = wfd.nFileSizeLow;
            FileSize.u.HighPart = wfd.nFileSizeHigh;
            op->totalSize.QuadPart += min(FileSize.QuadPart, MAXULONGLONG - op->totalSize.QuadPart);
            if (op->totalItems < MAXULONGLONG) ++op->totalItems;
        }
        if (GetTickCount() - *ticks > (DWORD) 500)
        {
            // Check if the dialog has ended. If it has, we'll spin down.
            _OperationProgress(op);
            _OperationCancelled(op);

            if (op->bCancelled)
                break;
            *ticks = GetTickCount();
        }
    } while(FindNextFileW(hFind, &wfd));

    FindClose(hFind);
    return TRUE;
}

HRESULT SHELL32_CountFileOperation(PCWSTR Path, ULONGLONG *Bytes, ULONGLONG *Items, IOperationsProgressDialog *Dialog)
{
    WCHAR path[MAX_PATH];
    HRESULT hr = StringCchCopyW(path, _countof(path), Path);
    if (FAILED(hr)) return hr;
    DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) return HRESULT_FROM_WIN32(GetLastError());
    FILE_OPERATION op = {0};
    op.progress = Dialog;
    DWORD ticks = GetTickCount();
    if (!_FileOpCount(&op, path, !!(attributes & FILE_ATTRIBUTE_DIRECTORY), &ticks)) return HRESULT_FROM_WIN32(GetLastError());
    if (op.bCancelled) return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    *Bytes = op.totalSize.QuadPart;
    *Items = op.totalItems;
    return S_OK;
}
