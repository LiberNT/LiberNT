/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot components: table, download, verification and installation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "libernt.h"

#define COBJMACROS
#include <initguid.h>
#include <objbase.h>
#include <bits.h>
#include <netlistmgr.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <msi.h>

#include <libernt/pkgqueue.h>

#include "oobe.h"
#include "resource.h"

#define NDEBUG
#include <debug.h>

#define APP_NO_PROGRESS_TIMEOUT 120000
#define APP_POLL_INTERVAL       250
#define APP_RETRY_DELAY         60
#define INTERNET_WAIT_LIMIT     30000
#define INTERNET_WAIT_POLL      1000

#define COMPONENTS_HISTORY_KEY  L"SOFTWARE\\LiberNT\\Components\\History"

POOBE_APP OobeApps;
ULONG OobeAppCount;
BOOL ShowAppsHistory;
static volatile LONG AppsCancelled;

VOID
CancelOobeApps(VOID)
{
    InterlockedExchange(&AppsCancelled, 1);
}

BOOL
IsOobeAppsCancelled(VOID)
{
    return InterlockedCompareExchange(&AppsCancelled, 0, 0) != 0;
}

static PCWSTR
GetArchitectureName(VOID)
{
    SYSTEM_INFO Info;

    GetNativeSystemInfo(&Info);
    switch (Info.wProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_AMD64:
            return L"amd64";
        case PROCESSOR_ARCHITECTURE_ARM64:
            return L"arm64";
        case PROCESSOR_ARCHITECTURE_INTEL:
            return L"x86";
        case PROCESSOR_ARCHITECTURE_RISCV64:
            return L"riscv64";
        default:
            return L"unknown";
    }
}

static BOOL
GetInfString(
    _In_ HINF hInf,
    _In_ PCWSTR Section,
    _In_ PCWSTR Key,
    _Out_writes_(cchValue) PWSTR Value,
    _In_ DWORD cchValue)
{
    INFCONTEXT Context;

    Value[0] = UNICODE_NULL;
    return SetupFindFirstLineW(hInf, Section, Key, &Context) &&
           SetupGetStringFieldW(&Context, 1, Value, cchValue, NULL);
}

static BOOL
ReadRegString(
    _In_ HKEY hKey,
    _In_ PCWSTR Name,
    _Out_writes_(cchValue) PWSTR Value,
    _In_ DWORD cchValue)
{
    DWORD Type = 0;
    DWORD Size = cchValue * sizeof(WCHAR);

    Value[0] = UNICODE_NULL;
    if (RegQueryValueExW(hKey, Name, NULL, &Type, (LPBYTE)Value, &Size) != ERROR_SUCCESS ||
        (Type != REG_SZ && Type != REG_EXPAND_SZ) || Size < sizeof(WCHAR))
    {
        Value[0] = UNICODE_NULL;
        return FALSE;
    }
    Value[cchValue - 1] = UNICODE_NULL;
    return TRUE;
}

static BOOL
IsOobeAppPreselected(
    _In_ HINF hInf,
    _In_ PCWSTR Section)
{
    WCHAR Value[8];

    return !GetInfString(hInf, Section, L"Preselected", Value, ARRAYSIZE(Value)) || _wcsicmp(Value, L"no") != 0;
}

static BOOL
HasSuccessfulHistory(
    _In_ PCWSTR Section)
{
    HKEY hRoot, hSub;
    WCHAR KeyName[160], Component[128], Action[32];
    DWORD Index, NameLen, Result, Type, Size;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, COMPONENTS_HISTORY_KEY, 0, KEY_READ, &hRoot) != ERROR_SUCCESS)
        return FALSE;

    for (Index = 0; !Found; Index++)
    {
        NameLen = ARRAYSIZE(KeyName);
        if (RegEnumKeyExW(hRoot, Index, KeyName, &NameLen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(hRoot, KeyName, 0, KEY_READ, &hSub) != ERROR_SUCCESS)
            continue;
        Size = sizeof(Result);
        Type = 0;
        if (ReadRegString(hSub, L"Component", Component, ARRAYSIZE(Component)) &&
            _wcsicmp(Component, Section) == 0 &&
            RegQueryValueExW(hSub, L"Result", NULL, &Type, (LPBYTE)&Result, &Size) == ERROR_SUCCESS &&
            Type == REG_DWORD && Result == ERROR_SUCCESS &&
            (!ReadRegString(hSub, L"Action", Action, ARRAYSIZE(Action)) || _wcsicmp(Action, L"install") == 0))
        {
            Found = TRUE;
        }
        RegCloseKey(hSub);
    }

    RegCloseKey(hRoot);
    return Found;
}

static VOID
SaveComponentHistory(
    _In_ const OOBE_APP* App)
{
    SYSTEMTIME Now;
    WCHAR Stamp[32], SubKey[256];
    HKEY hKey;
    DWORD Result = App->Result;

    if (!App->Section[0])
        return;

    GetLocalTime(&Now);
    StringCchPrintfW(Stamp, ARRAYSIZE(Stamp), L"%04u-%02u-%02u %02u:%02u:%02u",
                     Now.wYear, Now.wMonth, Now.wDay, Now.wHour, Now.wMinute, Now.wSecond);
    StringCchPrintfW(SubKey, ARRAYSIZE(SubKey), L"%s\\%04u%02u%02u%02u%02u%02u%03u-%s",
                     COMPONENTS_HISTORY_KEY, Now.wYear, Now.wMonth, Now.wDay,
                     Now.wHour, Now.wMinute, Now.wSecond, Now.wMilliseconds, App->Section);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, SubKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL) != ERROR_SUCCESS)
        return;

    RegSetValueExW(hKey, L"Action", 0, REG_SZ, (const BYTE*)L"install", sizeof(L"install"));
    RegSetValueExW(hKey, L"Component", 0, REG_SZ, (const BYTE*)App->Section,
                   (DWORD)((wcslen(App->Section) + 1) * sizeof(WCHAR)));
    RegSetValueExW(hKey, L"Name", 0, REG_SZ, (const BYTE*)App->Name,
                   (DWORD)((wcslen(App->Name) + 1) * sizeof(WCHAR)));
    RegSetValueExW(hKey, L"Url", 0, REG_SZ, (const BYTE*)App->Url,
                   (DWORD)((wcslen(App->Url) + 1) * sizeof(WCHAR)));
    if (App->Sha256[0])
    {
        RegSetValueExW(hKey, L"Sha256", 0, REG_SZ, (const BYTE*)App->Sha256,
                       (DWORD)((wcslen(App->Sha256) + 1) * sizeof(WCHAR)));
    }
    RegSetValueExW(hKey, L"Installed", 0, REG_SZ, (const BYTE*)Stamp,
                   (DWORD)((wcslen(Stamp) + 1) * sizeof(WCHAR)));
    RegSetValueExW(hKey, L"Result", 0, REG_DWORD, (const BYTE*)&Result, sizeof(Result));
    RegCloseKey(hKey);
}

