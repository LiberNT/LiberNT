/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Events of AVStream objects, and what a filter factory can change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsAv.h"

static const GUID EventSetId = { 0x55555555 };
static const KSEVENT_ITEM Events[] =
{
    { 0, sizeof(KSEVENTDATA), 0, NULL, NULL, NULL },
    { 1, sizeof(KSEVENTDATA), 0, NULL, NULL, NULL }
};
static const KSEVENT_SET EventSets[] = { { &EventSetId, RTL_NUMBER_OF(Events), Events } };
static const KSAUTOMATION_TABLE Automation = { 0, sizeof(KSPROPERTY_ITEM), NULL, 0, sizeof(KSMETHOD_ITEM), NULL, RTL_NUMBER_OF(EventSets), sizeof(KSEVENT_ITEM), EventSets };

static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, &Automation, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, 0, sizeof(KSPIN_DESCRIPTOR_EX), NULL,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};

static ULONG Asked;

static
BOOLEAN
NTAPI
Decline(
    _In_ PVOID Context,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    Asked++;
    ok_eq_pointer(Context, &Asked);
    ok_eq_pointer(EventEntry->Object, NULL);
    return FALSE;
}

static
NTSTATUS
EnableEvent(
    _In_ const KAV_FILE *File,
    _In_ ULONG Id,
    _Inout_ PKSEVENTDATA Data,
    _In_ PKEVENT Event)
{
    KSEVENT Request;
    ULONG Returned;

    RtlZeroMemory(Data, sizeof(*Data));
    Data->NotificationType = KSEVENTF_EVENT_OBJECT;
    Data->EventObject.Event = Event;
    Data->EventObject.Increment = IO_NO_INCREMENT;
    Request.Set = EventSetId;
    Request.Id = Id;
    Request.Flags = KSEVENT_TYPE_ENABLE;
    return KsSynchronousIoControlDevice(File->Object, KernelMode, IOCTL_KS_ENABLE_EVENT, &Request, sizeof(Request), Data, sizeof(*Data), &Returned);
}

START_TEST(KsAvEvents)
{
    KEVENT First, Second;
    KSEVENTDATA Data[2];
    ULONG Returned;
    KAV_FILE File;

    KeInitializeEvent(&First, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Second, SynchronizationEvent, FALSE);
    if (!KavBegin(&Filter))
        return;
    ok_eq_hex(KavOpenFilter(&KavReference, &File), STATUS_SUCCESS);
    if (!skip(File.Object != NULL, "There is no filter\n"))
    {
        ok_eq_hex(EnableEvent(&File, 2, &Data[0], &First), STATUS_NOT_FOUND);
        ok_eq_hex(EnableEvent(&File, 0, &Data[0], &First), STATUS_SUCCESS);
        ok_eq_hex(EnableEvent(&File, 1, &Data[1], &Second), STATUS_SUCCESS);

        /* Only the event with the set and the number is signaled */
        KsFilterGenerateEvents(KavFilter, &EventSetId, 1, 0, NULL, NULL, NULL);
        ok_eq_long(KeReadStateEvent(&First), 0L);
        ok_eq_long(KeResetEvent(&Second), 1L);
        KsGenerateEvents(KavFilter, NULL, 0, 0, NULL, NULL, NULL);
        ok_eq_long(KeResetEvent(&First), 1L);
        ok_eq_long(KeReadStateEvent(&Second), 0L);
        Asked = 0;
        KsGenerateEvents(KavFilter, &EventSetId, 0, 0, NULL, Decline, &Asked);
        ok_eq_ulong(Asked, 1UL);
        ok_eq_long(KeReadStateEvent(&First), 0L);

        ok_eq_hex(KsSynchronousIoControlDevice(File.Object, KernelMode, IOCTL_KS_DISABLE_EVENT, &Data[0], sizeof(Data[0]), NULL, 0, &Returned), STATUS_SUCCESS);
        KsGenerateEvents(KavFilter, &EventSetId, 0, 0, NULL, NULL, NULL);
        ok_eq_long(KeReadStateEvent(&First), 0L);

        /* The other one goes with the filter */
        KavClose(&File);
        ok_eq_long(KeReadStateEvent(&Second), 0L);
    }
    KavDelete();
}

START_TEST(KsAvFactory)
{
    static WCHAR SecondName[] = L"second";
    UNICODE_STRING Second = RTL_CONSTANT_STRING(L"second");
    PKSFILTERFACTORY Factory;
    KAV_FILE File;
    NTSTATUS Status;

    if (!KavBegin(&Filter))
        return;
    Factory = KsDeviceGetFirstChildFilterFactory(Kav.Device);
    if (!skip(Factory != NULL, "There is no factory\n"))
    {
        ok_eq_pointer(Factory->FilterDescriptor, &Filter);
        ok_eq_pointer(KsFilterFactoryGetNextSiblingFilterFactory(Factory), NULL);
        ok_eq_pointer(KsFilterFactoryGetFirstChildFilter(Factory), NULL);

        /* A filter can have a second name */
        ok_eq_hex(KavOpenName(&Second, &File), STATUS_OBJECT_NAME_NOT_FOUND);
        KsAcquireDevice(Kav.Device);
        Status = KsFilterFactoryAddCreateItem(Factory, SecondName, NULL, 0);
        KsReleaseDevice(Kav.Device);
        ok_eq_hex(Status, STATUS_SUCCESS);
        KavFilter = NULL;
        ok_eq_hex(KavOpenName(&Second, &File), STATUS_SUCCESS);
        ok(KavFilter != NULL, "There is no filter\n");
        if (File.Object != NULL)
        {
            ok_eq_pointer(KsFilterFactoryGetFirstChildFilter(Factory), KavFilter);
            ok_eq_pointer(KsFilterGetParentFilterFactory(KavFilter), Factory);
        }
        KavClose(&File);

        ok_eq_hex(KsFilterFactorySetDeviceClassesState(Factory, FALSE), STATUS_SUCCESS);
        ok_eq_hex(KsFilterFactorySetDeviceClassesState(Factory, TRUE), STATUS_SUCCESS);
        ok_eq_hex(KsFilterFactoryUpdateCacheData(Factory, NULL), STATUS_SUCCESS);
    }
    KavDelete();
}
