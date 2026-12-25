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
#include <winver.h>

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

POOBE_APP OobeApps;
ULONG OobeAppCount;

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
IsInstalledFileVersion(
    _In_ PCWSTR Path,
    _In_ WORD MinimumMajor)
{
    DWORD Size = GetFileVersionInfoSizeW(Path, NULL);
    PVOID Data, Value;
    UINT Length;
    const VS_FIXEDFILEINFO *Version;
    BOOL Match = FALSE;

    if (!Size)
        return FALSE;
    Data = HeapAlloc(ProcessHeap, 0, Size);
    if (!Data)
        return FALSE;
    if (GetFileVersionInfoW(Path, 0, Size, Data) &&
        VerQueryValueW(Data, L"\\", &Value, &Length) && Length >= sizeof(*Version))
    {
        Version = Value;
        Match = Version->dwSignature == VS_FFI_SIGNATURE &&
                HIWORD(Version->dwFileVersionMS) >= MinimumMajor;
    }
    HeapFree(ProcessHeap, 0, Data);
    return Match;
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
IsOobeAppPresent(
    _In_ HINF hInf,
    _In_ PCWSTR Section)
{
    static const DWORD Views[] = {KEY_WOW64_64KEY, KEY_WOW64_32KEY};
    WCHAR Runtime[16];
    WCHAR Path[MAX_PATH];
    WCHAR Value[64];
    INFCONTEXT Context;
    DWORD Index, Installed, Size, Type;
    INT MinimumMajor;
    HKEY Key;
    LSTATUS Status;

    if (GetInfString(hInf, Section, L"DetectVCRuntime", Runtime, ARRAYSIZE(Runtime)))
    {
        if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path),
                                   L"SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\%s", Runtime)))
        {
            DPRINT1("Invalid VC runtime detector in %S\n", Section);
            return FALSE;
        }
        for (Index = 0; Index < ARRAYSIZE(Views); ++Index)
        {
            Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0,
                                   KEY_QUERY_VALUE | Views[Index], &Key);
            if (Status == ERROR_SUCCESS)
            {
                Size = sizeof(Installed);
                Status = RegQueryValueExW(Key, L"Installed", NULL, &Type, (PBYTE)&Installed, &Size);
                RegCloseKey(Key);
                if (Status == ERROR_SUCCESS)
                {
                    if (Type != REG_DWORD || Size != sizeof(Installed))
                        DPRINT1("Invalid VC runtime Installed value in %S\n", Path);
                    else if (Installed == 1)
                        return TRUE;
                }
            }
            if (Status != ERROR_SUCCESS && Status != ERROR_FILE_NOT_FOUND && Status != ERROR_PATH_NOT_FOUND)
            {
                DPRINT1("Cannot query VC runtime %S in view 0x%lx: %ld\n", Runtime, Views[Index], Status);
            }
        }
        return FALSE;
    }

    if (SetupFindFirstLineW(hInf, Section, L"Detect", &Context))
    {
        for (Index = 1; SetupGetStringFieldW(&Context, Index, Path, ARRAYSIZE(Path), NULL) &&
                        GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES; ++Index);
        if (Index > SetupGetFieldCount(&Context) && Index > 1)
        {
            if (!SetupFindFirstLineW(hInf, Section, L"DetectFileVersion", &Context))
                return TRUE;
            return SetupGetStringFieldW(&Context, 1, Path, ARRAYSIZE(Path), NULL) &&
                   SetupGetIntField(&Context, 2, &MinimumMajor) &&
                   MinimumMajor > 0 && MinimumMajor <= MAXWORD &&
                   IsInstalledFileVersion(Path, (WORD)MinimumMajor);
        }
    }

    if (!SetupFindFirstLineW(hInf, Section, L"DetectRegistry", &Context) ||
        !SetupGetStringFieldW(&Context, 1, Path, ARRAYSIZE(Path), NULL) ||
        !SetupGetStringFieldW(&Context, 2, Value, ARRAYSIZE(Value), NULL))
    {
        return FALSE;
    }

    Size = sizeof(Installed);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Path, Value, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY,
                     NULL, &Installed, &Size) == ERROR_SUCCESS && Installed)
    {
        return TRUE;
    }
    Size = sizeof(Installed);
    return RegGetValueW(HKEY_LOCAL_MACHINE, Path, Value, RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6432KEY,
                        NULL, &Installed, &Size) == ERROR_SUCCESS && Installed;
}

