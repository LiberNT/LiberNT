/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot menu takes a lone Windows key, reported only as an extended partial keystroke, as Enter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include <string.h>
typedef unsigned char BOOLEAN, UINT8;
typedef unsigned short UINT16, CHAR16;
typedef unsigned int UINT32;
typedef size_t UINTN;
typedef intptr_t INTN;
typedef UINTN EFI_STATUS;
typedef void* EFI_EVENT;
typedef void* EFI_HANDLE;
#define VOID void
#define TRUE 1
#define FALSE 0
#define EFIAPI
#define _In_
#define _Out_
#define _Inout_
#define EFI_SUCCESS 0
#define EFI_NOT_READY (((UINTN)1 << (sizeof(UINTN) * 8 - 1)) | 6)
#define EFI_UNSUPPORTED (((UINTN)1 << (sizeof(UINTN) * 8 - 1)) | 3)
#define EFI_ERROR(Status) ((INTN)(Status) < 0)
#define ASSERT(Condition) do { if (!(Condition)) { printf("ASSERT %s\n", #Condition); exit(3); } } while (0)
typedef struct { UINT32 Data1; UINT16 Data2, Data3; UINT8 Data4[8]; } EFI_GUID;
#define EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL_GUID {0xdd9e7534, 0x7762, 0x4698, {0x8c, 0x14, 0xf5, 0x85, 0x17, 0xa6, 0x25, 0xaa}}
#define SCAN_NULL 0x0000
#define SCAN_UP 0x0001
#define SCAN_DOWN 0x0002
#define SCAN_RIGHT 0x0003
#define SCAN_LEFT 0x0004
#define SCAN_HOME 0x0005
#define SCAN_END 0x0006
#define SCAN_DELETE 0x0008
#define SCAN_F1 0x000B
#define SCAN_F10 0x0014
#define SCAN_ESC 0x0017
#define CHAR_NULL 0x0000
#define CHAR_CARRIAGE_RETURN 0x000D
#define EFI_SHIFT_STATE_VALID 0x80000000
#define EFI_LEFT_SHIFT_PRESSED 0x00000002
#define EFI_RIGHT_LOGO_PRESSED 0x00000040
#define EFI_LEFT_LOGO_PRESSED 0x00000080
#define EFI_TOGGLE_STATE_VALID 0x80
#define EFI_KEY_STATE_EXPOSED 0x40
#define KEY_EXTENDED 0x00
#define KEY_ENTER 0x0D
#define KEY_ESC 0x1B
#define KEY_UP 0x48
#define KEY_DOWN 0x50
#define KEY_LEFT 0x4B
#define KEY_RIGHT 0x4D
#define KEY_HOME 0x47
#define KEY_END 0x4F
#define KEY_DELETE 0x53
#define KEY_F1 0x3B
typedef struct { UINT16 ScanCode; CHAR16 UnicodeChar; } EFI_INPUT_KEY;
typedef struct { UINT32 KeyShiftState; UINT8 KeyToggleState; } EFI_KEY_STATE;
typedef struct { EFI_INPUT_KEY Key; EFI_KEY_STATE KeyState; } EFI_KEY_DATA;
typedef struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;
struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL
{
    VOID* Reset;
    EFI_STATUS (EFIAPI* ReadKeyStroke)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL*, EFI_INPUT_KEY*);
    EFI_EVENT WaitForKey;
};
typedef struct _EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL;
struct _EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL
{
    VOID* Reset;
    EFI_STATUS (EFIAPI* ReadKeyStrokeEx)(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL*, EFI_KEY_DATA*);
    EFI_EVENT WaitForKeyEx;
    VOID* SetState;
    VOID* RegisterKeyNotify;
    VOID* UnregisterKeyNotify;
};
typedef struct
{
    EFI_STATUS (EFIAPI* WaitForEvent)(UINTN, EFI_EVENT*, UINTN*);
    EFI_STATUS (EFIAPI* HandleProtocol)(EFI_HANDLE, EFI_GUID*, VOID**);
} EFI_BOOT_SERVICES;
typedef struct
{
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL* ConIn;
    EFI_BOOT_SERVICES* BootServices;
} EFI_SYSTEM_TABLE;
typedef struct _EFI_GRAPHICS_OUTPUT_PROTOCOL EFI_GRAPHICS_OUTPUT_PROTOCOL;
#define EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID {0x9042a9de, 0x23dc, 0x4a38, {0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a}}
static EFI_SYSTEM_TABLE* GlobalSystemTable;

