/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The advanced settings open only with a settings object and get a proper title
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/cpl/desk/advmon.c"
#include <hostcheck.h>

int fork(void);
int waitpid(int, int *, int);
void _exit(int);

#define SHELL_PAGES 20

typedef struct _TITLE_CASE
{
    const char *Name;
    BOOL Object;
    UINT MonitorLength, DisplayLength;
    INT_PTR SheetResult;
} TITLE_CASE;

HINSTANCE hApplet;

static const TITLE_CASE *Case;
static UINT Sheets, Pages, Added, Arrays, References, Memory;
static WCHAR Title[256];

static WCHAR MonitorLetter(UINT Length, UINT Index)
{
    return Index < Length ? (WCHAR)('a' + Index % 26) : 0;
}

LPVOID WINAPI GlobalLock(HGLOBAL Block)
{
    return Block;
}

BOOL WINAPI GlobalUnlock(HGLOBAL Block)
{
    (void)Block;
    return TRUE;
}

HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Size)
{
    (void)Flags;
    Memory++;
    return malloc(Size);
}

HLOCAL WINAPI LocalFree(HLOCAL Block)
{
    Memory--;
    free(Block);
    return NULL;
}

VOID WINAPI ReleaseStgMedium(LPSTGMEDIUM Medium)
{
    free(Medium->hGlobal);
}

UINT WINAPI RegisterClipboardFormatW(LPCWSTR Name)
{
    static const WCHAR Monitor[] = DESK_EXT_MONITORNAME;
    UINT Index = 0;

    while (Monitor[Index] != 0 && Monitor[Index] == Name[Index])
        Index++;
    return Monitor[Index] == 0 && Name[Index] == 0 ? 1 : 2;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Length)
{
    static const WCHAR Format[] = L"%s and %s";

    (void)Instance;
    HOST_CHECK(Id == IDS_ADVANCEDTITLEFMT && Length >= (INT)_countof(Format));
    memcpy(Buffer, Format, sizeof(Format));
    return _countof(Format) - 1;
}