static BOOL
IsOobeAppPreselected(
    _In_ HINF hInf,
    _In_ PCWSTR Section)
{
    WCHAR Value[8];

    return !GetInfString(hInf, Section, L"Preselected", Value, ARRAYSIZE(Value)) || _wcsicmp(Value, L"no") != 0;
}

static VOID
LoadRemovedProducts(
    _In_ HINF hInf,
    _Inout_ POOBE_APP App)
{
    INFCONTEXT Context;
    DWORD Field, Fields;

    ASSERT(App->RemoveCount == 0);
    if (!SetupFindFirstLineW(hInf, App->Section, L"Removes", &Context))
        return;
    Fields = SetupGetFieldCount(&Context);
    ASSERT(Fields <= ARRAYSIZE(App->Removes));
    for (Field = 1; Field <= Fields && App->RemoveCount < ARRAYSIZE(App->Removes); Field++)
    {
        if (SetupGetStringFieldW(&Context, Field, App->Removes[App->RemoveCount], ARRAYSIZE(App->Removes[0]), NULL))
            App->RemoveCount++;
    }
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
    WCHAR SoftwareGraphics[8];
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
            ZeroMemory(App, sizeof(*App));

            if (FAILED(StringCchCopyW(App->Section, ARRAYSIZE(App->Section), AppSection)) ||
                !GetInfString(hInf, AppSection, L"Name", App->Name, ARRAYSIZE(App->Name)) ||
                !GetInfString(hInf, AppSection, L"Url", App->Url, ARRAYSIZE(App->Url)) ||
                !GetInfString(hInf, AppSection, L"File", App->File, ARRAYSIZE(App->File)) ||
                !GetInfString(hInf, AppSection, L"Type", Type, ARRAYSIZE(Type)))
            {
                DPRINT1("Component %S in %S is incomplete\n", AppSection, Path);
                continue;
            }
            GetInfString(hInf, AppSection, L"Arguments", App->Arguments, ARRAYSIZE(App->Arguments));
            if (GetInfString(hInf, AppSection, L"Requires", App->Requires, ARRAYSIZE(App->Requires)) &&
                IsOobeAppPresent(hInf, App->Requires))
            {
                App->Requires[0] = UNICODE_NULL;
            }
            GetInfString(hInf, AppSection, L"Extract", App->Extract, ARRAYSIZE(App->Extract));
            GetInfString(hInf, AppSection, L"Package", App->Package, ARRAYSIZE(App->Package));
            GetInfString(hInf, AppSection, L"WindowsLicense", App->WindowsLicense, ARRAYSIZE(App->WindowsLicense));
            GetInfString(hInf, AppSection, L"Terms", App->Terms, ARRAYSIZE(App->Terms));
            GetInfString(hInf, AppSection, L"Contracts", App->Contracts, ARRAYSIZE(App->Contracts));
            GetInfString(hInf, AppSection, L"Signer", App->Signer, ARRAYSIZE(App->Signer));
            GetInfString(hInf, AppSection, L"Sha256", App->Sha256, ARRAYSIZE(App->Sha256));
            if (GetInfString(hInf, AppSection, L"Space", Space, ARRAYSIZE(Space)))
                App->SpaceMb = wcstoul(Space, NULL, 10);
            if (GetInfString(hInf, AppSection, L"Unattended", Unattended, ARRAYSIZE(Unattended)))
                App->Unattended = (_wcsicmp(Unattended, L"yes") == 0);
            if (GetInfString(hInf, AppSection, L"SoftwareGraphics", SoftwareGraphics, ARRAYSIZE(SoftwareGraphics)))
                App->SoftwareGraphics = (_wcsicmp(SoftwareGraphics, L"yes") == 0);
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
            if (GetInfString(hInf, AppSection, L"ReplacedBy", App->ReplacedBy, ARRAYSIZE(App->ReplacedBy)) &&
                IsOobeAppPresent(hInf, App->ReplacedBy))
            {
                DPRINT("Component %S is replaced by the installed %S\n", App->Name, App->ReplacedBy);
                continue;
            }
            LoadRemovedProducts(hInf, App);
            App->Present = IsOobeAppPresent(hInf, AppSection);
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
            if (App->WindowsLicense[0] && !App->Extract[0])
            {
                DPRINT1("Component %S has license terms but no package to read them from\n", AppSection);
                continue;
            }
            App->Selected = !App->Present && IsOobeAppPreselected(hInf, AppSection);
            App->Result = ERROR_SUCCESS;
            Count++;
        } while (SetupFindNextLine(&Context, &Context));
    }

    SetupCloseInfFile(hInf);
    *Apps = Items;
    Count = DropOobeAppsWithoutRequirement(Items, Count);
    SelectOobeAppRequirements(Items, Count);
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

    ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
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