static BOOL
IsOobeAppPresent(
    _In_ const OOBE_APP* App)
{
    if (HasOobeAppDetection(App))
        return IsOobeAppDetected(App);
    return HasSuccessfulHistory(App->Section);
}

ULONG
LoadOobeApps(
    _Out_ POOBE_APP* Apps,
    _In_ BOOL IncludePresent)
{
    WCHAR Path[MAX_PATH];
    WCHAR Section[64];
    WCHAR AppSection[128];
    WCHAR Type[16];
    WCHAR Space[16];
    WCHAR Unattended[8];
    WCHAR Language[8];
    INFCONTEXT Context, LangContext;
    POOBE_APP Items = NULL, NewItems;
    ULONG Count = 0;
    PWSTR Name;
    HINF hInf;
    DWORD Length;

    *Apps = NULL;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (Length == 0 || Length >= ARRAYSIZE(Path) || !(Name = wcsrchr(Path, L'\\')))
        return 0;
    *Name = UNICODE_NULL;
    if (FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\oobeapps.inf")))
        return 0;

    hInf = SetupOpenInfFileW(Path, NULL, INF_STYLE_WIN4, NULL);
    if (hInf == INVALID_HANDLE_VALUE)
        return 0;

    StringCchPrintfW(Section, ARRAYSIZE(Section), L"Apps.%s", GetArchitectureName());
    if (SetupFindFirstLineW(hInf, Section, NULL, &Context))
    {
        do
        {
            POOBE_APP App;

            if (!SetupGetStringFieldW(&Context, 0, AppSection, ARRAYSIZE(AppSection), NULL))
                continue;

            NewItems = Items ? HeapReAlloc(ProcessHeap, HEAP_ZERO_MEMORY, Items, (Count + 1) * sizeof(*Items))
                             : HeapAlloc(ProcessHeap, HEAP_ZERO_MEMORY, sizeof(*Items));
            if (!NewItems)
                break;
            Items = NewItems;
            App = &Items[Count];
            StringCchCopyW(App->Section, ARRAYSIZE(App->Section), AppSection);

            if (!GetInfString(hInf, AppSection, L"Name", App->Name, ARRAYSIZE(App->Name)) ||
                !GetInfString(hInf, AppSection, L"Url", App->Url, ARRAYSIZE(App->Url)) ||
                !GetInfString(hInf, AppSection, L"File", App->File, ARRAYSIZE(App->File)) ||
                !GetInfString(hInf, AppSection, L"Type", Type, ARRAYSIZE(Type)))
            {
                DPRINT1("Component %S in %S is incomplete\n", AppSection, Path);
                continue;
            }
            GetInfString(hInf, AppSection, L"Arguments", App->Arguments, ARRAYSIZE(App->Arguments));
            GetInfString(hInf, AppSection, L"Extract", App->Extract, ARRAYSIZE(App->Extract));
            GetInfString(hInf, AppSection, L"Package", App->Package, ARRAYSIZE(App->Package));
            GetInfString(hInf, AppSection, L"Signer", App->Signer, ARRAYSIZE(App->Signer));
            GetInfString(hInf, AppSection, L"Sha256", App->Sha256, ARRAYSIZE(App->Sha256));
            if (GetInfString(hInf, AppSection, L"Space", Space, ARRAYSIZE(Space)))
                App->SpaceMb = wcstoul(Space, NULL, 10);
            if (GetInfString(hInf, AppSection, L"Unattended", Unattended, ARRAYSIZE(Unattended)))
                App->Unattended = (_wcsicmp(Unattended, L"yes") == 0);
            if (SetupFindFirstLineW(hInf, AppSection, L"Languages", &LangContext))
            {
                DWORD Field, Fields = SetupGetFieldCount(&LangContext);

                for (Field = 1; Field <= Fields && App->LanguageCount < ARRAYSIZE(App->Languages); Field++)
                {
                    if (SetupGetStringFieldW(&LangContext, Field, Language, ARRAYSIZE(Language), NULL) && Language[0])
                        App->Languages[App->LanguageCount++] = (LANGID)wcstoul(Language, NULL, 16);
                }
            }
            if (!App->Signer[0] && !App->Sha256[0])
            {
                DPRINT1("Component %S has neither a signer nor a hash\n", AppSection);
                continue;
            }
            if (!GetInfString(hInf, AppSection, L"Detect", App->Detect, ARRAYSIZE(App->Detect)))
                App->Detect[0] = UNICODE_NULL;
            App->DetectReg[0] = UNICODE_NULL;
            App->DetectRegValue[0] = UNICODE_NULL;
            {
                WCHAR Runtime[16];
                INFCONTEXT DetectCtx;

                if (GetInfString(hInf, AppSection, L"DetectVCRuntime", Runtime, ARRAYSIZE(Runtime)))
                {
                    if (SUCCEEDED(StringCchPrintfW(App->DetectReg, ARRAYSIZE(App->DetectReg),
                                                   L"SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\%s", Runtime)))
                    {
                        StringCchCopyW(App->DetectRegValue, ARRAYSIZE(App->DetectRegValue), L"Installed");
                    }
                }
                else if (SetupFindFirstLineW(hInf, AppSection, L"DetectRegistry", &DetectCtx) &&
                         SetupGetStringFieldW(&DetectCtx, 1, App->DetectReg, ARRAYSIZE(App->DetectReg), NULL) &&
                         SetupGetStringFieldW(&DetectCtx, 2, App->DetectRegValue, ARRAYSIZE(App->DetectRegValue), NULL))
                {
                }
                else if (!GetInfString(hInf, AppSection, L"DetectReg", App->DetectReg, ARRAYSIZE(App->DetectReg)))
                {
                    App->DetectReg[0] = UNICODE_NULL;
                }
            }
            App->Present = IsOobeAppPresent(App);
            if (App->Present && !IncludePresent)
            {
                DPRINT("Component %S is already present\n", App->Name);
                continue;
            }

            App->Msi = (_wcsicmp(Type, L"msi") == 0);
            if ((App->Extract[0] != UNICODE_NULL) != (App->Package[0] != UNICODE_NULL) ||
                (App->Extract[0] && !App->Msi))
            {
                DPRINT1("Component %S does not name the MSI its package carries\n", AppSection);
                continue;
            }
            App->Selected = !App->Present && IsOobeAppPreselected(hInf, AppSection);
            App->Result = ERROR_SUCCESS;
            Count++;
        } while (SetupFindNextLine(&Context, &Context));
    }

    SetupCloseInfFile(hInf);
    *Apps = Items;
    return Count;
}

BOOL
GetSystemDriveSpace(
    _Out_opt_ PULONGLONG TotalMb,
    _Out_ PULONGLONG FreeMb)
{
    ULARGE_INTEGER FreeBytes, TotalBytes;
    WCHAR Root[MAX_PATH];

    *FreeMb = 0;
    if (TotalMb)
        *TotalMb = 0;
    if (GetWindowsDirectoryW(Root, ARRAYSIZE(Root)) < 3)
        return FALSE;
    Root[3] = UNICODE_NULL;
    if (!GetDiskFreeSpaceExW(Root, &FreeBytes, &TotalBytes, NULL))
        return FALSE;

    *FreeMb = FreeBytes.QuadPart / (1024 * 1024);
    if (TotalMb)
        *TotalMb = TotalBytes.QuadPart / (1024 * 1024);
    return TRUE;
}

static PCWSTR
GetUrlHost(
    _In_ PCWSTR Url,
    _Out_writes_(cchHost) PWSTR Host,
    _In_ SIZE_T cchHost)
{
    PCWSTR Start = wcsstr(Url, L"://");
    PCWSTR End;

    Start = Start ? Start + 3 : Url;
    End = wcschr(Start, L'/');
    StringCchCopyNW(Host, cchHost, Start, End ? (SIZE_T)(End - Start) : wcslen(Start));
    return Host;
}

static VOID
FillAppList(
    _In_ HWND hList)
{
    LVCOLUMNW Column;
    LVITEMW Item;
    WCHAR Text[128];
    WCHAR Format[64];
    WCHAR Name[192];
    ULONG Index;
    RECT rc;

    ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    GetClientRect(hList, &rc);

    ZeroMemory(&Column, sizeof(Column));
    Column.mask = LVCF_TEXT | LVCF_WIDTH;
    LoadStringW(GetModuleHandleW(NULL), IDS_APPS_COL_NAME, Text, ARRAYSIZE(Text));
    Column.pszText = Text;
    Column.cx = (rc.right - rc.left) * 2 / 3;
    ListView_InsertColumn(hList, 0, &Column);
    LoadStringW(GetModuleHandleW(NULL), IDS_APPS_COL_SOURCE, Text, ARRAYSIZE(Text));
    Column.pszText = Text;
    Column.cx = (rc.right - rc.left) - Column.cx - GetSystemMetrics(SM_CXVSCROLL);
    ListView_InsertColumn(hList, 1, &Column);

    for (Index = 0; Index < OobeAppCount; Index++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_TEXT | LVIF_PARAM;
        Item.iItem = (INT)Index;
        Item.pszText = OobeApps[Index].Name;
        if (OobeApps[Index].Present &&
            LoadStringW(GetModuleHandleW(NULL), IDS_APPS_INSTALLED, Format, ARRAYSIZE(Format)) &&
            SUCCEEDED(StringCchPrintfW(Name, ARRAYSIZE(Name), Format, OobeApps[Index].Name)))
        {
            Item.pszText = Name;
        }
        Item.lParam = Index;
        Item.iItem = ListView_InsertItem(hList, &Item);
        ListView_SetItemText(hList, Item.iItem, 1,
                             (PWSTR)GetUrlHost(OobeApps[Index].Url, Text, ARRAYSIZE(Text)));
        ListView_SetCheckState(hList, Item.iItem, OobeApps[Index].Selected);
    }
}

static VOID
ApplyAppLanguage(
    _In_ HWND hList,
    _In_ PCWSTR LocaleId)
{
    static LANGID AppliedLanguage;
    LANGID LangId = LANGIDFROMLCID(wcstoul(LocaleId, NULL, 16));
    INT iItem, Items;
    LVITEMW Item;

    if (LangId == AppliedLanguage)
        return;
    AppliedLanguage = LangId;
    SelectOobeAppsForLanguage(OobeApps, OobeAppCount, LangId);

    Items = ListView_GetItemCount(hList);
    for (iItem = 0; iItem < Items; iItem++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_PARAM;
        Item.iItem = iItem;
        if (ListView_GetItem(hList, &Item) && (ULONG)Item.lParam < OobeAppCount &&
            OobeApps[Item.lParam].LanguageCount != 0)
        {
            ListView_SetCheckState(hList, iItem, OobeApps[Item.lParam].Selected);
        }
    }
}

static ULONG
GetSelectedSpace(
    _In_ HWND hList)
{
    INT iItem, Items = ListView_GetItemCount(hList);
    ULONG SpaceMb = 0;
    LVITEMW Item;

    for (iItem = 0; iItem < Items; iItem++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_PARAM;
        Item.iItem = iItem;
        if (ListView_GetItem(hList, &Item) && (ULONG)Item.lParam < OobeAppCount &&
            ListView_GetCheckState(hList, iItem))
        {
            SpaceMb += OobeApps[Item.lParam].SpaceMb;
        }
    }
    return SpaceMb;
}

static VOID
ShowAppSpace(
    _In_ HWND hwndDlg)
{
    WCHAR Text[256];
    ULONGLONG FreeMb;

    Text[0] = UNICODE_NULL;
    if (GetSystemDriveSpace(NULL, &FreeMb))
    {
        LoadPrintfW(Text, ARRAYSIZE(Text), IDS_OOBE_APPS_SPACE,
                    GetSelectedSpace(GetDlgItem(hwndDlg, IDC_APPLIST)), FreeMb);
    }
    SetDlgItemTextW(hwndDlg, IDC_APPSPACE, Text);
}

INT_PTR
CALLBACK
AppsPageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    static SIZE BaseSize;
    static RECT RcList, RcSpace, RcNote, RcHist;
    static HWND hNote;
    HWND hList = GetDlgItem(hwndDlg, IDC_APPLIST);
    INT_PTR Brush;

    Brush = SetupFrameHandleCtlColor(uMsg, wParam);
    if (Brush)
        return Brush;

    switch (uMsg)
    {
        case WM_INITDIALOG:
        {
            RECT rc;
            HWND hChild;

            SetWindowLongPtrW(hwndDlg, DWLP_USER, lParam);
            if (ShowAppsHistory)
                SetResText(GetParent(hwndDlg), IDS_APPS_CAPTION);
            FillAppList(hList);
            SetupFrameApplyListTheme(hList);
            ShowDlgItem(hwndDlg, IDC_APPSHISTORY, ShowAppsHistory ? SW_SHOW : SW_HIDE);
            ShowAppSpace(hwndDlg);
            GetClientRect(hwndDlg, &rc);
            BaseSize.cx = rc.right - rc.left;
            BaseSize.cy = rc.bottom - rc.top;
            GetWindowRect(hList, &RcList);
            MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&RcList, 2);
            GetWindowRect(GetDlgItem(hwndDlg, IDC_APPSPACE), &RcSpace);
            MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&RcSpace, 2);
            GetWindowRect(GetDlgItem(hwndDlg, IDC_APPSHISTORY), &RcHist);
            MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&RcHist, 2);
            hNote = NULL;
            for (hChild = GetWindow(hwndDlg, GW_CHILD); hChild; hChild = GetWindow(hChild, GW_HWNDNEXT))
            {
                if (GetDlgCtrlID(hChild) == -1)
                {
                    hNote = hChild;
                    GetWindowRect(hNote, &RcNote);
                    MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&RcNote, 2);
                    break;
                }
            }
            return FALSE;
        }

        case SPN_QUERYSKIP:
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, OobeAppCount == 0);
            return TRUE;

        case WM_SIZE:
        {
            INT dx, dy, Width, Col0;

            if (BaseSize.cx <= 0 || BaseSize.cy <= 0)
                return TRUE;
            dx = LOWORD(lParam) - BaseSize.cx;
            dy = HIWORD(lParam) - BaseSize.cy;
            SetWindowPos(hList, NULL, RcList.left, RcList.top,
                         (RcList.right - RcList.left) + dx, (RcList.bottom - RcList.top) + dy,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(GetDlgItem(hwndDlg, IDC_APPSPACE), NULL, RcSpace.left, RcSpace.top + dy,
                         (RcSpace.right - RcSpace.left) + dx, RcSpace.bottom - RcSpace.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            if (hNote)
            {
                SetWindowPos(hNote, NULL, RcNote.left, RcNote.top + dy,
                             (RcNote.right - RcNote.left) + dx, RcNote.bottom - RcNote.top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                RedrawWindow(hNote, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
            }
            SetWindowPos(GetDlgItem(hwndDlg, IDC_APPSHISTORY), NULL, RcHist.left + dx, RcHist.top + dy,
                         RcHist.right - RcHist.left, RcHist.bottom - RcHist.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            RedrawWindow(GetDlgItem(hwndDlg, IDC_APPSPACE), NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
            Width = (RcList.right - RcList.left) + dx - GetSystemMetrics(SM_CXVSCROLL);
            if (Width > 40)
            {
                Col0 = Width * 2 / 3;
                ListView_SetColumnWidth(hList, 0, Col0);
                ListView_SetColumnWidth(hList, 1, Width - Col0);
            }
            InvalidateRect(hList, NULL, FALSE);
            return TRUE;
        }

        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_APPSHISTORY && HIWORD(wParam) == BN_CLICKED)
            {
                SetupFrameGoTo(hwndDlg, COMPONENT_PAGE_HISTORY);
                return TRUE;
            }
            break;

        case WM_NOTIFY:
            if (((LPNMHDR)lParam)->idFrom == IDC_APPLIST && ((LPNMHDR)lParam)->code == LVN_ITEMCHANGED)
                ShowAppSpace(hwndDlg);
            break;

        case SPN_SETACTIVE:
            ApplyAppLanguage(hList, ((PSETUPDATA)GetWindowLongPtrW(hwndDlg, DWLP_USER))->DefaultLanguage);
            ShowAppSpace(hwndDlg);
            SetFocus(hList);
            return TRUE;

        case SPN_WIZNEXT:
        {
            INT iItem, Items = ListView_GetItemCount(hList);
            ULONG SpaceMb = GetSelectedSpace(hList);
            ULONGLONG FreeMb;
            WCHAR Text[512];
            LVITEMW Item;

            if (GetSystemDriveSpace(NULL, &FreeMb) && SpaceMb > FreeMb)
            {
                LoadPrintfW(Text, ARRAYSIZE(Text), IDS_OOBE_APPS_NOSPACE_TEXT, SpaceMb, FreeMb);
                SetupMessage(GetParent(hwndDlg), TD_WARNING_ICON, TDCBF_OK_BUTTON, IDOK,
                             MAKEINTRESOURCEW(IDS_OOBE_APPS_NOSPACE), Text);
                SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, -1);
                return TRUE;
            }

            for (iItem = 0; iItem < Items; iItem++)
            {
                ZeroMemory(&Item, sizeof(Item));
                Item.mask = LVIF_PARAM;
                Item.iItem = iItem;
                if (!ListView_GetItem(hList, &Item))
                    continue;
                if ((ULONG)Item.lParam < OobeAppCount)
                    OobeApps[Item.lParam].Selected = ListView_GetCheckState(hList, iItem);
            }
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, 0);
            return TRUE;
        }
    }

    return FALSE;
}

typedef struct _COMPONENT_HISTORY_ENTRY
{
    WCHAR Key[160];
    WCHAR Installed[32];
    WCHAR Name[128];
    WCHAR Url[512];
    DWORD Result;
} COMPONENT_HISTORY_ENTRY, *PCOMPONENT_HISTORY_ENTRY;

static int __cdecl
CompareHistoryDesc(
    _In_ const void* Left,
    _In_ const void* Right)
{
    const COMPONENT_HISTORY_ENTRY* A = (const COMPONENT_HISTORY_ENTRY*)Left;
    const COMPONENT_HISTORY_ENTRY* B = (const COMPONENT_HISTORY_ENTRY*)Right;

    return _wcsicmp(B->Key, A->Key);
}

static VOID
FillHistoryList(
    _In_ HWND hList)
{
    HKEY hRoot, hSub;
    PCOMPONENT_HISTORY_ENTRY Entries = NULL, NewEntries;
    ULONG Count = 0, Index;
    WCHAR KeyName[160], Text[128], Msg[128], Code[16], ResultText[160];
    DWORD NameLen, Type, Size;
    LVITEMW Item;

    ListView_DeleteAllItems(hList);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, COMPONENTS_HISTORY_KEY, 0, KEY_READ, &hRoot) != ERROR_SUCCESS)
        return;

    for (Index = 0;; Index++)
    {
        PCOMPONENT_HISTORY_ENTRY Entry;

        NameLen = ARRAYSIZE(KeyName);
        if (RegEnumKeyExW(hRoot, Index, KeyName, &NameLen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(hRoot, KeyName, 0, KEY_READ, &hSub) != ERROR_SUCCESS)
            continue;

        NewEntries = Entries ? HeapReAlloc(ProcessHeap, HEAP_ZERO_MEMORY, Entries, (Count + 1) * sizeof(*Entries))
                             : HeapAlloc(ProcessHeap, HEAP_ZERO_MEMORY, sizeof(*Entries));
        if (!NewEntries)
        {
            RegCloseKey(hSub);
            break;
        }
        Entries = NewEntries;
        Entry = &Entries[Count++];
        StringCchCopyW(Entry->Key, ARRAYSIZE(Entry->Key), KeyName);
        ReadRegString(hSub, L"Installed", Entry->Installed, ARRAYSIZE(Entry->Installed));
        if (!ReadRegString(hSub, L"Name", Entry->Name, ARRAYSIZE(Entry->Name)))
            ReadRegString(hSub, L"Component", Entry->Name, ARRAYSIZE(Entry->Name));
        ReadRegString(hSub, L"Url", Entry->Url, ARRAYSIZE(Entry->Url));
        Size = sizeof(Entry->Result);
        Type = 0;
        if (RegQueryValueExW(hSub, L"Result", NULL, &Type, (LPBYTE)&Entry->Result, &Size) != ERROR_SUCCESS ||
            Type != REG_DWORD)
        {
            Entry->Result = ERROR_SUCCESS;
        }
        RegCloseKey(hSub);
    }
    RegCloseKey(hRoot);

    if (Count > 1)
        qsort(Entries, Count, sizeof(*Entries), CompareHistoryDesc);

    for (Index = 0; Index < Count; Index++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_TEXT;
        Item.iItem = (INT)Index;
        Item.pszText = Entries[Index].Installed;
        Item.iItem = ListView_InsertItem(hList, &Item);
        ListView_SetItemText(hList, Item.iItem, 1, Entries[Index].Name);
        ListView_SetItemText(hList, Item.iItem, 2,
                             (PWSTR)GetUrlHost(Entries[Index].Url, Text, ARRAYSIZE(Text)));
        if (Entries[Index].Result == ERROR_SUCCESS)
        {
            LoadStringW(GetModuleHandleW(NULL), IDS_APPS_RESULT_OK, ResultText, ARRAYSIZE(ResultText));
        }
        else
        {
            OobeResultText(Entries[Index].Result, Msg, ARRAYSIZE(Msg), Code, ARRAYSIZE(Code));
            LoadPrintfW(ResultText, ARRAYSIZE(ResultText), IDS_APPS_RESULT_FAILED, Code);
        }
        ListView_SetItemText(hList, Item.iItem, 3, ResultText);
    }

    if (Entries)
        HeapFree(ProcessHeap, 0, Entries);
}

