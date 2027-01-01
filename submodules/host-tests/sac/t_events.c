/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console driver takes only events from an application and reads the serial buffer in order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/util.c"
#include <ndk/obtypes.h>
#include <hostrt.h>

#define EVENT_HANDLE ((HANDLE)(ULONG_PTR)0x44)
#define FILE_HANDLE ((HANDLE)(ULONG_PTR)0x48)

ULONG SACDebug;
static OBJECT_TYPE EventType, FileType;
static POBJECT_TYPE EventTypePointer = &EventType;
POBJECT_TYPE *ExEventObjectType = &EventTypePointer;
static KEVENT Event;
static ULONG References;
static KPROCESSOR_MODE Mode;

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID)
{
    return UserMode;
}

POBJECT_TYPE NTAPI ObGetObjectType(PVOID Object)
{
    return Object == &Event ? &EventType : &FileType;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    static FILE_OBJECT File;

    HOST_CHECK(DesiredAccess == EVENT_ALL_ACCESS);
    Mode = AccessMode;
    if (Handle != EVENT_HANDLE && Handle != FILE_HANDLE)
        return STATUS_INVALID_HANDLE;
    if (ObjectType && ObjectType != (Handle == EVENT_HANDLE ? &EventType : &FileType))
        return STATUS_OBJECT_TYPE_MISMATCH;
    References++;
    *Object = Handle == EVENT_HANDLE ? (PVOID)&Event : (PVOID)&File;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return --References;
}

static VOID EventHandle(VOID)
{
    PVOID Object = NULL, WaitObject = NULL;

    HOST_CHECK(VerifyEventWaitable(EVENT_HANDLE, &Object, &WaitObject));
    HOST_CHECK(Object == &Event && WaitObject == &Event && References == 1);
    HOST_CHECK_MSG(Mode == UserMode, "the handle was not checked for its caller");
    References = 0;
}

static VOID BadHandle(VOID)
{
    PVOID Object = &Event, WaitObject = &Event;

    HOST_CHECK(!VerifyEventWaitable((HANDLE)(ULONG_PTR)0x4C, &Object, &WaitObject));
    HOST_CHECK(Object == NULL && References == 0);
}

static VOID HandleOfOtherObject(VOID)
{
    PVOID Object = NULL, WaitObject = NULL;

    HOST_CHECK_MSG(!VerifyEventWaitable(FILE_HANDLE, &Object, &WaitObject), "a file was taken as an event");
    HOST_CHECK(References == 0);
    References = 0;
}

static VOID SerialCharacters(VOID)
{
    static CHAR Buffer[SAC_SERIAL_PORT_BUFFER_SIZE];
    CHAR Character = 'x';

    SerialPortBuffer = Buffer;
    HOST_CHECK(SerialBufferGetChar(&Character) == STATUS_NO_DATA_DETECTED && Character == 'x');
    SerialPortConsumerIndex = SAC_SERIAL_PORT_BUFFER_SIZE - 1;
    SerialPortProducerIndex = 1;
    Buffer[SAC_SERIAL_PORT_BUFFER_SIZE - 1] = 'a';
    Buffer[0] = 'b';
    HOST_CHECK(SerialBufferGetChar(&Character) == STATUS_SUCCESS && Character == 'a');
    HOST_CHECK(SerialPortConsumerIndex == 0 && Buffer[SAC_SERIAL_PORT_BUFFER_SIZE - 1] == ANSI_NULL);
    HOST_CHECK(SerialBufferGetChar(&Character) == STATUS_SUCCESS && Character == 'b');
    HOST_CHECK(SerialPortConsumerIndex == 1 && Buffer[0] == ANSI_NULL);
    HOST_CHECK(SerialBufferGetChar(&Character) == STATUS_NO_DATA_DETECTED);
}

int main(void)
{
    EventHandle();
    BadHandle();
    HandleOfOtherObject();
    SerialCharacters();
    return HOST_CHECK_DONE();
}
