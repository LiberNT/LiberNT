/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of OpenGL contexts changes under its lock only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef DECLSPEC_HOTPATCH
#define DECLSPEC_HOTPATCH
#endif
#include "../../../dll/opengl/opengl32/wgl.c"

#include <stdio.h>
#include <stdlib.h>

#define DC ((HDC)(ULONG_PTR)0x5678)
#define WINDOW ((HWND)(ULONG_PTR)0x1234)

static TEB Teb;
static ULONG Entered, Changes, UnlockedChanges, LastCount;
static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

static ULONG
CountContexts(VOID)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = ContextListHead.Flink; Entry != &ContextListHead; Entry = Entry->Flink)
        ++Count;
    return Count;
}

static VOID
Observe(BOOL Locked)
{
    ULONG Count = CountContexts();

    if (Count == LastCount)
        return;
    ++Changes;
    UnlockedChanges += !Locked;
    LastCount = Count;
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { if (Section == &dc_data_cs) return; Observe(FALSE); ++Entered; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { if (Section == &dc_data_cs) return; Observe(TRUE); --Entered; }

PTEB NTAPI NtCurrentTeb(VOID) { return &Teb; }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
DWORD WINAPI GetLastError(VOID) { return ERROR_SUCCESS; }
VOID WINAPI SetLastError(DWORD Error) { }
DWORD WINAPI GetCurrentThreadId(VOID) { return 4; }
LPVOID WINAPI TlsGetValue(DWORD Index) { return NULL; }
BOOL WINAPI TlsSetValue(DWORD Index, LPVOID Value) { return TRUE; }
DWORD WINAPI GetObjectType(HGDIOBJ Object) { return OBJ_DC; }
HWND WINAPI WindowFromDC(HDC Dc) { return WINDOW; }
BOOL IntIsSoftwareIcdDc(HDC Dc) { return FALSE; }
VOID IntBeginSoftwareIcdDc(VOID) { }
VOID IntEndSoftwareIcdDc(VOID) { }
INT sw_DescribePixelFormat(HDC Dc, INT Format, UINT Size, PIXELFORMATDESCRIPTOR *Descriptor) { return 1; }
DHGLRC sw_CreateContext(struct wgl_dc_data *Data) { return (DHGLRC)(ULONG_PTR)1; }
BOOL sw_DeleteContext(DHGLRC Context) { return TRUE; }
NTSTATUS APIENTRY D3DKMTOpenAdapterFromHdc(D3DKMT_OPENADAPTERFROMHDC *Data) { return STATUS_NOT_SUPPORTED; }

struct ICD_Data *
IntGetIcdData(HDC Dc, LUID *AdapterLuid, BOOL *AdapterLuidValid)
{
    return NULL;
}

int main(void)
{
    HGLRC First, Second;

    InitializeListHead(&ContextListHead);
    get_dc_data(DC)->pixelformat = 1;
    First = wglCreateContext(DC);
    Observe(FALSE);
    CHECK(First != NULL);
    Second = wglCreateContext(DC);
    Observe(FALSE);
    CHECK(Second != NULL);
    CHECK(CountContexts() == 2);
    CHECK(wglDeleteContext(First));
    Observe(FALSE);
    CHECK(CountContexts() == 1);
    CHECK(wglDeleteContext(Second));
    Observe(FALSE);
    CHECK(CountContexts() == 0);
    CHECK(Changes == 4);
    CHECK(UnlockedChanges == 0);
    CHECK(Entered == 0);

    printf("%s: %d checks, %d failures\n", __FILE__, Checks, Failures);
    return Failures != 0;
}
