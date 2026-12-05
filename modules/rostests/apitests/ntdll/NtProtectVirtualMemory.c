/*
 * PROJECT:         ReactOS API Tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for the NtProtectVirtualMemory API
 * PROGRAMMERS:     Jérôme Gardou <jerome.gardou@reactos.org>
 *                  Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

static
void
TestReadWrite(void)
{
    ULONG* allocationStart = NULL;
    NTSTATUS status;
    SIZE_T allocationSize;
    ULONG oldProtection;

    /* Reserve a page */
    allocationSize = PAGE_SIZE;
    status = NtAllocateVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        0,
        &allocationSize,
        MEM_RESERVE,
        PAGE_NOACCESS);
    ok(NT_SUCCESS(status), "Reserving memory failed\n");

    /* Commit the page (RW) */
    status = NtAllocateVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        0,
        &allocationSize,
        MEM_COMMIT,
        PAGE_READWRITE);
    ok(NT_SUCCESS(status), "Commiting memory failed\n");

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xFF;
    } EndSeh(STATUS_SUCCESS);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0xFF, "Memory was not written\n");
    } EndSeh(STATUS_SUCCESS);

    /* Set it as read only */
    status = NtProtectVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        PAGE_READONLY,
        &oldProtection);
    ok(NT_SUCCESS(status), "NtProtectVirtualMemory failed.\n");
    ok(oldProtection == PAGE_READWRITE, "Expected PAGE_READWRITE, got %08lx.\n", oldProtection);

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xAA;
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0xFF, "read-only memory were changed.\n");
    } EndSeh(STATUS_SUCCESS);

    /* Set it as no access */
    status = NtProtectVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        PAGE_NOACCESS,
        &oldProtection);
    ok(NT_SUCCESS(status), "NtProtectVirtualMemory failed.\n");
    ok(oldProtection == PAGE_READONLY, "Expected PAGE_READONLY, got %08lx.\n", oldProtection);

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xAA;
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0, "Test should not go as far as this.\n");
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Set it as readable again */
    status = NtProtectVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        PAGE_READONLY,
        &oldProtection);
    ok(NT_SUCCESS(status), "NtProtectVirtualMemory failed.\n");
    ok(oldProtection == PAGE_NOACCESS, "Expected PAGE_READONLY, got %08lx.\n", oldProtection);

    /* Try writing it */
    StartSeh()
    {
        *allocationStart = 0xAA;
    } EndSeh(STATUS_ACCESS_VIOLATION);

    /* Try reading it */
    StartSeh()
    {
        ok(*allocationStart == 0xFF, "Memory content was not preserved.\n");
    } EndSeh(STATUS_SUCCESS);

    /* Free memory */
    status = NtFreeVirtualMemory(NtCurrentProcess(),
        (void**)&allocationStart,
        &allocationSize,
        MEM_RELEASE);
    ok(NT_SUCCESS(status), "Failed freeing memory.\n");
}

/* Regression test for CORE-13311 */
static
void
TestFreeNoAccess(void)
{
    PVOID Mem;
    SIZE_T Size;
    NTSTATUS Status;
    ULONG Iteration, PageNumber;
    PUCHAR Page;
    ULONG OldProtection;

    for (Iteration = 0; Iteration < 1000; Iteration++)
    {
        Mem = NULL;
        Size = 16 * PAGE_SIZE;
        Status = NtAllocateVirtualMemory(NtCurrentProcess(),
                                         &Mem,
                                         0,
                                         &Size,
                                         MEM_COMMIT,
                                         PAGE_READWRITE);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            break;
        }

        for (PageNumber = 0; PageNumber < 16; PageNumber++)
        {
            Page = Mem;
            Page += PageNumber * PAGE_SIZE;
            ok(*Page == 0,
               "[%lu, %lu] Got non-zero memory. %x at %p\n",
               Iteration, PageNumber, *Page, Page);
            *Page = 123;
        }

        Status = NtProtectVirtualMemory(NtCurrentProcess(),
                                        &Mem,
                                        &Size,
                                        PAGE_NOACCESS,
                                        &OldProtection);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok_hex(OldProtection, PAGE_READWRITE);

        Size = 0;
        Status = NtFreeVirtualMemory(NtCurrentProcess(),
                                     &Mem,
                                     &Size,
                                     MEM_RELEASE);
        ok_ntstatus(Status, STATUS_SUCCESS);
    }
}