static VOID
ShowSelectedApps(
    _In_ HWND hList)
{
    INT iItem, Items = ListView_GetItemCount(hList);
    LVITEMW Item;

    for (iItem = 0; iItem < Items; iItem++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_PARAM;
        Item.iItem = iItem;
        if (ListView_GetItem(hList, &Item) && (ULONG)Item.lParam < OobeAppCount)
            ListView_SetCheckState(hList, iItem, OobeApps[Item.lParam].Selected);
    }
}

static VOID
ClearRivalApps(
    _In_ HWND hList,
    _In_ ULONG Chosen)
{
    INT iItem, Items = ListView_GetItemCount(hList);
    LVITEMW Item;

    if (Chosen >= OobeAppCount)
        return;
    for (iItem = 0; iItem < Items; iItem++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_PARAM;
        Item.iItem = iItem;
        if (ListView_GetItem(hList, &Item) && (ULONG)Item.lParam < OobeAppCount && (ULONG)Item.lParam != Chosen &&
            AreOobeAppsRivals(&OobeApps[Chosen], &OobeApps[Item.lParam]) && ListView_GetCheckState(hList, iItem))
        {
            ListView_SetCheckState(hList, iItem, FALSE);
        }
    }
}

static INT
FindAppItem(
    _In_ HWND hList,
    _In_ const OOBE_APP* App)
{
    INT iItem, Items = ListView_GetItemCount(hList);
    LVITEMW Item;

    for (iItem = 0; iItem < Items; iItem++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_PARAM;
        Item.iItem = iItem;
        if (ListView_GetItem(hList, &Item) && (ULONG)Item.lParam < OobeAppCount && &OobeApps[Item.lParam] == App)
            return iItem;
    }
    return -1;
}

static VOID
CheckRequiredApp(
    _In_ HWND hList,
    _In_ ULONG Chosen)
{
    POOBE_APP Required;
    INT iItem;

    if (Chosen >= OobeAppCount)
        return;
    Required = FindOobeAppRequirement(OobeApps, OobeAppCount, &OobeApps[Chosen]);
    if (!Required || Required->Present)
        return;
    iItem = FindAppItem(hList, Required);
    if (iItem >= 0 && !ListView_GetCheckState(hList, iItem))
        ListView_SetCheckState(hList, iItem, TRUE);
}

