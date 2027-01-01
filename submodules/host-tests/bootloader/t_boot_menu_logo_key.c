/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot menu takes a lone Windows key, reported only as an extended partial keystroke, as Enter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/uefi/console.c"
#include <hostcheck.h>

EFI_SYSTEM_TABLE* GlobalSystemTable;

#define MAX_KEYS 8
static EFI_KEY_DATA Script[MAX_KEYS];
static int ScriptCount, ScriptNext;
static EFI_KEY_DATA Queue[MAX_KEYS];
static int QueueCount;
static int HaveEx;
static int ConInEvent, ConInExEvent;
static EFI_SIMPLE_TEXT_INPUT_PROTOCOL FakeConIn;
static EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL FakeConInEx;
static EFI_BOOT_SERVICES FakeBootServices;
static EFI_SYSTEM_TABLE FakeSystemTable;
static int InputHandle;

static DECLSPEC_NORETURN void Blocked(const char* Why)
{
    HOST_CHECK_MSG(FALSE, "FwReadKey %s", Why);
    exit(HOST_CHECK_DONE());
}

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
        Blocked("waits on an unknown event");
    *Index = 0;
    if (ScriptNext == ScriptCount)
        Blocked("waits for a key that was already reported");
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
            Blocked("waits for a key that was already reported");
        Queue[QueueCount++] = Script[ScriptNext++];
        return EFI_SUCCESS;
    }
    Blocked("waits on an unknown event");
}

static EFI_STATUS EFIAPI HandleProtocol(EFI_HANDLE Handle, EFI_GUID* Guid, VOID** Interface)
{
    if (Handle != &InputHandle || !HaveEx || Guid->Data1 != 0xdd9e7534)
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

static void Check(const char* Name, int Got, int Want)
{
    HOST_CHECK_MSG(Got == Want, "%s: key 0x%02X, expected 0x%02X", Name, Got, Want);
}

static void RunCase(int Case)
{
    const UINT32 Logo = EFI_SHIFT_STATE_VALID | EFI_LEFT_LOGO_PRESSED;

    ScriptCount = ScriptNext = QueueCount = 0;
    FwTextInputExProbed = FwHasPendingKey = FALSE;
    FwTextInputEx = NULL;
    FwPendingExtended = 0;
    FakeConIn.ReadKeyStroke = ReadKey;
    FakeConIn.WaitForKey = &ConInEvent;
    FakeConInEx.ReadKeyStrokeEx = ReadKeyEx;
    FakeConInEx.WaitForKeyEx = &ConInExEvent;
    FakeBootServices.WaitForEvent = WaitForEvent;
    FakeBootServices.HandleProtocol = HandleProtocol;
    FakeSystemTable.ConsoleInHandle = &InputHandle;
    FakeSystemTable.ConIn = &FakeConIn;
    FakeSystemTable.BootServices = &FakeBootServices;
    GlobalSystemTable = &FakeSystemTable;
    HaveEx = 1;

    switch (Case)
    {
        case 0:
            Add(SCAN_NULL, CHAR_NULL, Logo);
            Check("lone left Windows key", FwReadKey(), KEY_ENTER);
            break;
        case 1:
            Add(SCAN_NULL, CHAR_NULL, EFI_SHIFT_STATE_VALID | EFI_RIGHT_LOGO_PRESSED);
            Check("lone right Windows key", FwReadKey(), KEY_ENTER);
            break;
        case 2:
            Add(SCAN_NULL, CHAR_NULL, EFI_SHIFT_STATE_VALID | EFI_LEFT_SHIFT_PRESSED);
            Add(SCAN_NULL, 'a', 0);
            Check("lone Shift skipped", FwReadKey(), 'a');
            break;
        case 3:
            Add(SCAN_NULL, 'r', Logo);
            Check("Windows+R stays R", FwReadKey(), 'r');
            break;
        case 4:
            Add(SCAN_UP, CHAR_NULL, EFI_SHIFT_STATE_VALID);
            Add(SCAN_ESC, CHAR_NULL, EFI_SHIFT_STATE_VALID);
            Check("Up extended", FwReadKey(), KEY_EXTENDED);
            Check("Up", FwReadKey(), KEY_UP);
            Check("Esc", FwReadKey(), KEY_ESC);
            break;
        case 5:
            Add(SCAN_NULL, CHAR_NULL, EFI_LEFT_LOGO_PRESSED);
            Add(SCAN_NULL, 'b', 0);
            Check("shift state not valid", FwReadKey(), 'b');
            break;
        case 6:
            HaveEx = 0;
            Add(SCAN_NULL, 'a', 0);
            Add(SCAN_DOWN, CHAR_NULL, 0);
            Check("no extended input: a", FwReadKey(), 'a');
            Check("no extended input: Down extended", FwReadKey(), KEY_EXTENDED);
            Check("no extended input: Down", FwReadKey(), KEY_DOWN);
            break;
        case 7:
            Add(SCAN_NULL, CHAR_NULL, Logo);
            Queue[QueueCount++] = Script[ScriptNext++];
            Check("Windows key seen by FwKeyAvailable", FwKeyAvailable(), TRUE);
            Check("then read as Enter", FwReadKey(), KEY_ENTER);
            break;
        case 8:
            Add(SCAN_NULL, CHAR_NULL, EFI_SHIFT_STATE_VALID | EFI_LEFT_SHIFT_PRESSED);
            Queue[QueueCount++] = Script[ScriptNext++];
            Check("lone Shift is no key for FwKeyAvailable", FwKeyAvailable(), FALSE);
            break;
    }
    HOST_CHECK(ScriptNext == ScriptCount && QueueCount == 0);
}

int main(void)
{
    int Case;

    for (Case = 0; Case < 9; Case++)
        RunCase(Case);
    return HOST_CHECK_DONE();
}
