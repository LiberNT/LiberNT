/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The miniport registration gate reads only pinned table prefixes and refuses the rest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * Covers DxgkpFullInitDataPrefixSize, DxgkpDodInitDataPrefixSize and
 * DxgkInitDataCoreHasRequiredMembers, then drives the whole
 * DxgkpInitializeMiniport gate through the public DxgkInitialize,
 * DxgkInitializeEx and DxgkInitializeDisplayOnlyDriver entry points.
 * Every prefix literal below is the DXGKP_FIELD_END value the C_ASSERT blocks
 * in drivers/directx/dxgkrnl/adapter.c pin for this tree's
 * sdk/include/ddk/dispmprt.h and sdk/include/psdk/d3dukmdt.h layouts.
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

/* --- host stubs for the driver-object and control-device plumbing the
 * registration path takes from other files of dxgkrnl ------------------- */

static DXGKRNL_MINIPORT_CONTEXT TestContexts[16];
static PDRIVER_OBJECT TestContextOwners[16];
static ULONG TestContextCount;
static DEVICE_OBJECT TestControlDevice;

PVOID
NTAPI
IoGetDriverObjectExtension(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PVOID ClientIdentificationAddress)
{
    ULONG Index;

    (void)ClientIdentificationAddress;
    for (Index = 0; Index < TestContextCount; ++Index)
        if (TestContextOwners[Index] == DriverObject)
            return &TestContexts[Index];
    return NULL;
}

NTSTATUS
NTAPI
IoAllocateDriverObjectExtension(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PVOID ClientIdentificationAddress,
    _In_ ULONG DriverObjectExtensionSize,
    _Out_ PVOID *DriverObjectExtension)
{
    (void)ClientIdentificationAddress;
    HOST_CHECK_MSG(DriverObjectExtensionSize == sizeof(DXGKRNL_MINIPORT_CONTEXT),
                   "gate asked for %u context bytes", (unsigned)DriverObjectExtensionSize);
    *DriverObjectExtension = &TestContexts[TestContextCount];
    TestContextOwners[TestContextCount++] = DriverObject;
    return STATUS_SUCCESS;
}

PVOID
NTAPI
MmGetSystemRoutineAddress(
    _In_ PUNICODE_STRING SystemRoutineName)
{
    (void)SystemRoutineName;
    HOST_CHECK_MSG(FALSE, "registration reached the firmware-type lookup, a fallback name matched");
    return NULL;
}

