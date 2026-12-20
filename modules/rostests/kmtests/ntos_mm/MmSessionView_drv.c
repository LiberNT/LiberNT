/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Commit of reserved section views mapped in session space, kernel-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define IOCTL_TEST_SESSION_VIEW 1
#define IOCTL_TEST_SESSION_VIEW_COMMITTED 2
#define VIEW_PAGES 8
#define PATTERN(Page) (0x53560000UL | (Page))

NTKERNELAPI
NTSTATUS
NTAPI
MmCommitSessionMappedView(
    _In_ PVOID MappedAddress,
    _In_ SIZE_T ViewSize);

typedef struct _COMMIT_CASE
{
    PCSTR Name;
    BOOLEAN SecondView;
    ULONG_PTR Offset;
    SIZE_T Length;
    NTSTATUS Expected;
    ULONG FirstPage;
    ULONG PageCount;
} COMMIT_CASE;

static const COMMIT_CASE CommitCases[] =
{
    { "first page", FALSE, 0, PAGE_SIZE, STATUS_SUCCESS, 0, 1 },
    { "inside the second page", FALSE, PAGE_SIZE + 0x10, 0x20, STATUS_SUCCESS, 1, 1 },
    { "pages 2 and 3", FALSE, 2 * PAGE_SIZE, 2 * PAGE_SIZE, STATUS_SUCCESS, 2, 2 },
    { "first four pages again", FALSE, 0, 4 * PAGE_SIZE, STATUS_SUCCESS, 0, 4 },
    { "zero length", FALSE, 4 * PAGE_SIZE, 0, STATUS_INVALID_PARAMETER_2, 0, 0 },
    { "past the view", FALSE, 4 * PAGE_SIZE, 5 * PAGE_SIZE, STATUS_INVALID_PARAMETER_2, 0, 0 },
    { "through the second view", TRUE, 4 * PAGE_SIZE, 2 * PAGE_SIZE, STATUS_SUCCESS, 4, 2 },
    { "unaligned to the view end", FALSE, 6 * PAGE_SIZE + 8, 2 * PAGE_SIZE - 8, STATUS_SUCCESS, 6, 2 },
};

static
DECLSPEC_NOINLINE
ULONG
ExchangeValue(
    _In_ volatile ULONG *Address,
    _In_ ULONG Value)
{
    ULONG Previous = *Address;

    *Address = Value;
    return Previous;
}

static
DECLSPEC_NOINLINE
ULONG
ReadValue(
    _In_ volatile ULONG *Address)
{
    return *Address;
}