#include "boot_menu_logo_key.h"
#define MAX_KEYS 8
static EFI_KEY_DATA Script[MAX_KEYS];
static int ScriptCount, ScriptNext;
static EFI_KEY_DATA Queue[MAX_KEYS];
static int QueueCount;
static int HaveEx;
static jmp_buf Blocked;
static int ConInEvent, ConInExEvent;
static EFI_SIMPLE_TEXT_INPUT_PROTOCOL FakeConIn;
static EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL FakeConInEx;
static EFI_BOOT_SERVICES FakeBootServices;
static EFI_SYSTEM_TABLE FakeSystemTable;
static int ConsoleIn;

static int Partial(const EFI_KEY_DATA* Data)
{
    return Data->Key.ScanCode == SCAN_NULL && Data->Key.UnicodeChar == CHAR_NULL;
}

static EFI_STATUS Pop(EFI_KEY_DATA* Data, int SkipPartial)
{
    while (QueueCount != 0)
    {
        *Data = Queue[0];
        memmove(Queue, Queue + 1, sizeof(Queue[0]) * --QueueCount);
        if (!SkipPartial || !Partial(Data))
            return EFI_SUCCESS;
    }
    return EFI_NOT_READY;
}

static EFI_STATUS EFIAPI ReadKey(EFI_SIMPLE_TEXT_INPUT_PROTOCOL* This, EFI_INPUT_KEY* Key)
{
    EFI_KEY_DATA Data;
    EFI_STATUS Status;
    (void)This;
    Status = Pop(&Data, 1);
    if (!EFI_ERROR(Status))
        *Key = Data.Key;
    return Status;
}

static EFI_STATUS EFIAPI ReadKeyEx(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL* This, EFI_KEY_DATA* Data)
{
    (void)This;
    return Pop(Data, 0);
}

static EFI_STATUS EFIAPI WaitForEvent(UINTN Count, EFI_EVENT* Events, UINTN* Index)
{
    if (Count != 1)
        longjmp(Blocked, 2);
    *Index = 0;
    if (ScriptNext == ScriptCount)
        longjmp(Blocked, 1);
    if (Events[0] == &ConInExEvent && HaveEx)
    {
        Queue[QueueCount++] = Script[ScriptNext++];
        return EFI_SUCCESS;
    }
    if (Events[0] == &ConInEvent)
    {
        while (ScriptNext < ScriptCount && Partial(&Script[ScriptNext]))
            Queue[QueueCount++] = Script[ScriptNext++];
        if (ScriptNext == ScriptCount)
            longjmp(Blocked, 1);
        Queue[QueueCount++] = Script[ScriptNext++];
        return EFI_SUCCESS;
    }
    longjmp(Blocked, 2);
}

static EFI_STATUS EFIAPI HandleProtocol(EFI_HANDLE Handle, EFI_GUID* Guid, VOID** Interface)
{
    if (Handle != &ConsoleIn || !HaveEx || Guid->Data1 != 0xdd9e7534)
        return EFI_UNSUPPORTED;
    *Interface = &FakeConInEx;
    return EFI_SUCCESS;
}

static void Add(UINT16 Scan, CHAR16 Unicode, UINT32 Shift)
{
    Script[ScriptCount].Key.ScanCode = Scan;
    Script[ScriptCount].Key.UnicodeChar = Unicode;
    Script[ScriptCount].KeyState.KeyShiftState = Shift;
    Script[ScriptCount].KeyState.KeyToggleState = EFI_TOGGLE_STATE_VALID | EFI_KEY_STATE_EXPOSED;
    ScriptCount++;
}

static int Check(const char* Name, int Got, int Want)
{
    if (Got == Want)
        return 0;
    printf("FAIL %s: key 0x%02X, expected 0x%02X\n", Name, Got, Want);
    return 1;
}

