/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A property sheet, a heap and account buffers for the user manager tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostcheck.h>

int fork(void);
int waitpid(int, int *, int);
void _exit(int);

int __cdecl _vsnwprintf(wchar_t *Buffer, size_t Length, const wchar_t *Format, va_list Arguments);

#define ALWAYS       1000
#define MOST_BLOCKS  64
#define ITEM(Window) ((INT)((ULONG_PTR)(Window) & 0xFFFF))
#define PAGE(Index)  ((HWND)(ULONG_PTR)(((Index) + 1) << 16))
#define IS_BAD(Text) ((ULONG_PTR)(Text) < 0x10000)

HINSTANCE hApplet;

static PVOID HeapBlocks[MOST_BLOCKS], NetBlocks[MOST_BLOCKS];
static LONG_PTR PageData[8];
static UINT AllocationsLeft = ALWAYS, BadFrees, Messages, Closed, Refused, Inserted, LastImage;
static INT_PTR DialogResult;
static WCHAR AccountName[UNLEN + 1], LastItem[512];
static LPCPROPSHEETHEADERW Sheet;
static void (*UseSheet)(void);

LRESULT ListMessage(INT Item, UINT Message, WPARAM First, LPARAM Second);

static void Copy(PWSTR Target, const char *Source)
{
    while ((*Target++ = (WCHAR)*Source++) != 0)
        ;
}

static BOOL Same(PCWSTR Text, const char *Wanted)
{
    if (Text == NULL)
        return FALSE;
    while (*Wanted != 0 && *Text == (WCHAR)*Wanted)
        Text++, Wanted++;
    return *Text == 0 && *Wanted == 0;
}

static PVOID Track(PVOID *Blocks, SIZE_T Size)
{
    UINT Index;

    for (Index = 0; Blocks[Index] != NULL; Index++)
        ;
    Blocks[Index] = malloc(Size);
    memset(Blocks[Index], 0xCC, Size);
    return Blocks[Index];
}

static void Untrack(PVOID *Blocks, PVOID Block)
{
    UINT Index;

    if (Block == NULL)
        return;
    for (Index = 0; Index < MOST_BLOCKS; Index++)
    {
        if (Blocks[Index] == Block)
        {
            Blocks[Index] = NULL;
            free(Block);
            return;
        }
    }
    BadFrees++;
}

static UINT CountBlocks(PVOID *Blocks)
{
    UINT Index, Count = 0;

    for (Index = 0; Index < MOST_BLOCKS; Index++)
        Count += Blocks[Index] != NULL;
    return Count;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class;
    (void)Channel;
    (void)File;
    (void)Function;
    (void)Line;
    (void)Format;
    return 0;
}

unsigned char __wine_dbg_get_channel_flags(struct __wine_debug_channel *Channel)
{
    (void)Channel;
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)1;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Block;

    (void)Heap;
    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft != ALWAYS)
        AllocationsLeft--;
    Block = Track(HeapBlocks, Size);
    if (Flags & HEAP_ZERO_MEMORY)
        memset(Block, 0, Size);
    return Block;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap;
    (void)Flags;
    Untrack(HeapBlocks, Block);
    return TRUE;
}

HLOCAL WINAPI LocalFree(HLOCAL Block)
{
    Untrack(HeapBlocks, Block);
    return NULL;
}

NET_API_STATUS WINAPI NetApiBufferFree(LPVOID Block)
{
    Untrack(NetBlocks, Block);
    return NERR_Success;
}

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (!IS_BAD(Text) && Text[Length] != 0)
        Length++;
    return Length;
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    if (IS_BAD(Target) || IS_BAD(Source))
        return NULL;
    memcpy(Target, Source, (lstrlenW(Source) + 1) * sizeof(WCHAR));
    return Target;
}

INT WINAPIV wsprintfW(LPWSTR Buffer, LPCWSTR Format, ...)
{
    va_list Arguments;
    INT Length;

    va_start(Arguments, Format);
    Length = _vsnwprintf(Buffer, 1024, Format, Arguments);
    va_end(Arguments);
    HOST_CHECK_MSG(Length < 256, "%d characters in a buffer for 256", Length);
    return Length;
}

LPWSTR GetDlgItemTextAlloc(HWND Window, INT Item)
{
    PWSTR Text = HeapAlloc(GetProcessHeap(), 0, 16 * sizeof(WCHAR));

    (void)Window;
    if (Text != NULL)
    {
        Copy(Text, "text 000");
        Text[5] = (WCHAR)('0' + Item / 100);
        Text[6] = (WCHAR)('0' + Item / 10 % 10);
        Text[7] = (WCHAR)('0' + Item % 10);
    }
    return Text;
}

LPWSTR GetComboBoxLBTextAlloc(HWND Window, INT Item, INT Index)
{
    PWSTR Text = HeapAlloc(GetProcessHeap(), 0, 3 * sizeof(WCHAR));

    (void)Window;
    (void)Item;
    if (Text != NULL)
    {
        Copy(Text, "A:");
        Text[0] = (WCHAR)('A' + Index);
    }
    return Text;
}

LONG_PTR WINAPI GetWindowLongPtrW(HWND Window, INT Index)
{
    (void)Index;
    return PageData[(ULONG_PTR)Window >> 16];
}

LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    if (Index == DWLP_USER)
        PageData[(ULONG_PTR)Window >> 16] = Value;
    if (Index == DWLP_MSGRESULT && Value == PSNRET_INVALID)
        Refused++;
    return 0;
}

HWND WINAPI GetDlgItem(HWND Window, INT Item)
{
    return (HWND)((ULONG_PTR)Window | (ULONG_PTR)Item);
}