static VOID
ClearDependentApps(
    _In_ HWND hList,
    _In_ ULONG Cleared)
{
    INT iItem, Items = ListView_GetItemCount(hList);
    LVITEMW Item;

    if (Cleared >= OobeAppCount || OobeApps[Cleared].Present)
        return;
    for (iItem = 0; iItem < Items; iItem++)
    {
        ZeroMemory(&Item, sizeof(Item));
        Item.mask = LVIF_PARAM;
        Item.iItem = iItem;
        if (ListView_GetItem(hList, &Item) && (ULONG)Item.lParam < OobeAppCount &&
            FindOobeAppRequirement(OobeApps, OobeAppCount, &OobeApps[Item.lParam]) == &OobeApps[Cleared] &&
            ListView_GetCheckState(hList, iItem))
        {
            ListView_SetCheckState(hList, iItem, FALSE);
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
    HWND hList = GetDlgItem(hwndDlg, IDC_APPLIST);

    switch (uMsg)
    {
        case WM_INITDIALOG:
        {
            SetWindowLongPtrW(hwndDlg, DWLP_USER, lParam);
            FillAppList(hList);
            ShowAppSpace(hwndDlg);
            return FALSE;
        }

        case SPN_QUERYSKIP:
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, OobeAppCount == 0);
            return TRUE;

        case WM_NOTIFY:
            if (((LPNMHDR)lParam)->idFrom == IDC_APPLIST && ((LPNMHDR)lParam)->code == LVN_ITEMCHANGED)
            {
                LPNMLISTVIEW Change = (LPNMLISTVIEW)lParam;

                if ((Change->uChanged & LVIF_STATE) &&
                    (Change->uNewState & LVIS_STATEIMAGEMASK) == INDEXTOSTATEIMAGEMASK(2))
                {
                    ClearRivalApps(hList, (ULONG)Change->lParam);
                    CheckRequiredApp(hList, (ULONG)Change->lParam);
                }
                else if ((Change->uChanged & LVIF_STATE) &&
                         (Change->uNewState & LVIS_STATEIMAGEMASK) == INDEXTOSTATEIMAGEMASK(1) &&
                         (Change->uOldState & LVIS_STATEIMAGEMASK) == INDEXTOSTATEIMAGEMASK(2))
                {
                    ClearDependentApps(hList, (ULONG)Change->lParam);
                }
                ShowAppSpace(hwndDlg);
            }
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
            SelectOobeAppRequirements(OobeApps, OobeAppCount);
            if (IsSoftwareGraphicsCleared(OobeApps, OobeAppCount) &&
                SetupMessage(GetParent(hwndDlg), TD_WARNING_ICON, TDCBF_YES_BUTTON | TDCBF_NO_BUTTON, IDNO,
                             MAKEINTRESOURCEW(IDS_OOBE_NO_SOFTGPU), MAKEINTRESOURCEW(IDS_OOBE_NO_SOFTGPU_TEXT)) != IDYES)
            {
                SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, -1);
                return TRUE;
            }
            if (!AskOobeAppTerms(GetParent(hwndDlg), OobeApps, OobeAppCount))
            {
                ShowSelectedApps(hList);
                SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, -1);
                return TRUE;
            }
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, 0);
            return TRUE;
        }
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