INT_PTR
CALLBACK
AppsHistoryPageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    static const INT Pct[4] = { 24, 34, 22, 20 };
    HWND hList = GetDlgItem(hwndDlg, IDC_APPSHISTORY_LIST);
    INT_PTR Brush;

    Brush = SetupFrameHandleCtlColor(uMsg, wParam);
    if (Brush)
        return Brush;

    switch (uMsg)
    {
        case WM_INITDIALOG:
        {
            static const UINT Cols[4] = {
                IDS_APPS_COL_DATE, IDS_APPS_COL_NAME, IDS_APPS_COL_SOURCE, IDS_APPS_COL_RESULT
            };
            LVCOLUMNW Column;
            WCHAR Text[64];
            RECT rc;
            INT Width, Used = 0, i;

            ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            SetupFrameApplyListTheme(hList);
            GetClientRect(hList, &rc);
            Width = (rc.right - rc.left) - GetSystemMetrics(SM_CXVSCROLL);
            for (i = 0; i < 4; i++)
            {
                ZeroMemory(&Column, sizeof(Column));
                Column.mask = LVCF_TEXT | LVCF_WIDTH;
                LoadStringW(GetModuleHandleW(NULL), Cols[i], Text, ARRAYSIZE(Text));
                Column.pszText = Text;
                Column.cx = (i == 3) ? (Width - Used) : (Width * Pct[i] / 100);
                Used += Column.cx;
                ListView_InsertColumn(hList, i, &Column);
            }
            return FALSE;
        }

        case WM_SIZE:
        {
            INT cx = LOWORD(lParam), cy = HIWORD(lParam);
            INT Width, Used = 0, i;

            if (cx > 0 && cy > 4)
            {
                SetWindowPos(hList, NULL, 0, 0, cx, cy - 4, SWP_NOZORDER | SWP_NOACTIVATE);
                Width = cx - GetSystemMetrics(SM_CXVSCROLL);
                if (Width > 40)
                {
                    for (i = 0; i < 4; i++)
                    {
                        INT ColW = (i == 3) ? (Width - Used) : (Width * Pct[i] / 100);
                        Used += ColW;
                        ListView_SetColumnWidth(hList, i, ColW);
                    }
                }
                InvalidateRect(hList, NULL, FALSE);
            }
            return TRUE;
        }

        case SPN_SETACTIVE:
            SetupFrameShowButtons(hwndDlg, TRUE, TRUE, TRUE);
            SetupFrameSetButtons(hwndDlg, TRUE, FALSE);
            SetupFrameSetButtonText(hwndDlg, IDCANCEL, IDS_CLOSEBTN);
            FillHistoryList(hList);
            SetFocus(hList);
            return TRUE;

        case SPN_WIZBACK:
            SetupFrameGoTo(hwndDlg, COMPONENT_PAGE_APPS);
            return TRUE;
    }

    return FALSE;
}