static HRESULT STDMETHODCALLTYPE GetData(IDataObject *Object, FORMATETC *Format, STGMEDIUM *Medium)
{
    UINT Length = Format->cfFormat == 1 ? Case->MonitorLength : Case->DisplayLength, Index;
    WCHAR *Text;

    (void)Object;
    if (Length == 0)
        return DV_E_FORMATETC;
    Text = malloc((Length + 1) * sizeof(WCHAR));
    for (Index = 0; Index <= Length; Index++)
        Text[Index] = MonitorLetter(Length, Index);
    memset(Medium, 0, sizeof(*Medium));
    Medium->hGlobal = Text;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE ReleaseObject(IDataObject *Object)
{
    (void)Object;
    return --References;
}

static IDataObjectVtbl Methods = { .GetData = GetData, .Release = ReleaseObject };
static IDataObject Object = { &Methods };

IDataObject *CreateDevSettings(PDISPLAY_DEVICE_ENTRY Device)
{
    (void)Device;
    if (!Case->Object)
        return NULL;
    References++;
    return &Object;
}

INT_PTR CALLBACK AdvGeneralPageProc(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    (void)Window;
    (void)Message;
    (void)First;
    (void)Second;
    return FALSE;
}

HPROPSHEETPAGE WINAPI CreatePropertySheetPageW(LPCPROPSHEETPAGEW Page)
{
    HOST_CHECK(Page->pfnDlgProc == AdvGeneralPageProc && Page->lParam == 77);
    return (HPROPSHEETPAGE)(ULONG_PTR)++Pages;
}

HPSXA WINAPI SHCreatePropSheetExtArrayEx(HKEY Root, LPCWSTR Key, UINT Most, IDataObject *Source)
{
    (void)Root;
    (void)Key;
    HOST_CHECK(Source == &Object && Most <= MAX_ADVANCED_PAGES - 1);
    Arrays++;
    return (HPSXA)&Arrays;
}

UINT WINAPI SHAddFromPropSheetExtArray(HPSXA Array, LPFNADDPROPSHEETPAGE Add, LPARAM Parameter)
{
    UINT Index;

    (void)Array;
    for (Index = 0; Index < SHELL_PAGES; Index++)
        Added += Add((HPROPSHEETPAGE)(ULONG_PTR)(Pages + Index + 1), Parameter) ? 1 : 0;
    return Added;
}

VOID WINAPI SHDestroyPropSheetExtArray(HPSXA Array)
{
    (void)Array;
    Arrays--;
}

INT_PTR WINAPI PropertySheetW(LPCPROPSHEETHEADERW Header)
{
    UINT Index;

    Sheets++;
    HOST_CHECK_MSG(Header->nPages == 32, "%s: %u pages", Case->Name, (UINT)Header->nPages);
    HOST_CHECK((Header->dwFlags & PSH_PROPTITLE) != 0);
    for (Index = 0; Index < _countof(Title) - 1 && Header->pszCaption[Index] != 0; Index++)
        Title[Index] = Header->pszCaption[Index];
    Title[Index] = 0;
    return Case->SheetResult;
}

static void CheckTitle(void)
{
    char Wanted[600], Monitor[256] = "", Display[256] = "";
    UINT Index;

    for (Index = 0; Index < Case->MonitorLength; Index++)
        Monitor[Index] = (char)MonitorLetter(Case->MonitorLength, Index);
    for (Index = 0; Index < Case->DisplayLength; Index++)
        Display[Index] = (char)MonitorLetter(Case->DisplayLength, Index);
    snprintf(Wanted, sizeof(Wanted), "%s and %s", Monitor, Display);
    for (Index = 0; Wanted[Index] != 0 && Title[Index] == (WCHAR)Wanted[Index]; Index++)
        ;
    HOST_CHECK_MSG(Wanted[Index] == 0 && Title[Index] == 0, "%s: title differs at %u", Case->Name, Index);
}

static void OpenSettings(void)
{
    BOOL Result = DisplayAdvancedSettings((HWND)5, (PDISPLAY_DEVICE_ENTRY)77);

    HOST_CHECK_MSG(Result == (Case->Object && Case->SheetResult != -1), "%s: result %d", Case->Name, Result);
    HOST_CHECK_MSG(Sheets == (Case->Object ? 1u : 0u), "%s: %u sheets", Case->Name, Sheets);
    HOST_CHECK_MSG(Case->Object || Pages == 0, "%s: %u pages lost", Case->Name, Pages);
    HOST_CHECK_MSG(References == 0 && Arrays == 0 && Memory == 0, "%s: %u references, %u arrays, %u blocks",
                   Case->Name, References, Arrays, Memory);
    if (Case->Object)
        CheckTitle();
}

int main(void)
{
    static const TITLE_CASE Cases[] =
    {
        { "both names", TRUE, 10, 12, 1 },
        { "nothing changed", TRUE, 10, 12, 0 },
        { "sheet fails", TRUE, 10, 12, -1 },
        { "no monitor name", TRUE, 0, 12, 1 },
        { "no names", TRUE, 0, 0, 1 },
        { "long names", TRUE, 61, 62, 1 },
        { "longest names", TRUE, 120, 127, 1 },
        { "no settings object", FALSE, 0, 0, 1 },
    };
    UINT Index;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        int Status = 0, Child;

        Case = &Cases[Index];
        fflush(NULL);
        Child = fork();
        if (Child == 0)
        {
            unsigned Before = HostCheckFailures;

            OpenSettings();
            fflush(NULL);
            _exit(HostCheckFailures != Before);
        }
        waitpid(Child, &Status, 0);
        HOST_CHECK_MSG(Status == 0, "%s: status %#x", Case->Name, Status);
    }
    return HOST_CHECK_DONE();
}