DWORD
OobeNormalizeInstallResult(
    _Inout_ POOBE_APP App,
    _In_ DWORD Code)
{
    if (Code == ERROR_SUCCESS_REBOOT_REQUIRED)
        App->RestartRequired = TRUE;

    if (Code == ERROR_SUCCESS_REBOOT_REQUIRED ||
        Code == ERROR_SUCCESS_REBOOT_INITIATED ||
        Code == ERROR_PRODUCT_VERSION)
        return ERROR_SUCCESS;
    return Code;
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
    WCHAR Properties[ARRAYSIZE(App->Arguments) + 64];

    if (FAILED(StringCchPrintfW(Properties, ARRAYSIZE(Properties), App->Arguments[0] ? L"%s %s" : L"%s",
                                App->Present ? L"REBOOT=ReallySuppress REINSTALL=ALL REINSTALLMODE=amus"
                                             : L"REBOOT=ReallySuppress",
                                App->Arguments)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    return MsiInstallProductW(Path, Properties);
}

/* Windows Installer keeps both packages registered otherwise, and the runtime's own files would mix. */
static DWORD
RemoveReplacedProducts(
    _Inout_ POOBE_APP App)
{
    WCHAR Product[39];
    ULONG Index;
    DWORD Error;

    ASSERT(App->RemoveCount <= ARRAYSIZE(App->Removes));
    for (Index = 0; Index < App->RemoveCount; Index++)
    {
        if (MsiEnumRelatedProductsW(App->Removes[Index], 0, 0, Product) != ERROR_SUCCESS)
            continue;
        MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
        Error = MsiConfigureProductExW(Product, INSTALLLEVEL_DEFAULT, INSTALLSTATE_ABSENT, L"REBOOT=ReallySuppress");
        DPRINT1("Product %S, which %S replaces, was removed with result %lu\n", Product, App->Name, Error);
        Error = OobeNormalizeInstallResult(App, Error);
        if (Error != ERROR_SUCCESS)
            return Error;
        App->ProductsRemoved = TRUE;
    }
    return ERROR_SUCCESS;
}

/* The page shows the terms on its own thread; without a page nobody can accept them. */
static BOOL
IsLicenseAccepted(
    _In_ POOBE_APP App,
    _In_ PCWSTR Folder,
    _In_opt_ HWND Notify)
{
    OOBE_LICENSE License;

    if (!App->WindowsLicense[0])
        return TRUE;
    License.Name = App->Name;
    License.Folder = Folder;
    License.File = App->WindowsLicense;
    License.IntroText = IDS_LICENSE_INTRO;
    License.ConfirmText = IDS_LICENSE_CONFIRM;
    License.Accepted = FALSE;
    if (Notify)
        SendMessageW(Notify, PM_COMPONENT_LICENSE, 0, (LPARAM)&License);
    return License.Accepted;
}

/* A package with an Extract switch is an executable that carries the MSI to install. */
static DWORD
RunPackage(
    _In_ POOBE_APP App,
    _In_ PCWSTR Path,
    _In_opt_ HWND Notify)
{
    WCHAR Arguments[MAX_PATH + 80];
    WCHAR Folder[MAX_PATH];
    WCHAR Package[MAX_PATH];
    DWORD Error;

    ASSERT(!App->WindowsLicense[0] || App->Extract[0]);
    ASSERT(!App->Terms[0] || App->TermsAccepted);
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
    if (Error != ERROR_SUCCESS)
        DPRINT1("Component %S could not be extracted: %lu\n", App->Name, Error);
    else if (!IsLicenseAccepted(App, Folder, Notify))
        Error = ERROR_INSTALL_USEREXIT;
    else
        Error = RemoveReplacedProducts(App);
    if (Error == ERROR_SUCCESS)
        Error = InstallMsi(App, Package);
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
    SIZE_T Length;

    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK,
                        NULL, Result, 0, Message, (DWORD)cchMessage, NULL) &&
        !FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK,
                        GetModuleHandleW(L"ntdll.dll"), Result, 0, Message, (DWORD)cchMessage, NULL) &&
        !LoadStringW(GetModuleHandleW(NULL), IDS_OOBE_UNKNOWN_ERROR, Message, (INT)cchMessage))
        Message[0] = UNICODE_NULL;
    Length = wcslen(Message);
    while (Length && (Message[Length - 1] == L' ' || Message[Length - 1] == L'\r' || Message[Length - 1] == L'\n'))
        Message[--Length] = UNICODE_NULL;
    if (Result & 0x80000000)
        StringCchPrintfW(Code, cchCode, L"0x%08lx", Result);
    else
        StringCchPrintfW(Code, cchCode, L"%lu", Result);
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

    if (App->Terms[0] && !App->TermsAccepted)
    {
        DPRINT1("Component %S is not downloaded, its terms were not accepted\n", App->Name);
        return App->Result = ERROR_INSTALL_USEREXIT;
    }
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
        return App->Result = (DWORD)hr;
    }

    if (!OobeAppTrusted(App, Path))
    {
        PkgqCacheDiscard(Path);
        return App->Result = (DWORD)TRUST_E_NOSIGNATURE;
    }
    Error = PkgqCacheCommit(Path);
    if (Error)
        DPRINT1("Component %S stays out of the download cache: %lu\n", App->Name, Error);
    return App->Result = ERROR_SUCCESS;
}