static BOOL
IsInternetConnected(VOID)
{
    INetworkListManager* Manager;
    NLM_CONNECTIVITY Connectivity;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_NetworkListManager, NULL, CLSCTX_INPROC_SERVER,
                          &IID_INetworkListManager, (PVOID*)&Manager);
    if (FAILED(hr))
    {
        DPRINT1("Network List Manager is not available, hr 0x%08lx\n", hr);
        return TRUE;
    }

    hr = INetworkListManager_GetConnectivity(Manager, &Connectivity);
    INetworkListManager_Release(Manager);
    if (FAILED(hr))
        return TRUE;

    return (Connectivity & (NLM_CONNECTIVITY_IPV4_INTERNET | NLM_CONNECTIVITY_IPV6_INTERNET)) != 0;
}

BOOL
WaitForInternet(VOID)
{
    static BOOL GaveUp;
    DWORD Start;

    if (IsInternetConnected())
    {
        GaveUp = FALSE;
        return TRUE;
    }
    if (GaveUp)
        return FALSE;

    Start = GetTickCount();
    while (GetTickCount() - Start < INTERNET_WAIT_LIMIT)
    {
        Sleep(INTERNET_WAIT_POLL);
        if (IsInternetConnected())
        {
            DPRINT1("Internet connection came up after %lu ms\n", GetTickCount() - Start);
            return TRUE;
        }
    }

    /* A machine with no network waits once, not once per component. */
    GaveUp = TRUE;
    return FALSE;
}

