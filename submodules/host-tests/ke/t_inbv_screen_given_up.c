/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Once the memory of the firmware's screen has another owner, the boot video driver never draws there again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/inbv/display.c"
#include "ntos/ex/excallback.c"
#include <hostrt.h>
#include <drivers/bootvid/screenowner.h>

NTSTATUS NTAPI InbvGiveUpScreenMemory(ULONG64 Address, ULONG64 Length) __attribute__((weak));

#define SCREEN 0xE0000000ULL
#define SCREEN_SIZE 0x3000

static NTSTATUS (NTAPI *volatile GiveUpRoutine)(ULONG64, ULONG64) = InbvGiveUpScreenMemory;
static LOADER_PARAMETER_FRAMEBUFFER Screen;
static PVOID DrawsIn;
static NTSTATUS VideoStatus, DriverStatus;
static ULONG VideoCalls, Told;
static BOOLEAN SeenFirmwareScreen, SeenOnScreen;
static INBV_SCREEN_GIVEN_UP LastTold;

/* A named object is found by its name while a handle to it is open, a permanent one always */
typedef struct _TEST_OBJECT
{
    WCHAR Name[64];
    BOOLEAN Named, Permanent;
    ULONG Handles;
    LONG Pointers;
    DECLSPEC_ALIGN(16) UCHAR Body[sizeof(CALLBACK_OBJECT)];
} TEST_OBJECT, *PTEST_OBJECT;

static TEST_OBJECT Objects[16];
static ULONG ObjectCount;
static int CallbackType, DirectoryObject;
PSECURITY_DESCRIPTOR SePublicDefaultSd;

NTSTATUS NTAPI VidSetVirtualFrameBuffer(PVOID Buffer)
{
    VideoCalls++;
    HOST_CHECK_MSG(HostIrql >= DISPATCH_LEVEL, "the boot video driver changes its frame buffer while others can draw");
    if (NT_SUCCESS(VideoStatus))
        DrawsIn = Buffer;
    return VideoStatus;
}

BOOLEAN NTAPI VidQueryFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    *FrameBuffer = Screen;
    return TRUE;
}