/* Install stage: runs the downloaded package; only an installed package leaves the download cache. */
static DWORD
InstallDownloadedOobeApp(
    _Inout_ POOBE_APP App,
    _In_opt_ HWND Notify)
{
    WCHAR Path[MAX_PATH];
    DWORD Error;

    Error = PkgqCachePath(App->Url, App->File, Path, ARRAYSIZE(Path));
    if (Error)
        return App->Result = Error;

    App->Result = OobeNormalizeInstallResult(App, RunPackage(App, Path, Notify));
    if (App->Result == ERROR_SUCCESS && App->Contracts[0])
        App->Result = InstallMonoContracts(App->Contracts);

    if (App->Result == ERROR_SUCCESS)
    {
        PkgqCacheDiscard(Path);
        DPRINT1("Component %S installed\n", App->Name);
    }
    else
    {
        WCHAR Message[256], Code[16];
        OobeResultText(App->Result, Message, ARRAYSIZE(Message), Code, ARRAYSIZE(Code));
        DPRINT1("Component %S was not installed: %S (%S); installer retained at %S\n",
                App->Name, Message, Code, Path);
    }
    return App->Result;
}

typedef struct _OOBE_QUEUE_CONTEXT
{
    POOBE_APP Apps;
    ULONG Count;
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

/* A component that was not installed leaves its row to the one it replaces, so that the user still gets one. */
static DWORD CALLBACK
OobeQueueInstall(
    _In_ PVOID Context,
    _In_ PPKGQ_QUEUE Queue,
    _In_ ULONG Index)
{
    POOBE_QUEUE_CONTEXT Oobe = Context;
    POOBE_APP App = &Oobe->Apps[Oobe->Map[Index]];
    POOBE_APP Substitute;
    DWORD Error;

    if (IsOobeAppRequirementMet(Oobe->Apps, Oobe->Count, App))
    {
        Error = InstallDownloadedOobeApp(App, Oobe->Notify);
    }
    else
    {
        DPRINT1("Component %S is not installed because %S was not\n", App->Name, App->Requires);
        Error = App->Result = ERROR_INSTALL_PREREQUISITE_FAILED;
    }
    if (Error == ERROR_SUCCESS)
        return ERROR_SUCCESS;
    Substitute = FindOobeAppSubstitute(Oobe->Apps, Oobe->Count, App);
    if (!Substitute)
        return Error;

    ASSERT(Substitute != App);
    Substitute->Present = FALSE;
    DPRINT1("Component %S is installed instead of %S\n", Substitute->Name, App->Name);
    App->Substitute = Substitute;
    if (Oobe->Notify)
        PostMessageW(Oobe->Notify, PM_COMPONENT_RENAMED, Index, (LPARAM)Substitute->Name);
    Error = DownloadOobeApp(Substitute, Queue, Index);
    if (Error != ERROR_SUCCESS)
        return Error;
    OobeQueueChanged(Context, Index, PkgqInstalling, (ULONG)-1, ERROR_SUCCESS);
    return InstallDownloadedOobeApp(Substitute, Oobe->Notify);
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
    ULONG Index, Slot, Chosen = 0;
    POOBE_APP Required;
    BOOLEAN Added;
    DWORD Error;

    PkgqCacheCleanup(PKGQ_CACHE_KEEP_DAYS);
    Context.Apps = Apps;
    Context.Count = Count;
    Context.Notify = Notify;
    Context.Map = HeapAlloc(ProcessHeap, 0, (Count ? Count : 1) * sizeof(*Context.Map));
    if (!Context.Map)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (Index = 0; Index < Count; Index++)
    {
        if (IsOobeAppChosen(Apps, Count, Index, UnattendedOnly))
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
    for (Index = 0; Index < Chosen; Index++)
    {
        Required = FindOobeAppRequirement(Apps, Count, &Apps[Context.Map[Index]]);
        for (Slot = 0; Required && Slot < Chosen; Slot++)
        {
            if (&Apps[Context.Map[Slot]] != Required)
                continue;
            Added = PkgqRequire(Queue, Index, Slot);
            ASSERT(Added);
            DBG_UNREFERENCED_LOCAL_VARIABLE(Added);
            break;
        }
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