static
NTSTATUS
TouchPage(
    _In_ PVOID Page,
    _In_ ULONG Value,
    _Out_ PULONG Previous)
{
    NTSTATUS Status = STATUS_SUCCESS;

    *Previous = MAXULONG;
    _SEH2_TRY
    {
        *Previous = ExchangeValue(Page, Value);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
ReadPage(
    _In_ PVOID Page,
    _Out_ PULONG Value)
{
    NTSTATUS Status = STATUS_SUCCESS;

    *Value = MAXULONG;
    _SEH2_TRY
    {
        *Value = ReadValue(Page);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
VOID
CheckCommittedPages(
    _In_ const COMMIT_CASE *Case,
    _In_ PUCHAR Writer,
    _In_ PUCHAR Reader,
    _Inout_ PBOOLEAN Written)
{
    ULONG Page;
    ULONG Value;
    NTSTATUS Status;

    for (Page = Case->FirstPage; Page < Case->FirstPage + Case->PageCount; Page++)
    {
        Status = TouchPage(Writer + Page * PAGE_SIZE, PATTERN(Page), &Value);
        ok(Status == STATUS_SUCCESS, "%s: writing page %lu raised 0x%lx\n", Case->Name, Page, Status);
        if (!NT_SUCCESS(Status))
            continue;
        ok(Value == (Written[Page] ? PATTERN(Page) : 0), "%s: page %lu held 0x%lx\n", Case->Name, Page, Value);
        Written[Page] = TRUE;

        Status = ReadPage(Reader + Page * PAGE_SIZE, &Value);
        ok(Status == STATUS_SUCCESS, "%s: reading page %lu through the other view raised 0x%lx\n",
           Case->Name, Page, Status);
        ok(Value == PATTERN(Page), "%s: page %lu reads 0x%lx through the other view\n", Case->Name, Page, Value);
    }
}

static
NTSTATUS
CreateSection(
    _In_ ULONG Pages,
    _In_ ULONG Attributes,
    _Out_ PVOID *Section)
{
    LARGE_INTEGER Size;

    *Section = NULL;
    Size.QuadPart = (LONGLONG)Pages * PAGE_SIZE;
    return MmCreateSection(Section, SECTION_ALL_ACCESS, NULL, &Size, PAGE_READWRITE, Attributes, NULL, NULL);
}

static
VOID
TestSessionViewCommit(VOID)
{
    BOOLEAN Written[VIEW_PAGES] = { FALSE };
    PVOID Section;
    PVOID Views[2] = { NULL, NULL };
    SIZE_T ViewSizes[2] = { 0, 0 };
    NTSTATUS Status;
    ULONG Index;

    Status = CreateSection(VIEW_PAGES, SEC_RESERVE, &Section);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(Views); Index++)
    {
        Status = MmMapViewInSessionSpace(Section, &Views[Index], &ViewSizes[Index]);
        ok(Status == STATUS_SUCCESS, "view %lu: 0x%lx\n", Index, Status);
        ok(ViewSizes[Index] == VIEW_PAGES * PAGE_SIZE, "view %lu: size 0x%Ix\n", Index, ViewSizes[Index]);
        if (!NT_SUCCESS(Status))
            Views[Index] = NULL;
    }
    ok(Views[0] != Views[1], "both views at %p\n", Views[0]);

    if (Views[0] != NULL && Views[1] != NULL)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(CommitCases); Index++)
        {
            const COMMIT_CASE *Case = &CommitCases[Index];
            PUCHAR Writer = Views[Case->SecondView ? 1 : 0];
            PUCHAR Reader = Views[Case->SecondView ? 0 : 1];

            Status = MmCommitSessionMappedView(Writer + Case->Offset, Case->Length);
            trace("%s: 0x%lx\n", Case->Name, Status);
            ok(Status == Case->Expected, "%s: 0x%lx, expected 0x%lx\n", Case->Name, Status, Case->Expected);
            if (NT_SUCCESS(Status))
                CheckCommittedPages(Case, Writer, Reader, Written);
        }
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Views); Index++)
    {
        if (Views[Index] != NULL)
        {
            Status = MmUnmapViewInSessionSpace(Views[Index]);
            ok(Status == STATUS_SUCCESS, "unmapping view %lu: 0x%lx\n", Index, Status);
        }
    }
    ObDereferenceObject(Section);
}

static
VOID
TestSessionViewCommitted(VOID)
{
    PVOID Section;
    PVOID View = NULL;
    SIZE_T ViewSize = 0;
    ULONG Value;
    NTSTATUS Status;

    Status = CreateSection(2, SEC_COMMIT, &Section);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = MmMapViewInSessionSpace(Section, &View, &ViewSize);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = MmCommitSessionMappedView(View, PAGE_SIZE);
        trace("committed section: 0x%lx\n", Status);
        ok(Status == STATUS_SUCCESS, "committed section: 0x%lx\n", Status);
        Status = TouchPage(View, PATTERN(0), &Value);
        ok(Status == STATUS_SUCCESS, "committed section: writing raised 0x%lx\n", Status);
        ok(Value == 0, "committed section: page held 0x%lx\n", Value);
        Status = MmUnmapViewInSessionSpace(View);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    ObDereferenceObject(Section);
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Buffer,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    switch (ControlCode)
    {
        case IOCTL_TEST_SESSION_VIEW:
            TestSessionViewCommit();
            return STATUS_SUCCESS;
        case IOCTL_TEST_SESSION_VIEW_COMMITTED:
            TestSessionViewCommitted();
            return STATUS_SUCCESS;
        default:
            return STATUS_NOT_SUPPORTED;
    }
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"MmSessionView";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
}
