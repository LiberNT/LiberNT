/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Message hooks that hold back the timers and paints of the windows a test marks, or record the size,
 *              paint and show messages they receive
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <libernt/dwmframe.h>
#include "events.h"

LRESULT CALLBACK
HoldMessagesHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    MSG *Msg = (MSG *)lParam;

    if (Code == HC_ACTION && wParam == PM_REMOVE && Msg->hwnd &&
        ((Msg->message == WM_TIMER && GetPropW(Msg->hwnd, L"LiberNT.Test.HoldTimers")) ||
         (Msg->message == WM_PAINT && GetPropW(Msg->hwnd, L"LiberNT.Test.HoldPaint"))))
    {
        Msg->message = WM_NULL;
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

LRESULT CALLBACK
RecordEventHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    CWPRETSTRUCT *Msg = (CWPRETSTRUCT *)lParam;
    HWND Root = Code == HC_ACTION ? GetAncestor(Msg->hwnd, GA_ROOT) : NULL;
    ULONG Tag = Root ? (ULONG)(ULONG_PTR)GetPropW(Root, LNT_TEST_EVENT_PROP) : 0;

    if (Tag && (Msg->message == WM_SIZE || Msg->message == WM_ERASEBKGND || Msg->message == WM_PAINT ||
                Msg->message == WM_WINDOWPOSCHANGED))
    {
        HANDLE Mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, LNT_TEST_EVENT_MAPPING);
        LNT_TEST_EVENTS *Events = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Events)) : NULL;

        if (Events && Events->Count < LNT_TEST_EVENT_MAX)
        {
            Events->Events[Events->Count].Tag = Tag;
            Events->Events[Events->Count].Message = Msg->message;
            Events->Events[Events->Count].Visible = IsWindowVisible(Msg->hwnd);
            Events->Events[Events->Count].Child = Root != Msg->hwnd;
            Events->Events[Events->Count].Held = GetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD) != NULL ||
                                                 GetPropW(GetDesktopWindow(), DWM_PROP_SHELL_HOLD) != NULL;
            SetRectEmpty(&Events->Events[Events->Count].Region);
            GetWindowRgnBox(Msg->hwnd, &Events->Events[Events->Count].Region);
            Events->Count++;
        }
        if (Events)
            UnmapViewOfFile(Events);
        if (Mapping)
            CloseHandle(Mapping);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LONG SearchCount;
static ULONG_PTR *SearchImport;
static HANDLE (WINAPI *RealSearch)(LPCWSTR, LPWIN32_FIND_DATAW);

static HANDLE WINAPI
CountedSearch(LPCWSTR Name, LPWIN32_FIND_DATAW Data)
{
    InterlockedIncrement(&SearchCount);
    return RealSearch(Name, Data);
}

static ULONG_PTR *
FindSearchImport(VOID)
{
    PBYTE Base = (PBYTE)GetModuleHandleW(NULL);
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_IMPORT_DESCRIPTOR Import =
        (PIMAGE_IMPORT_DESCRIPTOR)(Base + Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);

    for (; Import->Name; Import++)
    {
        PIMAGE_THUNK_DATA Name = (PIMAGE_THUNK_DATA)(Base + Import->OriginalFirstThunk);
        PIMAGE_THUNK_DATA Address = (PIMAGE_THUNK_DATA)(Base + Import->FirstThunk);

        for (; Import->OriginalFirstThunk && Name->u1.AddressOfData; Name++, Address++)
        {
            if (!IMAGE_SNAP_BY_ORDINAL(Name->u1.Ordinal) &&
                !lstrcmpA((PCSTR)((PIMAGE_IMPORT_BY_NAME)(Base + Name->u1.AddressOfData))->Name, "FindFirstFileW"))
            {
                return (ULONG_PTR *)&Address->u1.Function;
            }
        }
    }
    return NULL;
}

static VOID
WriteSearchImport(ULONG_PTR Value)
{
    DWORD Protect;

    if (VirtualProtect(SearchImport, sizeof(Value), PAGE_READWRITE, &Protect))
    {
        *SearchImport = Value;
        VirtualProtect(SearchImport, sizeof(Value), Protect, &Protect);
    }
}

LRESULT CALLBACK
CountSearchesHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    CWPSTRUCT *Msg = (CWPSTRUCT *)lParam;

    if (Code == HC_ACTION && Msg->message == WM_NULL && Msg->wParam && GetPropW(Msg->hwnd, LNT_TEST_SEARCH_PROP))
    {
        SearchCount = 0;
        SearchImport = FindSearchImport();
        if (SearchImport)
        {
            RealSearch = (HANDLE (WINAPI *)(LPCWSTR, LPWIN32_FIND_DATAW))*SearchImport;
            WriteSearchImport((ULONG_PTR)CountedSearch);
            SendMessageW(Msg->hwnd, WM_TIMER, Msg->wParam, 0);
            WriteSearchImport((ULONG_PTR)RealSearch);
            SetPropW(Msg->hwnd, LNT_TEST_SEARCH_PROP, (HANDLE)(ULONG_PTR)(SearchCount + 2));
        }
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

BOOL WINAPI
DllMain(HINSTANCE hInstance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(hInstance);
    return TRUE;
}