static HRESULT
GetJobError(
    _In_ IBackgroundCopyJob* Job,
    _In_ HRESULT hrDefault)
{
    IBackgroundCopyError* Error;
    BG_ERROR_CONTEXT ErrorContext;
    HRESULT hrJob = hrDefault;

    if (SUCCEEDED(IBackgroundCopyJob_GetError(Job, &Error)))
    {
        IBackgroundCopyError_GetError(Error, &ErrorContext, &hrJob);
        IBackgroundCopyError_Release(Error);
    }
    return hrJob;
}

static HRESULT
DownloadFile(
    _In_ POOBE_APP App,
    _In_ PCWSTR LocalPath,
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index)
{
    IBackgroundCopyManager* Manager = NULL;
    IBackgroundCopyJob* Job = NULL;
    BG_JOB_PROGRESS JobProgress;
    BG_JOB_STATE State;
    BG_JOB_STATE LastState = BG_JOB_STATE_QUEUED;
    UINT64 LastBytes = 0;
    DWORD LastChange = GetTickCount();
    HRESULT hr, hrJob = E_FAIL;
    GUID JobId;

    hr = CoCreateInstance(&CLSID_BackgroundCopyManager, NULL, CLSCTX_LOCAL_SERVER,
                          &IID_IBackgroundCopyManager, (PVOID*)&Manager);
    if (FAILED(hr))
    {
        DPRINT1("BITS is not available, hr 0x%08lx\n", hr);
        return hr;
    }

    hr = IBackgroundCopyManager_CreateJob(Manager, App->Name, BG_JOB_TYPE_DOWNLOAD, &JobId, &Job);
    if (SUCCEEDED(hr))
        hr = IBackgroundCopyJob_AddFile(Job, App->Url, LocalPath);
    if (SUCCEEDED(hr))
        hr = IBackgroundCopyJob_SetMinimumRetryDelay(Job, APP_RETRY_DELAY);
    if (SUCCEEDED(hr))
        hr = IBackgroundCopyJob_SetNoProgressTimeout(Job, APP_NO_PROGRESS_TIMEOUT / 1000);
    if (SUCCEEDED(hr))
        hr = IBackgroundCopyJob_Resume(Job);
    if (FAILED(hr))
        goto Quit;

    for (;;)
    {
        if (PkgqIsCancelled(Queue))
        {
            hrJob = HRESULT_FROM_WIN32(ERROR_CANCELLED);
            IBackgroundCopyJob_Cancel(Job);
            break;
        }

        hr = IBackgroundCopyJob_GetState(Job, &State);
        if (FAILED(hr))
        {
            hrJob = hr;
            break;
        }

        if (SUCCEEDED(IBackgroundCopyJob_GetProgress(Job, &JobProgress)))
        {
            if (JobProgress.BytesTotal != BG_SIZE_UNKNOWN && JobProgress.BytesTotal != 0)
            {
                PkgqReportProgress(Queue, Index,
                                   (ULONG)(min(JobProgress.BytesTransferred, JobProgress.BytesTotal) * 100 /
                                           JobProgress.BytesTotal));
            }
            if (JobProgress.BytesTransferred != LastBytes)
            {
                LastBytes = JobProgress.BytesTransferred;
                LastChange = GetTickCount();
            }
        }

        if (State != LastState)
        {
            LastState = State;
            LastChange = GetTickCount();
        }

        if (IsOobeAppsCancelled())
        {
            hrJob = HRESULT_FROM_WIN32(ERROR_CANCELLED);
            IBackgroundCopyJob_Cancel(Job);
            break;
        }

        if (State == BG_JOB_STATE_TRANSFERRED)
        {
            hr = IBackgroundCopyJob_Complete(Job);
            hrJob = hr;
            break;
        }

        if (State == BG_JOB_STATE_ERROR)
        {
            hrJob = GetJobError(Job, E_FAIL);
            IBackgroundCopyJob_Cancel(Job);
            break;
        }

        if (State == BG_JOB_STATE_CANCELLED ||
            (State != BG_JOB_STATE_TRANSIENT_ERROR &&
             GetTickCount() - LastChange > APP_NO_PROGRESS_TIMEOUT))
        {
            hrJob = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            if (State != BG_JOB_STATE_CANCELLED)
                IBackgroundCopyJob_Cancel(Job);
            break;
        }

        Sleep(APP_POLL_INTERVAL);
    }
    hr = hrJob;

Quit:
    if (Job)
        IBackgroundCopyJob_Release(Job);
    IBackgroundCopyManager_Release(Manager);
    return hr;
}