NTSTATUS
DxgkpEnsureControlDevice(VOID)
{
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT GDxgControlDeviceObject;

/* --- log capture: the strong override replaces hostrt's weak DbgPrintEx,
 * stores the raw format and renders the exact line so both the format
 * string and its arguments get pinned ------------------------------------ */

static CHAR LastFormat[1024];
static CHAR LastLine[2048];
static ULONG LogCount;
static BOOLEAN LogFormatUnsupported;

static SIZE_T
AppendUnicode(
    _Out_writes_bytes_(Remaining) PCHAR Out,
    _In_ SIZE_T Remaining,
    _In_ PCUNICODE_STRING String)
{
    SIZE_T Chars, Index;

    if (String == NULL || String->Buffer == NULL)
        return (SIZE_T)snprintf(Out, Remaining, "(null)");
    Chars = String->Length / sizeof(WCHAR);
    if (Chars > Remaining - 1)
        Chars = Remaining - 1;
    for (Index = 0; Index < Chars; ++Index)
        Out[Index] = (CHAR)String->Buffer[Index];
    if (Chars < Remaining)
        Out[Chars] = '\0';
    return Chars;
}

static BOOLEAN
RenderLog(
    _Out_writes_bytes_(LineSize) PCHAR Line,
    _In_ SIZE_T LineSize,
    _In_ PCSTR Format,
    _In_ va_list Args)
{
    SIZE_T Out = 0;
    int Written;

    while (*Format != '\0') {
        CHAR Spec[32];
        SIZE_T N;
        CHAR Conv;

        if (Out + 1 >= LineSize)
            return FALSE;
        if (*Format != '%') {
            Line[Out++] = *Format++;
            continue;
        }
        Format++;
        if (*Format == '\0')
            return FALSE;
        if (*Format == '%') {
            Line[Out++] = '%';
            Format++;
            continue;
        }
        if (*Format == 'w' && Format[1] == 'Z') {
            Format += 2;
            Out += AppendUnicode(Line + Out, LineSize - Out, va_arg(Args, PCUNICODE_STRING));
            continue;
        }
        N = 0;
        Spec[N++] = '%';
        while (N < 20 && (*Format == '-' || *Format == '+' || *Format == ' ' || *Format == '#' ||
                          (*Format >= '0' && *Format <= '9') || *Format == 'l'))
            Spec[N++] = *Format++;
        Conv = *Format++;
        while (N > 1 && Spec[N - 1] == 'l')
            N--;
        Spec[N++] = Conv;
        Spec[N] = '\0';
        Written = -1;
        switch (Conv) {
        case 'd':
            Written = snprintf(Line + Out, LineSize - Out, Spec, va_arg(Args, int));
            break;
        case 'u': case 'x': case 'X':
            Written = snprintf(Line + Out, LineSize - Out, Spec, va_arg(Args, unsigned int));
            break;
        case 's':
            Written = snprintf(Line + Out, LineSize - Out, Spec, va_arg(Args, PCSTR));
            break;
        case 'p':
            Written = snprintf(Line + Out, LineSize - Out, Spec, va_arg(Args, PVOID));
            break;
        default:
            return FALSE;
        }
        if (Written < 0)
            return FALSE;
        Out += (SIZE_T)Written;
        if (Out >= LineSize)
            Out = LineSize - 1;
    }
    Line[Out] = '\0';
    return TRUE;
}

ULONG __cdecl
DbgPrintEx(
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_ PCSTR Format,
    ...)
{
    va_list Args;

    (void)ComponentId;
    (void)Level;
    LogCount++;
    snprintf(LastFormat, sizeof(LastFormat), "%s", Format);
    va_start(Args, Format);
    LastLine[0] = '\0';
    if (!RenderLog(LastLine, sizeof(LastLine), Format, Args))
        LogFormatUnsupported = TRUE;
    va_end(Args);
    return 0;
}

static VOID
ResetLog(VOID)
{
    LogCount = 0;
    LogFormatUnsupported = FALSE;
    LastFormat[0] = '\0';
    LastLine[0] = '\0';
}

static BOOLEAN
LoggedContains(PCSTR Text)
{
    return LogCount > 0 && strstr(LastLine, Text) != NULL;
}

static BOOLEAN
LoggedEqualsErrorLine(PCSTR Want)
{
    PCSTR Error = LogCount > 0 ? strstr(LastLine, "DXGKRNL: ERROR:") : NULL;

    return Error != NULL && strcmp(Error, Want) == 0;
}

static BOOLEAN
FormatContains(PCSTR Text)
{
    return LogCount > 0 && strstr(LastFormat, Text) != NULL;
}

/* --- synthetic tables --------------------------------------------------- */

static DRIVER_OBJECT Driver;
static DRIVER_EXTENSION DriverExtension;
static WCHAR DriverNameBuffer[] = L"\\Driver\\TestMiniport";
static WCHAR RegistryPathBuffer[] = L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\TestMiniport";
static UNICODE_STRING RegistryPath;

static NTSTATUS APIENTRY DummyAddDevice(PDEVICE_OBJECT PhysicalDeviceObject, PVOID *Context)
{ (void)PhysicalDeviceObject; *Context = NULL; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummyStartDevice(HANDLE Context, PDXGK_START_INFO StartInfo,
                                          PDXGKRNL_INTERFACE DxgkInterface, PULONG NumberOfModifiedPages,
                                          PULONG TargetNumSources)
{ (void)Context; (void)StartInfo; (void)DxgkInterface; (void)TargetNumSources; *NumberOfModifiedPages = 0; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummyStopDevice(HANDLE Context) { (void)Context; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummyRemoveDevice(HANDLE Context) { (void)Context; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummyDispatchIoRequest(HANDLE Context, ULONG VidPnSourceId, PVIDEO_REQUEST_PACKET Packet)
{ (void)Context; (void)VidPnSourceId; (void)Packet; return STATUS_SUCCESS; }
static BOOLEAN APIENTRY DummyInterruptRoutine(HANDLE Context, ULONG Vector) { (void)Context; (void)Vector; return TRUE; }
static VOID APIENTRY DummyDpcRoutine(HANDLE Context) { (void)Context; }
static NTSTATUS APIENTRY DummyQueryChildRelations(HANDLE Context, PDXGK_CHILD_DESCRIPTOR ChildRelations, ULONG Length)
{ (void)Context; (void)ChildRelations; (void)Length; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummyQueryChildStatus(HANDLE Context, PDXGK_CHILD_STATUS Status, BOOLEAN NonDestructiveOnly)
{ (void)Context; (void)Status; (void)NonDestructiveOnly; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummyQueryConnectionChange(HANDLE Context, DXGKARG_QUERYCONNECTIONCHANGE *Args)
{ (void)Context; (void)Args; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummyQueryDeviceDescriptor(HANDLE Context, ULONG Uid, PDXGK_DEVICE_DESCRIPTOR Descriptor)
{ (void)Context; (void)Uid; (void)Descriptor; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DummySetPowerState(HANDLE Context, ULONG DeviceUid, DEVICE_POWER_STATE DevicePowerState,
                                            POWER_ACTION AdapterPowerAction)
{ (void)Context; (void)DeviceUid; (void)DevicePowerState; (void)AdapterPowerAction; return STATUS_SUCCESS; }
static VOID APIENTRY DummyResetDevice(HANDLE Context) { (void)Context; }
static VOID APIENTRY DummyUnload(VOID) { }

static VOID
FillRequiredMembers(
    _Inout_ PDRIVER_INITIALIZATION_DATA Data)
{
    Data->DxgkDdiAddDevice = DummyAddDevice;
    Data->DxgkDdiStartDevice = DummyStartDevice;
    Data->DxgkDdiStopDevice = DummyStopDevice;
    Data->DxgkDdiRemoveDevice = DummyRemoveDevice;
    Data->DxgkDdiDispatchIoRequest = DummyDispatchIoRequest;
    Data->DxgkDdiInterruptRoutine = DummyInterruptRoutine;
    Data->DxgkDdiDpcRoutine = DummyDpcRoutine;
    Data->DxgkDdiQueryChildRelations = DummyQueryChildRelations;
    Data->DxgkDdiQueryChildStatus = DummyQueryChildStatus;
    Data->DxgkDdiQueryDeviceDescriptor = DummyQueryDeviceDescriptor;
    Data->DxgkDdiSetPowerState = DummySetPowerState;
    Data->DxgkDdiResetDevice = DummyResetDevice;
    Data->DxgkDdiUnload = DummyUnload;
}

static VOID
FillTable(
    _Out_ PDRIVER_INITIALIZATION_DATA Data,
    _In_ ULONG Version)
{
    RtlZeroMemory(Data, sizeof(*Data));
    Data->Version = Version;
    FillRequiredMembers(Data);
}

/* --- prefix literals per pointer width, from the C_ASSERT blocks in adapter.c */

#ifdef _WIN64
#define PF_END_NOTIFY_SURPRISE  0x298u
#define PF_END_FORMAT_HISTORY   0x2C8u
#define PF_END_SET_VIDEO_PROT   0x340u
#define PF_END_MON_LINK_INFO    0x370u
#define PF_END_POST_COMP_CAPS   0x408u
#define PF_END_DESTROY_PROT     0x420u
#define PF_END_RESUME_HW        0x480u
#define PF_END_TRACKED_POWER    0x4A8u
#define PF_END_RESERVED3        0x4C8u
#define PF_END_CTRL_INTERRUPT3  0x4D0u
#define PF_END_INTR_TARGET      0x4F0u
#define PF_END_CANCEL_FLIPS     0x510u
#define PF_END_RESERVED4        0x560u
#define PF_END_RESET_DISPLAY    0x608u
#define PF_DOD_END_NOTIFY       0x148u
#define PF_DOD_END_RUNTIME      0x150u
#else
#define PF_END_NOTIFY_SURPRISE  0x14Cu
#define PF_END_FORMAT_HISTORY   0x164u
#define PF_END_SET_VIDEO_PROT   0x1A0u
#define PF_END_MON_LINK_INFO    0x1B8u
#define PF_END_POST_COMP_CAPS   0x204u
#define PF_END_DESTROY_PROT     0x210u
#define PF_END_RESUME_HW        0x240u
#define PF_END_TRACKED_POWER    0x254u
#define PF_END_RESERVED3        0x264u
#define PF_END_CTRL_INTERRUPT3  0x268u
#define PF_END_INTR_TARGET      0x278u
#define PF_END_CANCEL_FLIPS     0x288u
#define PF_END_RESERVED4        0x2B0u
#define PF_END_RESET_DISPLAY    0x304u
#define PF_DOD_END_NOTIFY       0xA4u
#define PF_DOD_END_RUNTIME      0xA8u
#endif

/* The prefix chain stops at the newest tail this build imported; higher
 * declared versions are capped there (see the #if ladder in adapter.c). */
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_2)
#define FULL_CEILING PF_END_RESET_DISPLAY
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_1)
#define FULL_CEILING PF_END_RESERVED4
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_0)
#define FULL_CEILING PF_END_CANCEL_FLIPS
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_9)
#define FULL_CEILING PF_END_INTR_TARGET
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_7)
#define FULL_CEILING PF_END_CTRL_INTERRUPT3
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_6)
#define FULL_CEILING PF_END_RESERVED3
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_5)
#define FULL_CEILING PF_END_TRACKED_POWER
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_4)
#define FULL_CEILING PF_END_RESUME_HW
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_3)
#define FULL_CEILING PF_END_DESTROY_PROT
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_2)
#define FULL_CEILING PF_END_POST_COMP_CAPS
#elif (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
#define FULL_CEILING PF_END_MON_LINK_INFO
#else
#define FULL_CEILING PF_END_SET_VIDEO_PROT
#endif