static int RunCase(int Case)
{
    const UINT32 Logo = EFI_SHIFT_STATE_VALID | EFI_LEFT_LOGO_PRESSED;
    int Failures = 0, Result;

    FakeConIn.ReadKeyStroke = ReadKey;
    FakeConIn.WaitForKey = &ConInEvent;
    FakeConInEx.ReadKeyStrokeEx = ReadKeyEx;
    FakeConInEx.WaitForKeyEx = &ConInExEvent;
    FakeBootServices.WaitForEvent = WaitForEvent;
    FakeBootServices.HandleProtocol = HandleProtocol;
    FakeSystemTable.ConsoleInHandle = &ConsoleIn;
    FakeSystemTable.ConIn = &FakeConIn;
    FakeSystemTable.BootServices = &FakeBootServices;
    GlobalSystemTable = &FakeSystemTable;
    HaveEx = 1;

    Result = setjmp(Blocked);
    if (Result != 0)
    {
        printf("FAIL case %d: FwReadKey %s\n", Case, Result == 1 ? "waits for a key that was already reported" : "waits on an unknown event");
        return 1;
    }

    switch (Case)
    {
        case 0:
            Add(SCAN_NULL, CHAR_NULL, Logo);
            Failures += Check("lone left Windows key", FwReadKey(), KEY_ENTER);
            break;
        case 1:
            Add(SCAN_NULL, CHAR_NULL, EFI_SHIFT_STATE_VALID | EFI_RIGHT_LOGO_PRESSED);
            Failures += Check("lone right Windows key", FwReadKey(), KEY_ENTER);
            break;
        case 2:
            Add(SCAN_NULL, CHAR_NULL, EFI_SHIFT_STATE_VALID | EFI_LEFT_SHIFT_PRESSED);
            Add(SCAN_NULL, 'a', 0);
            Failures += Check("lone Shift skipped", FwReadKey(), 'a');
            break;
        case 3:
            Add(SCAN_NULL, 'r', Logo);
            Failures += Check("Windows+R stays R", FwReadKey(), 'r');
            break;
        case 4:
            Add(SCAN_UP, CHAR_NULL, EFI_SHIFT_STATE_VALID);
            Add(SCAN_ESC, CHAR_NULL, EFI_SHIFT_STATE_VALID);
            Failures += Check("Up extended", FwReadKey(), KEY_EXTENDED);
            Failures += Check("Up", FwReadKey(), KEY_UP);
            Failures += Check("Esc", FwReadKey(), KEY_ESC);
            break;
        case 5:
            Add(SCAN_NULL, CHAR_NULL, EFI_LEFT_LOGO_PRESSED);
            Add(SCAN_NULL, 'b', 0);
            Failures += Check("shift state not valid", FwReadKey(), 'b');
            break;
        case 6:
            HaveEx = 0;
            Add(SCAN_NULL, 'a', 0);
            Add(SCAN_DOWN, CHAR_NULL, 0);
            Failures += Check("no extended input: a", FwReadKey(), 'a');
            Failures += Check("no extended input: Down extended", FwReadKey(), KEY_EXTENDED);
            Failures += Check("no extended input: Down", FwReadKey(), KEY_DOWN);
            break;
        case 7:
            Add(SCAN_NULL, CHAR_NULL, Logo);
            Queue[QueueCount++] = Script[ScriptNext++];
            Failures += Check("Windows key seen by FwKeyAvailable", FwKeyAvailable(), TRUE);
            Failures += Check("then read as Enter", FwReadKey(), KEY_ENTER);
            break;
        case 8:
            Add(SCAN_NULL, CHAR_NULL, EFI_SHIFT_STATE_VALID | EFI_LEFT_SHIFT_PRESSED);
            Queue[QueueCount++] = Script[ScriptNext++];
            Failures += Check("lone Shift is no key for FwKeyAvailable", FwKeyAvailable(), FALSE);
            break;
    }
    return Failures != 0;
}

int main(void)
{
    int Case, Status, Failures = 0;

    for (Case = 0; Case < 9; Case++)
    {
        pid_t Child;
        fflush(stdout);
        Child = fork();
        if (Child == 0)
        {
            Status = RunCase(Case);
            fflush(stdout);
            _exit(Status);
        }
        if (Child < 0 || waitpid(Child, &Status, 0) != Child || !WIFEXITED(Status) || WEXITSTATUS(Status) != 0)
            Failures++;
    }
    printf("boot-menu-logo-key: 9 cases, %d failures\n", Failures);
    return Failures != 0;
}