NTSTATUS NTAPI ObCreateObjectType(PUNICODE_STRING Name, POBJECT_TYPE_INITIALIZER Initializer, PSECURITY_DESCRIPTOR Descriptor, POBJECT_TYPE *Type)
{
    *Type = (POBJECT_TYPE)&CallbackType;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateDirectoryObject(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    *Handle = &DirectoryObject;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == &DirectoryObject);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObOpenObjectByName(POBJECT_ATTRIBUTES Attributes, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PACCESS_STATE State,
                                  ACCESS_MASK Access, PVOID Context, PHANDLE Handle)
{
    UNICODE_STRING Name;
    ULONG Index;

    for (Index = 0; Index < ObjectCount; Index++)
    {
        RtlInitUnicodeString(&Name, Objects[Index].Name);
        if (Objects[Index].Named && RtlEqualUnicodeString(&Name, Attributes->ObjectName, TRUE))
        {
            Objects[Index].Handles++;
            *Handle = &Objects[Index];
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION Information)
{
    ((PTEST_OBJECT)Handle)->Pointers++;
    *Object = ((PTEST_OBJECT)Handle)->Body;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObCloseHandle(HANDLE Handle, KPROCESSOR_MODE Mode)
{
    PTEST_OBJECT Object = Handle;

    HOST_CHECK(Object->Handles != 0);
    if (--Object->Handles == 0 && !Object->Permanent)
        Object->Named = FALSE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes, KPROCESSOR_MODE Mode, PVOID Context,
                              ULONG Size, ULONG Paged, ULONG NonPaged, PVOID *Body)
{
    PTEST_OBJECT Object = &Objects[ObjectCount++];

    HOST_CHECK(ObjectCount <= RTL_NUMBER_OF(Objects) && Size == sizeof(Object->Body));
    HOST_CHECK(Attributes->ObjectName->Length < sizeof(Object->Name));
    RtlCopyMemory(Object->Name, Attributes->ObjectName->Buffer, Attributes->ObjectName->Length);
    Object->Permanent = (Attributes->Attributes & OBJ_PERMANENT) != 0;
    Object->Pointers = 1;
    *Body = Object->Body;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObInsertObject(PVOID Body, PACCESS_STATE State, ACCESS_MASK Access, ULONG Bias, PVOID *NewBody, PHANDLE Handle)
{
    PTEST_OBJECT Object = CONTAINING_RECORD(Body, TEST_OBJECT, Body);

    Object->Named = TRUE;
    Object->Handles++;
    Object->Pointers++;
    *NewBody = Body;
    *Handle = Object;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Body)
{
    return ++CONTAINING_RECORD(Body, TEST_OBJECT, Body)->Pointers;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Body)
{
    PTEST_OBJECT Object = CONTAINING_RECORD(Body, TEST_OBJECT, Body);

    HOST_CHECK(Object->Pointers != 0);
    return --Object->Pointers;
}

static VOID NTAPI DisplayDriver(PVOID Context, PVOID Argument1, PVOID Argument2)
{
    PINBV_SCREEN_GIVEN_UP GivenUp = Argument1;

    HOST_CHECK(Context == &Told && HostIrql == PASSIVE_LEVEL);
    Told++;
    LastTold = *GivenUp;
    SeenFirmwareScreen = InbvHasValidGopFrameBuffer();
    SeenOnScreen = DrawsIn == NULL;
    if (!NT_SUCCESS(DriverStatus))
        GivenUp->Status = DriverStatus;
}

/* As a display driver does it: by name, long after the system started */
static VOID StartDisplayDriver(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(INBV_SCREEN_GIVEN_UP_CALLBACK);
    OBJECT_ATTRIBUTES Attributes;
    PCALLBACK_OBJECT Callback;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ExCreateCallback(&Callback, &Attributes, FALSE, TRUE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a display driver finds no callback to listen to: 0x%08x", (unsigned)Status);
    if (!NT_SUCCESS(Status))
        return;
    HOST_CHECK(ExRegisterCallback(Callback, DisplayDriver, &Told) != NULL);
    ObfDereferenceObject(Callback);
}

static NTSTATUS GiveUp(ULONG64 Address, ULONG64 Length)
{
    NTSTATUS Status;

    if (GiveUpRoutine == NULL)
        return STATUS_NOT_IMPLEMENTED;
    Status = GiveUpRoutine(Address, Length);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL && InbvLock == 0);
    return Status;
}

static VOID TestElsewhere(VOID)
{
    HOST_CHECK_MSG(GiveUp(SCREEN - 0x1000, 0x1000) == STATUS_SUCCESS, "memory below the screen");
    HOST_CHECK_MSG(GiveUp(SCREEN + SCREEN_SIZE, 0x1000) == STATUS_SUCCESS, "memory above the screen");
    HOST_CHECK_MSG(VideoCalls == 0 && InbvHasValidGopFrameBuffer(), "memory next to the screen took the screen");
    HOST_CHECK_MSG(Told == 2, "display drivers hear of memory that holds no firmware screen, one may show its own there: %u", Told);
}

static VOID TestRefused(VOID)
{
    SIZE_T Frees = HostPoolFrees, Allocations = HostPoolAllocations;

    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(GiveUp(SCREEN, SCREEN_SIZE) == STATUS_INSUFFICIENT_RESOURCES, "no memory for a copy");
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(DrawsIn == NULL && InbvHasValidGopFrameBuffer(), "without memory the screen stays");

    VideoStatus = STATUS_NOT_SUPPORTED;
    HOST_CHECK_MSG(GiveUp(SCREEN, SCREEN_SIZE) == STATUS_NOT_SUPPORTED, "a boot video driver that cannot leave");
    VideoStatus = STATUS_SUCCESS;
    HOST_CHECK_MSG(InbvHasValidGopFrameBuffer(), "a boot video driver that cannot leave keeps the screen");

    DriverStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK_MSG(GiveUp(SCREEN, SCREEN_SIZE) == STATUS_INSUFFICIENT_RESOURCES, "a display driver that cannot leave");
    DriverStatus = STATUS_SUCCESS;
    HOST_CHECK_MSG(DrawsIn == NULL && InbvHasValidGopFrameBuffer(), "a display driver that cannot leave keeps the screen");
    HOST_CHECK_MSG(HostPoolAllocations - Allocations == HostPoolFrees - Frees, "a refusal leaves memory behind");
}

static VOID TestGivenUp(VOID)
{
    static UCHAR Buffer[SCREEN_SIZE];
    INBV_VIRTUAL_FRAME_BUFFER Surface = { Buffer, sizeof(Buffer) }, Small = { Buffer, sizeof(Buffer) - 1 };
    LOADER_PARAMETER_FRAMEBUFFER Info;
    PVOID Copy;

    Told = 0;
    HOST_CHECK_MSG(GiveUp(SCREEN - 0x10000, 0x10001) == STATUS_SUCCESS, "memory that holds the first byte of the screen");
    HOST_CHECK_MSG(Told == 1 && LastTold.Address == SCREEN - 0x10000 && LastTold.Length == 0x10001 && LastTold.Status == STATUS_SUCCESS,
                   "display drivers are told which memory it is");
    HOST_CHECK_MSG(!SeenFirmwareScreen && !SeenOnScreen, "a display driver that starts now would still find the screen");
    Copy = DrawsIn;
    HOST_CHECK_MSG(Copy != NULL, "the boot video driver still draws on the screen");
    HOST_CHECK_MSG(!InbvHasValidGopFrameBuffer() && !InbvGetGopFrameBufferInfo(&Info), "the screen is still offered");

    HOST_CHECK_MSG(InbvSetVirtualFrameBuffer(&Small) == STATUS_BUFFER_TOO_SMALL, "a small surface is taken now");
    HOST_CHECK_MSG(InbvSetVirtualFrameBuffer(&Surface) == STATUS_SUCCESS && DrawsIn == Buffer, "a display driver lends a surface");
    HOST_CHECK_MSG(InbvSetVirtualFrameBuffer(NULL) == STATUS_SUCCESS, "a display driver takes its surface back");
    HOST_CHECK_MSG(DrawsIn != NULL && DrawsIn == Copy, "drawing went back to the screen of the other owner");

    VideoCalls = 0;
    HOST_CHECK_MSG(GiveUp(SCREEN, SCREEN_SIZE) == STATUS_SUCCESS && VideoCalls == 0 && Told == 2, "giving it up again");
}

int main(void)
{
    Screen.FrameBufferBase.QuadPart = SCREEN;
    Screen.FrameBufferSize = SCREEN_SIZE;
    Screen.HorizontalResolution = 64;
    Screen.VerticalResolution = 48;
    InbvBootDriverInstalled = TRUE;

    HOST_CHECK(ExpInitializeCallbacks() && ExpInitializeCallbackObjects());
    HOST_CHECK_MSG(GiveUp(SCREEN - 0x1000, 0x1000) == STATUS_SUCCESS && Told == 0, "without a display driver");
    StartDisplayDriver();

    TestElsewhere();
    TestRefused();
    TestGivenUp();
    return HOST_CHECK_DONE();
}