typedef struct { ULONG Selector; ULONG Level; ULONG Prefix; } GATE_CASE;

static const GATE_CASE FullPrefixCases[] =
{
    {0x1052, 1000, PF_END_NOTIFY_SURPRISE},
    {0x1053, 1000, PF_END_NOTIFY_SURPRISE},
    {0x2005, 1105, PF_END_NOTIFY_SURPRISE},
    {0x300E, 1200, PF_END_NOTIFY_SURPRISE},
    {0x4002, 1300, PF_END_FORMAT_HISTORY},
    {DXGKDDI_INTERFACE_VERSION_WDDM1_3_PATH_INDEPENDENT_ROTATION, 1300, PF_END_FORMAT_HISTORY},
    {0x5020, 2000, PF_END_SET_VIDEO_PROT},
    {0x5022, 2000, PF_END_SET_VIDEO_PROT},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_0, 2000, PF_END_SET_VIDEO_PROT},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_1, 2100, PF_END_MON_LINK_INFO},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_1_5, 2100, PF_END_MON_LINK_INFO},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_1_6, 2100, PF_END_MON_LINK_INFO},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_2, 2200, PF_END_POST_COMP_CAPS},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_3, 2300, PF_END_DESTROY_PROT},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_4, 2400, PF_END_RESUME_HW},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_5, 2500, PF_END_TRACKED_POWER},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_6, 2600, PF_END_RESERVED3},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_7, 2700, PF_END_CTRL_INTERRUPT3},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_8, 2800, PF_END_CTRL_INTERRUPT3},
    {DXGKDDI_INTERFACE_VERSION_WDDM2_9, 2900, PF_END_INTR_TARGET},
    {0xF000, 3000, PF_END_CANCEL_FLIPS},
    {DXGKDDI_INTERFACE_VERSION_WDDM3_0, 3000, PF_END_CANCEL_FLIPS},
    {DXGKDDI_INTERFACE_VERSION_WDDM3_1, 3100, PF_END_RESERVED4},
    {0x11005, 3200, PF_END_RESET_DISPLAY},
    {DXGKDDI_INTERFACE_VERSION_WDDM3_2, 3200, PF_END_RESET_DISPLAY},
    {0x11008, 3200, PF_END_RESET_DISPLAY},
};