HWND WINAPI GetParent(HWND Window)
{
    return Window;
}

BOOL WINAPI EnableWindow(HWND Window, BOOL Enable)
{
    (void)Window;
    (void)Enable;
    return TRUE;
}

BOOL WINAPI GetClientRect(HWND Window, LPRECT Area)
{
    (void)Window;
    memset(Area, 0, sizeof(*Area));
    return TRUE;
}

BOOL WINAPI SetDlgItemTextW(HWND Window, INT Item, LPCWSTR Text)
{
    (void)Window;
    (void)Item;
    return IS_BAD(Text) ? FALSE : lstrlenW(Text) >= 0;
}

BOOL WINAPI CheckDlgButton(HWND Window, INT Item, UINT State)
{
    (void)Window;
    (void)Item;
    (void)State;
    return TRUE;
}

HANDLE WINAPI LoadImageW(HINSTANCE Instance, LPCWSTR Name, UINT Type, INT Width, INT Height, UINT Flags)
{
    (void)Instance;
    (void)Name;
    (void)Type;
    (void)Width;
    (void)Height;
    (void)Flags;
    return NULL;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Length)
{
    (void)Instance;
    (void)Id;
    (void)Length;
    Buffer[0] = 0;
    return 0;
}

HIMAGELIST WINAPI ImageList_Create(INT Width, INT Height, UINT Flags, INT Count, INT Grow)
{
    (void)Width;
    (void)Height;
    (void)Flags;
    (void)Count;
    (void)Grow;
    return NULL;
}

INT WINAPI ImageList_ReplaceIcon(HIMAGELIST List, INT Index, HICON Icon)
{
    (void)List;
    (void)Index;
    (void)Icon;
    return 0;
}

BOOL WINAPI DestroyIcon(HICON Icon)
{
    (void)Icon;
    return TRUE;
}

INT WINAPI MessageBoxW(HWND Window, LPCWSTR Text, LPCWSTR Title, UINT Type)
{
    (void)Window;
    (void)Text;
    (void)Title;
    (void)Type;
    Messages++;
    return IDYES;
}

BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    (void)Window;
    (void)First;
    (void)Second;
    Closed += Message == WM_CLOSE;
    return TRUE;
}

LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    const LVITEMW *Item = (const LVITEMW *)Second;

    switch (Message)
    {
        case LVM_GETNEXTITEM:
            return (INT)First == -1 ? 0 : -1;

        case LVM_GETSELECTEDCOUNT:
            return 1;

        case LVM_INSERTITEMW:
            memcpy(LastItem, Item->pszText, (lstrlenW(Item->pszText) + 1) * sizeof(WCHAR));
            LastImage = Item->iImage;
            return Inserted++;
    }
    return ListMessage(ITEM(Window), Message, First, Second);
}

LRESULT WINAPI SendDlgItemMessageW(HWND Window, INT Item, UINT Message, WPARAM First, LPARAM Second)
{
    return SendMessageW(GetDlgItem(Window, Item), Message, First, Second);
}

BOOL WINAPI EndDialog(HWND Window, INT_PTR Result)
{
    (void)Window;
    DialogResult = Result;
    return TRUE;
}

INT_PTR WINAPI DialogBoxParamW(HINSTANCE Instance, LPCWSTR Name, HWND Parent, DLGPROC Procedure, LPARAM Parameter)
{
    (void)Instance;
    (void)Name;
    (void)Parent;
    Procedure(PAGE(6), WM_INITDIALOG, 0, Parameter);
    Procedure(PAGE(6), WM_COMMAND, IDOK, 0);
    return DialogResult;
}

static void PressButton(UINT Index, INT Item)
{
    Sheet->ppsp[Index].pfnDlgProc(PAGE(Index), WM_COMMAND, MAKEWPARAM(Item, BN_CLICKED), (LPARAM)GetDlgItem(PAGE(Index), Item));
}

INT_PTR WINAPI PropertySheetW(LPCPROPSHEETHEADERW Header)
{
    PSHNOTIFY Notify = { { NULL, 0, PSN_APPLY }, 0 };
    UINT Index;

    Sheet = Header;
    for (Index = 0; Index < Header->nPages; Index++)
        Header->ppsp[Index].pfnDlgProc(PAGE(Index), WM_INITDIALOG, 0, (LPARAM)&Header->ppsp[Index]);
    UseSheet();
    for (Index = 0; Closed == 0 && Index < Header->nPages; Index++)
        Header->ppsp[Index].pfnDlgProc(PAGE(Index), WM_NOTIFY, 0, (LPARAM)&Notify);
    for (Index = 0; Index < Header->nPages; Index++)
        Header->ppsp[Index].pfnDlgProc(PAGE(Index), WM_DESTROY, 0, 0);
    return IDOK;
}

static void CheckMemory(const char *Name)
{
    HOST_CHECK_MSG(BadFrees == 0, "%s: %u wrong frees", Name, BadFrees);
    HOST_CHECK_MSG(CountBlocks(HeapBlocks) == 0, "%s: %u heap blocks left", Name, CountBlocks(HeapBlocks));
    HOST_CHECK_MSG(CountBlocks(NetBlocks) == 0, "%s: %u network buffers left", Name, CountBlocks(NetBlocks));
}

static void Isolated(const char *Name, void (*Test)(const char *, UINT), UINT Argument)
{
    int Status = 0, Child;

    fflush(NULL);
    Child = fork();
    if (Child == 0)
    {
        unsigned Before = HostCheckFailures;

        Test(Name, Argument);
        CheckMemory(Name);
        fflush(NULL);
        _exit(HostCheckFailures != Before);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(Status == 0, "%s %u: status %#x", Name, Argument, Status);
}