#define REVOKE_PAGES 16
#define REVOKE_ROUNDS 200

typedef struct _REVOKE_CONTEXT
{
    volatile UCHAR *Region;
    HANDLE Request;
    HANDLE Reply;
    volatile LONG Command;
    volatile LONG Written;
    volatile LONG Faulted;
} REVOKE_CONTEXT, *PREVOKE_CONTEXT;

static
BOOLEAN
TryWrite(
    _In_ volatile UCHAR *Address)
{
    BOOLEAN Faulted = FALSE;

    _SEH2_TRY
    {
        *Address = 1;
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == STATUS_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                      : EXCEPTION_CONTINUE_SEARCH)
    {
        Faulted = TRUE;
    }
    _SEH2_END;
    return Faulted;
}

static
DWORD
WINAPI
RevokeWorker(
    _In_ PVOID Parameter)
{
    PREVOKE_CONTEXT Context = Parameter;
    ULONG Page;

    for (;;)
    {
        WaitForSingleObject(Context->Request, INFINITE);
        if (Context->Command == 0)
            break;
        for (Page = 0; Page < REVOKE_PAGES; Page++)
        {
            if (TryWrite(Context->Region + Page * PAGE_SIZE))
                InterlockedIncrement(&Context->Faulted);
            else
                InterlockedIncrement(&Context->Written);
        }
        SetEvent(Context->Reply);
    }
    return 0;
}

static
VOID
RunWorker(
    _Inout_ PREVOKE_CONTEXT Context,
    _Out_ PLONG Written,
    _Out_ PLONG Faulted)
{
    Context->Written = 0;
    Context->Faulted = 0;
    Context->Command = 1;
    SetEvent(Context->Request);
    WaitForSingleObject(Context->Reply, INFINITE);
    *Written = Context->Written;
    *Faulted = Context->Faulted;
}

/*
 * Once write access is revoked, no processor may keep writing through a translation it cached
 * while the pages were writable, whether or not the pages were touched since the last change.
 */
static
VOID
TestRevokeAcrossThreads(VOID)
{
    REVOKE_CONTEXT Context;
    SYSTEM_INFO Info;
    HANDLE Thread;
    ULONG Old, Round;
    LONG Written, Faulted;
    LONG LateWrites = 0, MissedWrites = 0;

    GetSystemInfo(&Info);
    if (Info.dwNumberOfProcessors < 2)
    {
        skip("Revoking write access across processors needs two processors\n");
        return;
    }

    RtlZeroMemory(&Context, sizeof(Context));
    Context.Region = VirtualAlloc(NULL, REVOKE_PAGES * PAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Context.Request = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context.Reply = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Context.Region != NULL && Context.Request != NULL && Context.Reply != NULL, "Setup failed: %lu\n", GetLastError());
    if (Context.Region == NULL || Context.Request == NULL || Context.Reply == NULL)
        return;
    Thread = CreateThread(NULL, 0, RevokeWorker, &Context, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    SetThreadAffinityMask(GetCurrentThread(), 1);
    SetThreadAffinityMask(Thread, 2);
    ResumeThread(Thread);

    for (Round = 0; Round < REVOKE_ROUNDS; Round++)
    {
        ok(VirtualProtect((PVOID)Context.Region, REVOKE_PAGES * PAGE_SIZE, PAGE_READWRITE, &Old), "Granting failed: %lu\n", GetLastError());
        if (Round & 1)
        {
            RunWorker(&Context, &Written, &Faulted);
            MissedWrites += Faulted;
        }
        ok(VirtualProtect((PVOID)Context.Region, REVOKE_PAGES * PAGE_SIZE, PAGE_READONLY, &Old), "Revoking failed: %lu\n", GetLastError());
        RunWorker(&Context, &Written, &Faulted);
        LateWrites += Written;
    }
    ok(LateWrites == 0, "%ld writes went through after write access was revoked\n", LateWrites);
    ok(MissedWrites == 0, "%ld writes faulted while the pages were writable\n", MissedWrites);

    Context.Command = 0;
    SetEvent(Context.Request);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Context.Request);
    CloseHandle(Context.Reply);
    SetThreadAffinityMask(GetCurrentThread(), Info.dwActiveProcessorMask);
    VirtualFree((PVOID)Context.Region, 0, MEM_RELEASE);
}

START_TEST(NtProtectVirtualMemory)
{
    TestReadWrite();
    TestFreeNoAccess();
    TestRevokeAcrossThreads();
}