static VOID
TestPrefixTables(VOID)
{
    ULONG Index;
    ULONG LastPrefix = 0;
    ULONG LastLevel = 1200;
    static const ULONG DodBelow20[] = {0x1052, 0x2005, 0x300E, 0x4002, 0x4003};
    static const ULONG DodFrom20[] = {0x5020, 0x5023, 0x6003, 0x6011, 0x700A, 0x8001, 0x9006, 0xA00B,
                                      0xB004, 0xC004, 0xD001, 0xE003, 0xF000, 0xF003, 0x10004, 0x11007, 0x11008};
    static const ULONG UnknownSelectors[] = {0x0000, 0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000,
                                             0x7000, 0x8000, 0x9000, 0xA000, 0xB000, 0xC000, 0xD000,
                                             0xE000, 0xF001, 0x11000, 0x11006, 0x20000, 0xFFFFFFFF};

    for (Index = 0; Index < RTL_NUMBER_OF(FullPrefixCases); ++Index) {
        ULONG Selector = FullPrefixCases[Index].Selector;
        ULONG Level = FullPrefixCases[Index].Level;
        ULONG Prefix = FullPrefixCases[Index].Prefix;
        ULONG Want = Prefix > FULL_CEILING ? (ULONG)FULL_CEILING : Prefix;
        ULONG Got = DxgkpFullInitDataPrefixSize(Selector);

        HOST_CHECK_MSG(Got == Want, "0x%04X: full prefix 0x%X, want 0x%X", (unsigned)Selector, (unsigned)Got, (unsigned)Want);
        HOST_CHECK_MSG(DxgkCapsCoreInterfaceVersionToLevel(Selector) == Level,
                       "0x%04X: level %u, want %u", (unsigned)Selector,
                       (unsigned)DxgkCapsCoreInterfaceVersionToLevel(Selector), (unsigned)Level);
        if (Level >= 1200) {
            HOST_CHECK_MSG(Prefix >= LastPrefix, "0x%04X: prefix chain not monotonic", (unsigned)Selector);
            HOST_CHECK_MSG(Level >= LastLevel, "0x%04X: case table not ascending", (unsigned)Selector);
            LastPrefix = Prefix;
            LastLevel = Level;
        }
    }

    for (Index = 0; Index < RTL_NUMBER_OF(DodBelow20); ++Index) {
        ULONG Got = DxgkpDodInitDataPrefixSize(DodBelow20[Index]);
        HOST_CHECK_MSG(Got == PF_DOD_END_NOTIFY, "DOD 0x%04X: prefix 0x%X, want 0x%X",
                       (unsigned)DodBelow20[Index], (unsigned)Got, (unsigned)PF_DOD_END_NOTIFY);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(DodFrom20); ++Index) {
        ULONG Got = DxgkpDodInitDataPrefixSize(DodFrom20[Index]);
        HOST_CHECK_MSG(Got == PF_DOD_END_RUNTIME, "DOD 0x%04X: prefix 0x%X, want 0x%X",
                       (unsigned)DodFrom20[Index], (unsigned)Got, (unsigned)PF_DOD_END_RUNTIME);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(UnknownSelectors); ++Index) {
        ULONG Selector = UnknownSelectors[Index];
        ULONG Level = DxgkCapsCoreInterfaceVersionToLevel(Selector);

        HOST_CHECK_MSG(Level == 0, "0x%08X resolved to level %u", (unsigned)Selector, (unsigned)Level);
        /* An unknown selector falls through the whole chain to the 1.2 end;
         * the gate refuses the registration before that prefix is used. */
        HOST_CHECK_MSG(DxgkpFullInitDataPrefixSize(Selector) == PF_END_NOTIFY_SURPRISE,
                       "unknown 0x%08X: full prefix 0x%X, want 0x%X", (unsigned)Selector,
                       (unsigned)DxgkpFullInitDataPrefixSize(Selector), (unsigned)PF_END_NOTIFY_SURPRISE);
        HOST_CHECK_MSG(DxgkpDodInitDataPrefixSize(Selector) == PF_DOD_END_NOTIFY,
                       "unknown 0x%08X: DOD prefix 0x%X, want 0x%X", (unsigned)Selector,
                       (unsigned)DxgkpDodInitDataPrefixSize(Selector), (unsigned)PF_DOD_END_NOTIFY);
    }

    /* Family bases: published ones map, unpublished ones stay unknown. */
    HOST_CHECK(DxgkCapsCoreInterfaceVersionToLevel(0xF000) == DXGK_CAPS_CORE_LEVEL_WDDM_3_0);
    HOST_CHECK(DxgkCapsCoreInterfaceVersionToLevel(0xF003) == DXGK_CAPS_CORE_LEVEL_WDDM_3_0);
    HOST_CHECK(DxgkCapsCoreInterfaceVersionToLevel(0x7000) == 0);
    HOST_CHECK(DxgkCapsCoreInterfaceVersionToLevel(0x11000) == 0);
}

/* --- DxgkInitDataCoreHasRequiredMembers truth table --------------------- */

