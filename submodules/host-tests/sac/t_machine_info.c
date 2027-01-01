/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console driver describes the machine from what it can read, and gives all memory back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/registry.c"
#include "drivers/sac/driver/machine.c"
#include "sacstubs.h"

#define SETUP_KEY SYSTEM_KEY L"Setup"
#define NAME_KEY SYSTEM_KEY L"CurrentControlSet\\Control\\ComputerName\\ComputerName"
#define ENVIRONMENT_KEY SYSTEM_KEY L"CurrentControlSet\\Control\\Session Manager\\Environment"

#define GUID_TEXT L"00112233-4455-6677-8899-aabbccddeeff"
#define TAIL_ELEMENTS L"<os-version>10.0</os-version>\r\n<os-build-number>26100</os-build-number>\r\n"

static ULONG Suite, NoSetup, InSetup = 1;
static USHORT ServicePack;
static BOOLEAN GuidMissing, VersionFails, MessagesMissing;
static UCHAR BlueScreen[1024];
static SIZE_T BlueScreenSize;
static NTSTATUS BlueScreenStatus;

PWCHAR NTAPI GetMessage(ULONG MessageIndex)
{
    if (MessagesMissing)
        return NULL;
    switch (MessageIndex)
    {
        case SAC_UNINITIALIZED_MSG: return L"not yet";
        case SAC_NO_DATA_MSG: return L"None";
        case SAC_DATACENTER_SUITE_MSG: return L"Datacenter";
        case SAC_EMBEDDED_SUITE_MSG: return L"Embedded";
        case SAC_ENTERPRISE_SUITE_MSG: return L"Enterprise";
        case SAC_NO_SUITE_MSG: return L"Plain";
    }
    HOST_CHECK_MSG(FALSE, "message %u was asked for", MessageIndex);
    return NULL;
}

BOOLEAN NTAPI ExVerifySuite(SUITE_TYPE SuiteType)
{
    return (Suite >> SuiteType) & 1;
}

NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW Information)
{
    PRTL_OSVERSIONINFOEXW Version = (PRTL_OSVERSIONINFOEXW)Information;

    HOST_CHECK(Version->dwOSVersionInfoSize == sizeof(*Version));
    Version->dwMajorVersion = 10;
    Version->dwMinorVersion = 0;
    Version->dwBuildNumber = 26100;
    Version->wServicePackMajor = ServicePack;
    Version->wServicePackMinor = ServicePack ? 1 : 0;
    return VersionFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

NTSTATUS NTAPI HeadlessDispatch(HEADLESS_CMD Command, PVOID InputBuffer, SIZE_T InputBufferSize, PVOID OutputBuffer,
                                PSIZE_T OutputBufferSize)
{
    static const GUID Guid = { 0x00112233, 0x4455, 0x6677, { 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff } };

    if (Command == HeadlessCmdQueryGUID)
    {
        HOST_CHECK(*OutputBufferSize == sizeof(Guid));
        if (GuidMissing)
            return STATUS_UNSUCCESSFUL;
        memcpy(OutputBuffer, &Guid, sizeof(Guid));
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Command == HeadlessCmdSetBlueScreenData && InputBufferSize <= sizeof(BlueScreen));
    memcpy(BlueScreen, InputBuffer, InputBufferSize);
    BlueScreenSize = InputBufferSize;
    return BlueScreenStatus;
}

static VOID SetText(PCWSTR Key, PCWSTR Name, PCWSTR Text)
{
    SetValue(Key, Name, REG_SZ, Text, Text ? (ULONG)((wcslen(Text) + 1) * sizeof(WCHAR)) : 0);
}

static VOID Machine(ULONG Fail)
{
    ResetStubs(Fail);
    memset(Registry, 0, sizeof(Registry));
    Suite = 0;
    ServicePack = 0;
    GuidMissing = VersionFails = MessagesMissing = FALSE;
    BlueScreenStatus = STATUS_SUCCESS;
    SetValue(SETUP_KEY, L"SystemSetupInProgress", REG_DWORD, &NoSetup, sizeof(NoSetup));
    SetText(NAME_KEY, L"ComputerName", L"HOST");
    SetText(ENVIRONMENT_KEY, L"PROCESSOR_ARCHITECTURE", L"AMD64");
}

static VOID CheckXml(PCWSTR Expected, PCSTR What)
{
    PWCHAR Xml = NULL;

    InitializeMachineInformation();
    HOST_CHECK_MSG(TranslateMachineInformationXML(&Xml, NULL) == STATUS_SUCCESS, "%s", What);
    HOST_CHECK_MSG(Xml && !wcscmp(Xml, Expected), "%s: the description is wrong", What);
    if (Xml)
        SacFreePool(Xml);
    FreeMachineInformation();
    HOST_CHECK_MSG(Blocks == 0, "%s: %u blocks left", What, Blocks);
    HOST_CHECK_MSG(OpenKeys == 0, "%s: %u keys left open", What, OpenKeys);
}

static VOID Complete(VOID)
{
    Machine(0);
    CheckXml(L"<machine-info>\r\n<name>HOST</name>\r\n<guid>" GUID_TEXT L"</guid>\r\n"
             L"<processor-architecture>AMD64</processor-architecture>\r\n" TAIL_ELEMENTS
             L"<os-product>Plain</os-product>\r\n<os-service-pack>None</os-service-pack>\r\n</machine-info>\r\n",
             "complete");
    HOST_CHECK_MSG(!(KeyAccess & KEY_SET_VALUE), "keys were opened for writing to read them");
}

static VOID SetupInProgress(VOID)
{
    Machine(0);
    GuidMissing = TRUE;
    ServicePack = 2;
    Suite = 1 << DataCenter;
    SetValue(SETUP_KEY, L"SystemSetupInProgress", REG_DWORD, &InSetup, sizeof(InSetup));
    SetText(ENVIRONMENT_KEY, L"PROCESSOR_ARCHITECTURE", NULL);
    CheckXml(L"<machine-info>\r\n<name>not yet</name>\r\n" TAIL_ELEMENTS
             L"<os-product>Datacenter</os-product>\r\n<os-service-pack>2.1</os-service-pack>\r\n</machine-info>\r\n",
             "setup");
}

static VOID Editions(VOID)
{
    static const struct { ULONG Suite; PCWSTR Name; } Cases[] =
    {
        { 1 << EmbeddedNT, L"Embedded" },
        { 1 << Enterprise, L"Enterprise" },
        { 1 << DataCenter | 1 << EmbeddedNT | 1 << Enterprise, L"Datacenter" },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        PWCHAR Xml = NULL;

        Machine(0);
        Suite = Cases[i].Suite;
        InitializeMachineInformation();
        TranslateMachineInformationXML(&Xml, NULL);
        HOST_CHECK_MSG(Xml && wcsstr(Xml, Cases[i].Name), "the edition of case %u is missing", i);
        if (Xml)
            SacFreePool(Xml);
        FreeMachineInformation();
    }
}

static VOID MissingValues(VOID)
{
    Machine(0);
    memset(Registry, 0, sizeof(Registry));
    GuidMissing = TRUE;
    CheckXml(L"<machine-info>\r\n" TAIL_ELEMENTS
             L"<os-product>Plain</os-product>\r\n<os-service-pack>None</os-service-pack>\r\n</machine-info>\r\n",
             "missing values");
}

static VOID ExtraElements(VOID)
{
    PWCHAR Xml = NULL;

    Machine(0);
    InitializeMachineInformation();
    HOST_CHECK(TranslateMachineInformationXML(&Xml, L"<extra/>\r\n") == STATUS_SUCCESS);
    HOST_CHECK(Xml && wcsstr(Xml, L"</os-service-pack>\r\n<extra/>\r\n</machine-info>\r\n"));
    SacFreePool(Xml);
    FreeMachineInformation();
}

static VOID BlueScreenData(VOID)
{
    PHEADLESS_CMD_SET_BLUE_SCREEN_DATA Data = (PHEADLESS_CMD_SET_BLUE_SCREEN_DATA)BlueScreen;
    PWCHAR Xml = NULL;
    SIZE_T i, Wrong = 0;

    Machine(0);
    InitializeMachineInformation();
    HOST_CHECK(RegisterBlueScreenMachineInformation() == STATUS_SUCCESS);
    TranslateMachineInformationXML(&Xml, NULL);
    HOST_CHECK(Data->ValueIndex == 12 && !memcmp(Data->Data, "MACHINEINFO", 12));
    for (i = 0; i <= wcslen(Xml); i++)
        Wrong += Data->Data[Data->ValueIndex + i] != Xml[i];
    HOST_CHECK_MSG(Wrong == 0, "%zu characters of the description are wrong", (size_t)Wrong);
    HOST_CHECK(BlueScreenSize >= FIELD_OFFSET(HEADLESS_CMD_SET_BLUE_SCREEN_DATA, Data) + 12 + wcslen(Xml) + 1);
    SacFreePool(Xml);
    BlueScreenStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(RegisterBlueScreenMachineInformation() == STATUS_UNSUCCESSFUL);
    FreeMachineInformation();
    HOST_CHECK_MSG(Blocks == 0, "blue screen data: %u blocks left", Blocks);
}

static VOID BlueScreenNoMemory(VOID)
{
    ULONG Fail;

    for (Fail = 1; Fail <= 2; Fail++)
    {
        Machine(0);
        InitializeMachineInformation();
        FailAllocation = Allocations + Fail;
        HOST_CHECK(RegisterBlueScreenMachineInformation() == STATUS_NO_MEMORY);
        FreeMachineInformation();
        HOST_CHECK_MSG(Blocks == 0, "allocation %u of the blue screen data failed: %u blocks left", Fail, Blocks);
    }
}

static VOID UnterminatedName(VOID)
{
    static const WCHAR Name[] = { L'A', L'B', L'C', L'D' };

    Machine(0);
    SetValue(NAME_KEY, L"ComputerName", REG_SZ, Name, sizeof(Name));
    CheckXml(L"<machine-info>\r\n<name>ABCD</name>\r\n<guid>" GUID_TEXT L"</guid>\r\n"
             L"<processor-architecture>AMD64</processor-architecture>\r\n" TAIL_ELEMENTS
             L"<os-product>Plain</os-product>\r\n<os-service-pack>None</os-service-pack>\r\n</machine-info>\r\n",
             "unterminated name");
}

static VOID MissingTexts(VOID)
{
    Machine(0);
    MessagesMissing = TRUE;
    CheckXml(L"<machine-info>\r\n<name>HOST</name>\r\n<guid>" GUID_TEXT L"</guid>\r\n"
             L"<processor-architecture>AMD64</processor-architecture>\r\n" TAIL_ELEMENTS L"</machine-info>\r\n",
             "missing texts");
}

static VOID FailedAllocations(VOID)
{
    ULONG Fail, Needed;

    Machine(0);
    InitializeMachineInformation();
    Needed = Allocations;
    FreeMachineInformation();
    for (Fail = 1; Fail <= Needed; Fail++)
    {
        Machine(Fail);
        InitializeMachineInformation();
        FreeMachineInformation();
        HOST_CHECK_MSG(Blocks == 0, "allocation %u failed: %u blocks left", Fail, Blocks);
        HOST_CHECK(OpenKeys == 0);
    }
}

static VOID SecondStart(VOID)
{
    ULONG Used;

    Machine(0);
    InitializeMachineInformation();
    Used = Allocations;
    InitializeMachineInformation();
    HOST_CHECK_MSG(Allocations == Used, "the machine was described again");
    FreeMachineInformation();
    HOST_CHECK(Blocks == 0);
}

static VOID NothingKnown(VOID)
{
    Machine(0);
    VersionFails = TRUE;
    CheckXml(L"<machine-info>\r\n</machine-info>\r\n", "no version");
}

int main(void)
{
    Complete();
    SetupInProgress();
    Editions();
    MissingValues();
    ExtraElements();
    BlueScreenData();
    BlueScreenNoMemory();
    UnterminatedName();
    MissingTexts();
    FailedAllocations();
    SecondStart();
    NothingKnown();
    return HOST_CHECK_DONE();
}