static BOOL
FileHashMatches(
    _In_ PCWSTR Path,
    _In_ PCWSTR Expected)
{
    BCRYPT_ALG_HANDLE hAlgorithm = NULL;
    BCRYPT_HASH_HANDLE hHash = NULL;
    BYTE Hash[32];
    WCHAR Text[ARRAYSIZE(Hash) * 2 + 1];
    PBYTE Buffer;
    HANDLE hFile;
    DWORD Read, Index;
    BOOL Match = FALSE;

    hFile = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;

    Buffer = HeapAlloc(ProcessHeap, 0, 0x10000);
    if (!Buffer ||
        !BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlgorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0)) ||
        !BCRYPT_SUCCESS(BCryptCreateHash(hAlgorithm, &hHash, NULL, 0, NULL, 0, 0)))
    {
        goto Quit;
    }

    while (ReadFile(hFile, Buffer, 0x10000, &Read, NULL) && Read != 0)
    {
        if (!BCRYPT_SUCCESS(BCryptHashData(hHash, Buffer, Read, 0)))
            goto Quit;
    }

    if (!BCRYPT_SUCCESS(BCryptFinishHash(hHash, Hash, sizeof(Hash), 0)))
        goto Quit;

    for (Index = 0; Index < ARRAYSIZE(Hash); Index++)
        StringCchPrintfW(&Text[Index * 2], 3, L"%02x", Hash[Index]);
    Match = (_wcsicmp(Text, Expected) == 0);
    if (!Match)
        DPRINT1("%S has SHA-256 %S, expected %S\n", Path, Text, Expected);