static VOID
TestRequiredMembers(VOID)
{
    DRIVER_INITIALIZATION_DATA Data;
    ULONG Size = DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiNotifySurpriseRemoval);

    FillTable(&Data, 0x300E);
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == TRUE);

    Data.DxgkDdiAddDevice = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiStartDevice = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiStopDevice = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiRemoveDevice = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiDispatchIoRequest = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiInterruptRoutine = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiDpcRoutine = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiQueryChildRelations = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiQueryDeviceDescriptor = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiSetPowerState = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiResetDevice = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    FillRequiredMembers(&Data);
    Data.DxgkDdiUnload = NULL;
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);

    /* QueryChildStatus is substituted by QueryConnectionChange only when the
     * size reaches that field; below it a missing child status cannot be saved. */
    FillRequiredMembers(&Data);
    Data.DxgkDdiQueryChildStatus = NULL;
    Data.DxgkDdiQueryConnectionChange = DummyQueryConnectionChange;
    HOST_CHECK_MSG(Size < RTL_SIZEOF_THROUGH_FIELD(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryConnectionChange),
                   "test premise: the 1.2 prefix stops before the connection-change field");
    HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, Size) == FALSE);
    {
        ULONG SizeToConnection =
            DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryConnectionChange);

        HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, SizeToConnection) == TRUE);
        Data.DxgkDdiQueryConnectionChange = NULL;
        HOST_CHECK(DxgkInitDataCoreHasRequiredMembers(&Data, SizeToConnection) == FALSE);
    }
    FillRequiredMembers(&Data);
}

/* --- end-to-end gate refusals ------------------------------------------- */

static NTSTATUS
CallGate(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING Registry,
    _In_ ULONG Size,
    _In_ PDRIVER_INITIALIZATION_DATA Data,
    _In_ BOOLEAN UseDodLayout)
{
    ResetLog();
    return DxgkpInitializeMiniport(DriverObject, Registry, Size, Data, UseDodLayout);
}

static VOID
TestGateRefusals(VOID)
{
    DRIVER_INITIALIZATION_DATA Data;
    CHAR Want[512];
    NTSTATUS Status;

    /* NULL arguments refuse before anything else, and without any log. */
    ResetLog();
    HOST_CHECK(DxgkInitializeEx(NULL, &RegistryPath, 0x608, &Data) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkInitializeEx(&Driver, NULL, 0x608, &Data) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkInitializeEx(&Driver, &RegistryPath, 0x608, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkInitialize(&Driver, &RegistryPath, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(DxgkInitializeDisplayOnlyDriver(&Driver, &RegistryPath, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK_MSG(LogCount == 0, "%u log lines for the NULL refusals", (unsigned)LogCount);

    /* Malformed registry UNICODE_STRINGs refuse with no log. */
    {
        UNICODE_STRING Odd;
        WCHAR Buffer[8];

        Odd.Buffer = Buffer; Odd.Length = 3; Odd.MaximumLength = sizeof(Buffer);
        HOST_CHECK(CallGate(&Driver, &Odd, 0x608, &Data, FALSE) == STATUS_INVALID_PARAMETER);

        Odd.Length = sizeof(Buffer) + 2; Odd.MaximumLength = sizeof(Buffer);
        HOST_CHECK(CallGate(&Driver, &Odd, 0x608, &Data, FALSE) == STATUS_INVALID_PARAMETER);

        Odd.Buffer = NULL; Odd.Length = 4; Odd.MaximumLength = 2;
        HOST_CHECK(CallGate(&Driver, &Odd, 0x608, &Data, FALSE) == STATUS_INVALID_PARAMETER);

        Odd.Buffer = NULL; Odd.Length = 4; Odd.MaximumLength = 8;
        HOST_CHECK(CallGate(&Driver, &Odd, 0x608, &Data, FALSE) == STATUS_INVALID_PARAMETER);
        HOST_CHECK(LogCount == 0);
    }

    /* A size that cannot even hold Version. */
    FillTable(&Data, 0x300E);
    Status = CallGate(&Driver, &RegistryPath, DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, Version) - 1, &Data, FALSE);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
    HOST_CHECK(FormatContains("DriverInitDataSize %lu too small"));
    snprintf(Want, sizeof(Want), "DriverInitDataSize %lu too small",
             (unsigned long)(DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, Version) - 1));
    HOST_CHECK_MSG(LoggedContains(Want), "line: %s", LastLine);

    /* Unknown selectors refuse with the enriched line, both layouts. */
    FillTable(&Data, 0x7000);
    Status = CallGate(&Driver, &RegistryPath, DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiResetDisplayEngine), &Data, FALSE);
    HOST_CHECK(Status == STATUS_REVISION_MISMATCH);
    HOST_CHECK(FormatContains("DxgkpInitializeMiniport: unknown DDI selector 0x%lX (driver %wZ Size=%lu Layout=%s)"));
    snprintf(Want, sizeof(Want),
             "DXGKRNL: ERROR: DxgkpInitializeMiniport: unknown DDI selector 0x7000 (driver \\Driver\\TestMiniport"
             " Size=%lu Layout=full)\n",
             (unsigned long)DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiResetDisplayEngine));
    HOST_CHECK_MSG(LoggedEqualsErrorLine(Want), "rendered: %s", LastLine);
    HOST_CHECK(!LogFormatUnsupported);

    {
        KMDDOD_INITIALIZATION_DATA Dod;

        RtlZeroMemory(&Dod, sizeof(Dod));
        Dod.Version = 0x11000;
        Status = CallGate(&Driver, &RegistryPath,
                          DXGKP_FIELD_END(KMDDOD_INITIALIZATION_DATA, DxgkDdiPowerRuntimeSetDeviceHandle),
                          (PDRIVER_INITIALIZATION_DATA)(PVOID)&Dod, TRUE);
        HOST_CHECK(Status == STATUS_REVISION_MISMATCH);
        snprintf(Want, sizeof(Want),
                 "DxgkpInitializeMiniport: unknown DDI selector 0x11000 (driver \\Driver\\TestMiniport Size=%lu Layout=DOD)",
                 (unsigned long)DXGKP_FIELD_END(KMDDOD_INITIALIZATION_DATA, DxgkDdiPowerRuntimeSetDeviceHandle));
        HOST_CHECK_MSG(LoggedContains(Want), "line: %s", LastLine);
    }

    /* Known selectors below the accepted range: 1.0 and 1.1. */
    FillTable(&Data, 0x1052);
    Status = CallGate(&Driver, &RegistryPath, DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiResetDisplayEngine), &Data, FALSE);
    HOST_CHECK(Status == STATUS_REVISION_MISMATCH);
    HOST_CHECK(FormatContains("DDI selector 0x%lX level %lu is outside the Win11 miniport range %lu..%lu"));
    snprintf(Want, sizeof(Want),
             "DxgkpInitializeMiniport: DDI selector 0x1052 level %lu is outside the Win11 miniport range %lu..%lu",
             (unsigned long)DXGK_CAPS_CORE_LEVEL_WDDM_1_0,
             (unsigned long)DXGK_CAPS_CORE_LEVEL_WDDM_1_2,
             (unsigned long)LIBERNT_WDDM_TARGET_LEVEL);
    HOST_CHECK_MSG(LoggedContains(Want), "line: %s", LastLine);

    FillTable(&Data, 0x2005);
    Status = CallGate(&Driver, &RegistryPath, PF_END_RESET_DISPLAY, &Data, FALSE);
    HOST_CHECK(Status == STATUS_REVISION_MISMATCH);
    snprintf(Want, sizeof(Want), "level %lu is outside", (unsigned long)DXGK_CAPS_CORE_LEVEL_WDDM_1_1);
    HOST_CHECK_MSG(LoggedContains(Want), "line: %s", LastLine);

    /* Sizes below the declared version's prefix refuse as INVALID_PARAMETER. */
    FillTable(&Data, 0xF000);
    Status = CallGate(&Driver, &RegistryPath, DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiCancelFlips) - 8, &Data, FALSE);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
    HOST_CHECK(FormatContains("%s table size %lu is smaller than version 0x%lX prefix %lu"));
    snprintf(Want, sizeof(Want),
             "DxgkpInitializeMiniport: full table size %lu is smaller than version 0xF000 prefix %lu",
             (unsigned long)(DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiCancelFlips) - 8),
             (unsigned long)DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiCancelFlips));
    HOST_CHECK_MSG(LoggedContains(Want), "line: %s", LastLine);

    Status = CallGate(&Driver, &RegistryPath, DXGKP_FIELD_END(KMDDOD_INITIALIZATION_DATA, DxgkDdiNotifySurpriseRemoval) - 8, &Data, TRUE);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
    snprintf(Want, sizeof(Want),
             "DxgkpInitializeMiniport: DOD table size %lu is smaller than version 0xF000 prefix %lu",
             (unsigned long)(DXGKP_FIELD_END(KMDDOD_INITIALIZATION_DATA, DxgkDdiNotifySurpriseRemoval) - 8),
             (unsigned long)DxgkpDodInitDataPrefixSize(0xF000));
    HOST_CHECK_MSG(LoggedContains(Want), "line: %s", LastLine);

    /* Full tables missing mandatory members. */
    FillTable(&Data, DXGKDDI_INTERFACE_VERSION_WDDM3_2);
    Data.DxgkDdiStartDevice = NULL;
    Status = CallGate(&Driver, &RegistryPath, DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiResetDisplayEngine), &Data, FALSE);
    HOST_CHECK(Status == STATUS_REVISION_MISMATCH);
    HOST_CHECK(FormatContains("a member every full miniport must supply is missing"));
    HOST_CHECK(LoggedContains("DxgkpInitializeMiniport: a member every full miniport must supply is missing"));
    HOST_CHECK(!LogFormatUnsupported);

    /* In the full layout the connection-change substitution applies as well. */
    FillRequiredMembers(&Data);
    Data.DxgkDdiQueryChildStatus = NULL;
    Data.DxgkDdiQueryConnectionChange = DummyQueryConnectionChange;
    Status = CallGate(&Driver, &RegistryPath, DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiResetDisplayEngine), &Data, FALSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "connection change accepted in the full table: 0x%08X", (unsigned)Status);
    HOST_CHECK(DxgkUnInitialize(&Driver) == STATUS_SUCCESS);

    /* DOD layout missing one lifecycle callback refuses as INVALID_PARAMETER. */
    {
        KMDDOD_INITIALIZATION_DATA Dod;

        RtlZeroMemory(&Dod, sizeof(Dod));
        Dod.Version = DXGKDDI_INTERFACE_VERSION_WDDM3_2;
        FillRequiredMembers((PDRIVER_INITIALIZATION_DATA)(PVOID)&Dod);
        Dod.DxgkDdiRemoveDevice = NULL;
        Status = CallGate(&Driver, &RegistryPath,
                          DXGKP_FIELD_END(KMDDOD_INITIALIZATION_DATA, DxgkDdiPowerRuntimeSetDeviceHandle),
                          (PDRIVER_INITIALIZATION_DATA)(PVOID)&Dod, TRUE);
        HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
        HOST_CHECK(FormatContains("mandatory lifecycle callback missing (AddDevice=%p StartDevice=%p StopDevice=%p RemoveDevice=%p)"));
        HOST_CHECK(LoggedContains("DxgkpInitializeMiniport: mandatory lifecycle callback missing"));
        HOST_CHECK(!LogFormatUnsupported);
    }
}