Quit:
    if (hHash)
        BCryptDestroyHash(hHash);
    if (hAlgorithm)
        BCryptCloseAlgorithmProvider(hAlgorithm, 0);
    if (Buffer)
        HeapFree(ProcessHeap, 0, Buffer);
    CloseHandle(hFile);
    return Match;
}

static BOOL
FileSignedBy(
    _In_ PCWSTR Path,
    _In_ PCWSTR Signer)
{
    GUID Action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO FileInfo;
    WINTRUST_DATA Data;
    CRYPT_PROVIDER_DATA* Provider;
    CRYPT_PROVIDER_SGNR* ProviderSigner;
    CRYPT_PROVIDER_CERT* ProviderCert;
    WCHAR Organization[256];
    LONG Status;
    BOOL Match = FALSE;

    ZeroMemory(&FileInfo, sizeof(FileInfo));
    FileInfo.cbStruct = sizeof(FileInfo);
    FileInfo.pcwszFilePath = Path;

    ZeroMemory(&Data, sizeof(Data));
    Data.cbStruct = sizeof(Data);
    Data.dwUIChoice = WTD_UI_NONE;
    Data.fdwRevocationChecks = WTD_REVOKE_NONE;
    Data.dwUnionChoice = WTD_CHOICE_FILE;
    Data.pFile = &FileInfo;
    Data.dwStateAction = WTD_STATEACTION_VERIFY;

    Status = WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    if (Status == ERROR_SUCCESS)
    {
        Provider = WTHelperProvDataFromStateData(Data.hWVTStateData);
        ProviderSigner = Provider ? WTHelperGetProvSignerFromChain(Provider, 0, FALSE, 0) : NULL;
        ProviderCert = ProviderSigner ? WTHelperGetProvCertFromChain(ProviderSigner, 0) : NULL;
        if (ProviderCert &&
            CertGetNameStringW(ProviderCert->pCert, CERT_NAME_ATTR_TYPE, 0, (PVOID)szOID_ORGANIZATION_NAME,
                               Organization, ARRAYSIZE(Organization)) > 1)
        {
            Match = (_wcsicmp(Organization, Signer) == 0);
            if (!Match)
                DPRINT1("%S is signed by %S, expected %S\n", Path, Organization, Signer);
        }
    }
    else
    {
        DPRINT1("WinVerifyTrust(%S) returned 0x%08lx\n", Path, Status);
    }

    Data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(INVALID_HANDLE_VALUE, &Action, &Data);
    return Match;
}

static DWORD
RunProcess(
    _In_ PCWSTR Path,
    _In_ PCWSTR Arguments)
{
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    WCHAR CommandLine[MAX_PATH * 2 + 300];
    DWORD ExitCode;

    if (FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" %s", Path, Arguments)))
        return ERROR_BUFFER_OVERFLOW;

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
        return GetLastError();

    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    if (!GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode))
        ExitCode = GetLastError();
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return ExitCode;
}

static DWORD
InstallMsi(
    _In_ POOBE_APP App,
    _In_ PCWSTR Path)
{
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    return MsiInstallProductW(Path, App->Present ? L"REBOOT=ReallySuppress REINSTALL=ALL REINSTALLMODE=amus"
                                                 : L"REBOOT=ReallySuppress");
}