/* --- accepted registrations through every level of the table ----------- */

static VOID
TestGateAccepts(VOID)
{
    DRIVER_INITIALIZATION_DATA Data;
    PDXGKRNL_MINIPORT_CONTEXT MpCtx;
    NTSTATUS Status;
    ULONG Index;
    ULONG Accepted = 0;

    for (Index = 0; Index < RTL_NUMBER_OF(FullPrefixCases); ++Index) {
        ULONG Selector = FullPrefixCases[Index].Selector;
        ULONG Level = FullPrefixCases[Index].Level;
        ULONG Prefix = FullPrefixCases[Index].Prefix;

        if (Level < DXGK_CAPS_CORE_LEVEL_WDDM_1_2 ||
            Level > LIBERNT_WDDM_TARGET_LEVEL ||
            Level > DXGKP_FULL_INIT_DATA_MAX_LEVEL) {
            /* Below the range already pinned as refused; the ceiling case is
             * unreachable while dxgkrnl and its surface match, so skip it. */
            continue;
        }

        /* Re-registering the same driver after each uninitialize exercises
         * the empty-context reuse path without needing a new slot. */
        FillTable(&Data, Selector);
        ResetLog();
        Status = DxgkInitializeEx(&Driver, &RegistryPath, Prefix, &Data);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "0x%04X at prefix %lu: 0x%08X",
                       (unsigned)Selector, (unsigned long)Prefix, (unsigned)Status);
        HOST_CHECK(LogCount == 0);
        MpCtx = IoGetDriverObjectExtension(&Driver, &g_MiniportContextClientId);
        HOST_CHECK(MpCtx != NULL);
        if (MpCtx != NULL) {
            HOST_CHECK_MSG(MpCtx->InitDataSize == Prefix, "0x%04X captured %u bytes",
                           (unsigned)Selector, (unsigned)MpCtx->InitDataSize);
            HOST_CHECK(MpCtx->RegistrationState == DxgkMiniportRegistrationRegistered);
            HOST_CHECK(MpCtx->UseDodLayout == FALSE);
            HOST_CHECK(MpCtx->IsDisplayOnlyDriver == FALSE);
            HOST_CHECK(MpCtx->InitData.s.Version == Selector);
            HOST_CHECK(MpCtx->InitData.s.DxgkDdiAddDevice == DummyAddDevice);
        }
        HOST_CHECK(DxgkUnInitialize(&Driver) == STATUS_SUCCESS);
        Accepted++;
    }
    /* 1.2 through the ceiling, without counting the duplicate selectors. */
    HOST_CHECK_MSG(Accepted >= 20, "only %u accepted levels exercised", (unsigned)Accepted);
}

/* --- the wrapper-derived sizes, the collision and reuse lifecycle ------ */

static VOID
TestRegistrationLifecycle(VOID)
{
    DRIVER_INITIALIZATION_DATA Data;
    PDXGKRNL_MINIPORT_CONTEXT MpCtx;
    NTSTATUS Status;

    /* The size-less full wrapper derives the prefix from the version. */
    FillTable(&Data, 0x300E);
    ResetLog();
    Status = DxgkInitialize(&Driver, &RegistryPath, &Data);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "DxgkInitialize 1.2: 0x%08X", (unsigned)Status);
    MpCtx = IoGetDriverObjectExtension(&Driver, &g_MiniportContextClientId);
    HOST_CHECK(MpCtx != NULL);
    HOST_CHECK(MpCtx->InitDataSize == DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiNotifySurpriseRemoval));

    /* Re-registering a live miniport collides on its extension. */
    Status = DxgkInitializeEx(&Driver, &RegistryPath, PF_END_RESET_DISPLAY, &Data);
    HOST_CHECK(Status == STATUS_OBJECT_NAME_COLLISION);

    /* Un-initialize empties the payload, and the extension is reusable. */
    HOST_CHECK(DxgkUnInitialize(&Driver) == STATUS_SUCCESS);
    HOST_CHECK(MpCtx->RegistrationState == DxgkMiniportRegistrationEmpty);
    HOST_CHECK(MpCtx->InitDataSize == 0);
    HOST_CHECK(MpCtx->InitData.s.Version == 0);
    HOST_CHECK(MpCtx->RegistryPath.Buffer == NULL);

    FillTable(&Data, DXGKDDI_INTERFACE_VERSION_WDDM3_2);
    Status = DxgkInitializeEx(&Driver, &RegistryPath, PF_END_RESET_DISPLAY, &Data);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "re-register after uninitialize: 0x%08X", (unsigned)Status);
    HOST_CHECK(MpCtx->InitDataSize == PF_END_RESET_DISPLAY);
    HOST_CHECK(MpCtx->RegistryPath.Length == RegistryPath.Length);
    HOST_CHECK(MpCtx->RegistryPath.MaximumLength == RegistryPath.Length + sizeof(WCHAR));
    HOST_CHECK(MpCtx->RegistryPath.Buffer != NULL);
    HOST_CHECK(MpCtx->RegistryPath.Buffer[RegistryPath.Length / sizeof(WCHAR)] == L'\0');

    /* The driver object got the dxgkrnl hooks. */
    HOST_CHECK(DriverExtension.AddDevice == DxgkpAddDevice);
    HOST_CHECK(Driver.DriverUnload == DxgkpDriverUnload);
    HOST_CHECK(Driver.MajorFunction[IRP_MJ_PNP] == DxgkpMiniportPnpDispatch);
    HOST_CHECK(Driver.MajorFunction[IRP_MJ_POWER] == DxgkpMiniportPowerDispatch);

    /* A busy miniport refuses teardown and stays registered. */
    MpCtx->AdapterCount = 1;
    ResetLog();
    Status = DxgkUnInitialize(&Driver);
    HOST_CHECK(Status == STATUS_DEVICE_BUSY);
    HOST_CHECK(MpCtx->RegistrationState == DxgkMiniportRegistrationRegistered);
    HOST_CHECK(LoggedContains("DxgkUnInitialize: refusing cleanup because the miniport still owns an adapter"));
    MpCtx->AdapterCount = 0;
    HOST_CHECK(DxgkUnInitialize(&Driver) == STATUS_SUCCESS);
    HOST_CHECK(DxgkUnInitialize(NULL) == STATUS_INVALID_PARAMETER);

    /* The size-less wrapper refuses an unknown version at the gate. */
    FillTable(&Data, 0x7000);
    ResetLog();
    Status = DxgkInitialize(&Driver, &RegistryPath, &Data);
    HOST_CHECK(Status == STATUS_REVISION_MISMATCH);
    HOST_CHECK(LoggedContains("DxgkpInitializeMiniport: unknown DDI selector 0x7000"));
}

static VOID
TestDodPath(VOID)
{
    KMDDOD_INITIALIZATION_DATA Dod;
    PDXGKRNL_MINIPORT_CONTEXT MpCtx;
    NTSTATUS Status;

    /* DOD at 1.2 enters through the public wrapper with the derived prefix. */
    RtlZeroMemory(&Dod, sizeof(Dod));
    Dod.Version = 0x300E;
    FillRequiredMembers((PDRIVER_INITIALIZATION_DATA)(PVOID)&Dod);
    ResetLog();
    Status = DxgkInitializeDisplayOnlyDriver(&Driver, &RegistryPath, &Dod);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "DOD 1.2: 0x%08X", (unsigned)Status);
    MpCtx = IoGetDriverObjectExtension(&Driver, &g_MiniportContextClientId);
    HOST_CHECK(MpCtx != NULL);
    HOST_CHECK(MpCtx->UseDodLayout == TRUE);
    HOST_CHECK(MpCtx->IsDisplayOnlyDriver == TRUE);
    HOST_CHECK(MpCtx->InitDataSize == DXGKP_FIELD_END(KMDDOD_INITIALIZATION_DATA, DxgkDdiNotifySurpriseRemoval));
    HOST_CHECK(DxgkUnInitialize(&Driver) == STATUS_SUCCESS);

    /* DOD at 3.2 takes the runtime-handle tail (the same derived size). */
    Dod.Version = DXGKDDI_INTERFACE_VERSION_WDDM3_2;
    Status = DxgkInitializeDisplayOnlyDriver(&Driver, &RegistryPath, &Dod);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "DOD 3.2: 0x%08X", (unsigned)Status);
    HOST_CHECK(MpCtx->InitDataSize == DXGKP_FIELD_END(KMDDOD_INITIALIZATION_DATA, DxgkDdiPowerRuntimeSetDeviceHandle));
    HOST_CHECK(MpCtx->InitData.dod.Version == DXGKDDI_INTERFACE_VERSION_WDDM3_2);

    /* The wrapper never infers DOD from a byte count: registering the same
     * table through DxgkInitializeEx reads it as the full layout instead. */
    Status = DxgkInitializeEx(&Driver, &RegistryPath, DXGKP_FIELD_END(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryAdapterInfo),
                              (PDRIVER_INITIALIZATION_DATA)(PVOID)&Dod);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "full layout over a DOD table: 0x%08X", (unsigned)Status);
    HOST_CHECK(DxgkUnInitialize(&Driver) == STATUS_SUCCESS);
}

int
main(VOID)
{
    /* Arm the gate: the global-init fast path, a real mutex, and a control
     * device for the check the registration makes. */
    DxgkpInitialized = 2;
    DxgkpInitializationStatus = STATUS_SUCCESS;
    KeInitializeMutex(&g_MiniportRegistrationMutex, 0);
    GDxgControlDeviceObject = &TestControlDevice;

    RtlInitUnicodeString(&Driver.DriverName, DriverNameBuffer);
    Driver.DriverExtension = &DriverExtension;
    RtlInitUnicodeString(&RegistryPath, RegistryPathBuffer);

    TestPrefixTables();
    TestRequiredMembers();
    TestGateRefusals();
    TestGateAccepts();
    TestRegistrationLifecycle();
    TestDodPath();

    return HOST_CHECK_DONE();
}