/* A package with an Extract switch is an executable that carries the MSI to install. */
static DWORD
RunPackage(
    _In_ POOBE_APP App,
    _In_ PCWSTR Path)
{
    WCHAR Arguments[MAX_PATH + 80];
    WCHAR Folder[MAX_PATH];
    WCHAR Package[MAX_PATH];
    DWORD Error;

    if (!App->Extract[0])
        return App->Msi ? InstallMsi(App, Path) : RunProcess(Path, App->Arguments);

    if (FAILED(StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s.d", Path)) ||
        FAILED(StringCchPrintfW(Package, ARRAYSIZE(Package), L"%s\\%s", Folder, App->Package)) ||
        FAILED(StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"%s\"%s\"", App->Extract, Folder)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }
    PkgqCacheDiscardFolder(Folder);
    Error = RunProcess(Path, Arguments);
    if (Error == ERROR_SUCCESS)
        Error = InstallMsi(App, Package);
    else
        DPRINT1("Component %S could not be extracted: %lu\n", App->Name, Error);
    PkgqCacheDiscardFolder(Folder);
    return Error;
}

VOID
OobeResultText(
    _In_ DWORD Result,
    _Out_writes_(cchMessage) PWSTR Message,
    _In_ SIZE_T cchMessage,
    _Out_writes_(cchCode) PWSTR Code,
    _In_ SIZE_T cchCode)
{
    WCHAR Fallback[128];

    Fallback[0] = UNICODE_NULL;
    LoadStringW(GetModuleHandleW(NULL), IDS_OOBE_UNKNOWN_ERROR, Fallback, ARRAYSIZE(Fallback));
    FormatOobeResultText(Result, Fallback, Message, cchMessage, Code, cchCode);
}

static BOOL
OobeAppTrusted(
    _In_ POOBE_APP App,
    _In_ PCWSTR Path)
{
    return App->Sha256[0] ? FileHashMatches(Path, App->Sha256) : FileSignedBy(Path, App->Signer);
}

/* Download stage: room, connection, transfer and the publisher check; the package waits for its install.
 * A package already in the shared download cache is used again once it passes the same check. */
static DWORD
DownloadOobeApp(
    _Inout_ POOBE_APP App,
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index)
{
    WCHAR Path[MAX_PATH];
    ULONGLONG FreeMb;
    HRESULT hr;
    DWORD Error;

    if (GetSystemDriveSpace(NULL, &FreeMb) && App->SpaceMb > FreeMb)
    {
        DPRINT1("Component %S needs %lu MB, drive has %I64u MB free\n", App->Name, App->SpaceMb, FreeMb);
        return App->Result = ERROR_DISK_FULL;
    }
    Error = PkgqCachePath(App->Url, App->File, Path, ARRAYSIZE(Path));
    if (Error)
        return App->Result = Error;
    if (PkgqCacheReady(Path) && OobeAppTrusted(App, Path))
    {
        DPRINT1("Component %S is already downloaded\n", App->Name);
        PkgqReportProgress(Queue, Index, 100);
        return App->Result = ERROR_SUCCESS;
    }
    PkgqCacheDiscard(Path);
    Error = PkgqCachePath(App->Url, App->File, Path, ARRAYSIZE(Path));
    if (Error)
        return App->Result = Error;

    if (!WaitForInternet())
    {
        DPRINT1("No Internet connection, %S is not downloaded\n", App->Name);
        PkgqCacheDiscard(Path);
        return App->Result = ERROR_NETWORK_UNREACHABLE;
    }

    hr = DownloadFile(App, Path, Queue, Index);
    if (FAILED(hr))
    {
        DPRINT1("Download of %S failed, hr 0x%08lx\n", App->Url, hr);
        PkgqCacheDiscard(Path);
        App->Result = (DWORD)hr;
        SaveComponentHistory(App);
        return App->Result;
    }

    if (!OobeAppTrusted(App, Path))
    {
        PkgqCacheDiscard(Path);
        App->Result = (DWORD)TRUST_E_NOSIGNATURE;
        SaveComponentHistory(App);
        return App->Result;
    }
    Error = PkgqCacheCommit(Path);
    if (Error)
        DPRINT1("Component %S stays out of the download cache: %lu\n", App->Name, Error);
    return App->Result = ERROR_SUCCESS;
}

/* Install stage: runs the downloaded package; only an installed package leaves the download cache. */
static DWORD
InstallDownloadedOobeApp(
    _Inout_ POOBE_APP App)
{
    WCHAR Path[MAX_PATH];
    DWORD Error;

    Error = PkgqCachePath(App->Url, App->File, Path, ARRAYSIZE(Path));
    if (Error)
        return App->Result = Error;

    DWORD ExitCode = RunPackage(App, Path);

    App->Result = ConfirmOobeInstall(App, ExitCode);
    if (App->Result == ERROR_SUCCESS)
    {
        PkgqCacheDiscard(Path);
        DPRINT1("Component %S installed\n", App->Name);
    }
    else
    {
        WCHAR Message[256], Code[16];
        if (IsOobeInstallSuccess(ExitCode))
            DPRINT1("Component %S returned %lu but %S is not there\n", App->Name, ExitCode,
                    App->Detect[0] ? App->Detect : App->DetectReg);
        OobeResultText(App->Result, Message, ARRAYSIZE(Message), Code, ARRAYSIZE(Code));
        DPRINT1("Component %S was not installed: %S (%S); installer retained at %S\n",
                App->Name, Message, Code, Path);
    }
    SaveComponentHistory(App);
    return App->Result;
}

typedef struct _OOBE_QUEUE_CONTEXT
{
    POOBE_APP Apps;
    PULONG Map;
    HWND Notify;
} OOBE_QUEUE_CONTEXT, *POOBE_QUEUE_CONTEXT;

static DWORD CALLBACK
OobeQueueDownload(
    _In_ PVOID Context,
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index)
{
    POOBE_QUEUE_CONTEXT Oobe = Context;

    return DownloadOobeApp(&Oobe->Apps[Oobe->Map[Index]], Queue, Index);
}

static DWORD CALLBACK
OobeQueueInstall(
    _In_ PVOID Context,
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index)
{
    POOBE_QUEUE_CONTEXT Oobe = Context;

    UNREFERENCED_PARAMETER(Queue);
    return InstallDownloadedOobeApp(&Oobe->Apps[Oobe->Map[Index]]);
}

static VOID CALLBACK
OobeQueueChanged(
    _In_ PVOID Context,
    _In_ ULONG Index,
    _In_ PKGQ_STATE State,
    _In_ ULONG Percent,
    _In_ DWORD Result)
{
    POOBE_QUEUE_CONTEXT Oobe = Context;

    UNREFERENCED_PARAMETER(Result);
    if (Oobe->Notify)
        PostMessageW(Oobe->Notify, PM_COMPONENT_CHANGED, Index, MAKELPARAM(State, Percent > 100 ? 0xFFFF : Percent));
}

DWORD
InstallOobeApps(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ BOOL UnattendedOnly,
    _In_opt_ HWND Notify)
{
    PKGQ_CALLBACKS Callbacks = { 0 };
    OOBE_QUEUE_CONTEXT Context;
    PPKGQ_QUEUE Queue;
    ULONG Index, Chosen = 0;
    DWORD Error;

    PkgqCacheCleanup(PKGQ_CACHE_KEEP_DAYS);
    Context.Apps = Apps;
    Context.Notify = Notify;
    Context.Map = HeapAlloc(ProcessHeap, 0, (Count ? Count : 1) * sizeof(*Context.Map));
    if (!Context.Map)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (Index = 0; Index < Count; Index++)
    {
        if (UnattendedOnly ? Apps[Index].Unattended : Apps[Index].Selected)
            Context.Map[Chosen++] = Index;
    }

    Callbacks.Context = &Context;
    Callbacks.Download = OobeQueueDownload;
    Callbacks.Install = OobeQueueInstall;
    Callbacks.Changed = OobeQueueChanged;
    Queue = PkgqCreate(Chosen, NULL, &Callbacks);
    if (!Queue)
    {
        HeapFree(ProcessHeap, 0, Context.Map);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Error = PkgqRun(Queue);
    for (Index = 0; Index < Chosen; Index++)
    {
        if (PkgqGetState(Queue, Index) == PkgqCancelled)
            Apps[Context.Map[Index]].Result = ERROR_CANCELLED;
    }
    PkgqDestroy(Queue);
    HeapFree(ProcessHeap, 0, Context.Map);
    return Error;
}
