/*
 * PROJECT:         ReactOS kernel-mode tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Kernel-Mode Test Suite Runtime library stack trace test
 * PROGRAMMER:      Thomas Faber <thomas.faber@reactos.org>
 */

#define KMT_EMULATE_KERNEL
#include <kmt_test.h>

static PVOID ReturnAddresses[4];

static
VOID
TestStackWalk3(VOID);

DECLSPEC_NOINLINE
static
VOID
TestStackWalk4(VOID)
{
    PVOID Frames[5];
    ULONG Ret;
    ULONG Hash;
    ULONG ExpectedHash;
    ULONG i;
    const ULONG FunctionSizeGuess = 0x2000;
    NTSTATUS ExceptionStatus = STATUS_SUCCESS;

    ReturnAddresses[3] = _ReturnAddress();

    Ret = RtlWalkFrameChain(NULL, 5, 0);
    ok_eq_ulong(Ret, 0);

    RtlFillMemory(Frames, sizeof(Frames), 0x55);
    Ret = RtlWalkFrameChain(Frames, 0, 0);
    ok_eq_ulong(Ret, 0);
    ok_eq_pointer(Frames[0], (PVOID)(ULONG_PTR)0x5555555555555555);

    RtlFillMemory(Frames, sizeof(Frames), 0x55);
    Ret = RtlWalkFrameChain(Frames, 5, 0);
    ok_eq_ulong(Ret, 5);
    ok((ULONG_PTR)Frames[0] > (ULONG_PTR)TestStackWalk4, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok((ULONG_PTR)Frames[0] < (ULONG_PTR)TestStackWalk4 + FunctionSizeGuess, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok_eq_pointer(Frames[1], ReturnAddresses[3]);
    ok_eq_pointer(Frames[2], ReturnAddresses[2]);
    ok_eq_pointer(Frames[3], ReturnAddresses[1]);
    ok_eq_pointer(Frames[4], ReturnAddresses[0]);

    RtlFillMemory(Frames, sizeof(Frames), 0x55);
    Ret = RtlWalkFrameChain(Frames, 4, 0);
    ok_eq_ulong(Ret, 4);
    ok((ULONG_PTR)Frames[0] > (ULONG_PTR)TestStackWalk4, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok((ULONG_PTR)Frames[0] < (ULONG_PTR)TestStackWalk4 + FunctionSizeGuess, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok_eq_pointer(Frames[1], ReturnAddresses[3]);
    ok_eq_pointer(Frames[2], ReturnAddresses[2]);
    ok_eq_pointer(Frames[3], ReturnAddresses[1]);
    ok_eq_pointer(Frames[4], (PVOID)(ULONG_PTR)0x5555555555555555);

    _SEH2_TRY
    {
        RtlCaptureStackBackTrace(0, 5, NULL, NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ExceptionStatus = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (GetNTVersion() < _WIN32_WINNT_VISTA)
        ok_eq_hex(ExceptionStatus, STATUS_ACCESS_VIOLATION);
    else
        ok_eq_hex(ExceptionStatus, STATUS_SUCCESS);

    RtlFillMemory(Frames, sizeof(Frames), 0x55);
    Hash = 0x55555555;
    Ret = RtlCaptureStackBackTrace(0, 0, Frames, &Hash);
    ok_eq_ulong(Ret, 0);
    ok_eq_hex(Hash, 0x55555555);
    ok_eq_pointer(Frames[0], (PVOID)(ULONG_PTR)0x5555555555555555);

    RtlFillMemory(Frames, sizeof(Frames), 0x55);
    Hash = 0x55555555;
    Ret = RtlCaptureStackBackTrace(0, 1, Frames, NULL);
    ok_eq_ulong(Ret, 1);
    ok((ULONG_PTR)Frames[0] > (ULONG_PTR)TestStackWalk4, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok((ULONG_PTR)Frames[0] < (ULONG_PTR)TestStackWalk4 + FunctionSizeGuess, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok_eq_pointer(Frames[1], (PVOID)(ULONG_PTR)0x5555555555555555);

    RtlFillMemory(Frames, sizeof(Frames), 0x55);
    Ret = RtlCaptureStackBackTrace(0, 5, Frames, &Hash);
    ok_eq_ulong(Ret, 5);
    ExpectedHash = 0;
    for (i = 0; i < 5; i++)
        ExpectedHash += (ULONG)(ULONG_PTR)Frames[i];
    ok_eq_hex(Hash, ExpectedHash);
    ok((ULONG_PTR)Frames[0] > (ULONG_PTR)TestStackWalk4, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok((ULONG_PTR)Frames[0] < (ULONG_PTR)TestStackWalk4 + FunctionSizeGuess, "Frame is %p, function is %p\n", Frames[0], TestStackWalk4);
    ok_eq_pointer(Frames[1], ReturnAddresses[3]);
    ok_eq_pointer(Frames[2], ReturnAddresses[2]);
    ok_eq_pointer(Frames[3], ReturnAddresses[1]);
    ok_eq_pointer(Frames[4], ReturnAddresses[0]);

    RtlFillMemory(Frames, sizeof(Frames), 0x55);
    Ret = RtlCaptureStackBackTrace(1, 4, Frames, &Hash);
    ok_eq_ulong(Ret, 4);
    ExpectedHash = 0;
    for (i = 0; i < 4; i++)
        ExpectedHash += (ULONG)(ULONG_PTR)Frames[i];
    ok_eq_hex(Hash, ExpectedHash);
    ok_eq_pointer(Frames[0], ReturnAddresses[3]);
    ok_eq_pointer(Frames[1], ReturnAddresses[2]);
    ok_eq_pointer(Frames[2], ReturnAddresses[1]);
    ok_eq_pointer(Frames[3], ReturnAddresses[0]);
    ok_eq_pointer(Frames[4], (PVOID)(ULONG_PTR)0x5555555555555555);
}

DECLSPEC_NOINLINE
static
VOID
TestStackWalk3(VOID)
{
    ReturnAddresses[2] = _ReturnAddress();
    TestStackWalk4();
}

DECLSPEC_NOINLINE
static
VOID
TestStackWalk2(VOID)
{
    ReturnAddresses[1] = _ReturnAddress();
    TestStackWalk3();
}

DECLSPEC_NOINLINE
static
VOID
TestStackWalk1(VOID)
{
    ReturnAddresses[0] = _ReturnAddress();
    TestStackWalk2();
}

#if defined(_M_AMD64) || defined(_M_ARM64)
NTSYSAPI
PVOID
NTAPI
RtlPcToFileHeader(
    _In_  PVOID PcValue,
    _Out_ PVOID *BaseOfImage);

#ifndef NTOS_MODE_USER
NTSYSAPI
PVOID
NTAPI
RtlLookupFunctionEntry(
    _In_ DWORD64 ControlPc,
    _Out_ PDWORD64 ImageBase,
    _Inout_opt_ PVOID HistoryTable);

typedef struct _RTL_TEST_MODULE_ENTRY
{
    HANDLE Section;
    PVOID MappedBase;
    PVOID ImageBase;
    ULONG ImageSize;
    ULONG Flags;
    USHORT LoadOrderIndex;
    USHORT InitOrderIndex;
    USHORT LoadCount;
    USHORT OffsetToFileName;
    UCHAR FullPathName[256];
} RTL_TEST_MODULE_ENTRY;

typedef struct _RTL_TEST_MODULES
{
    ULONG NumberOfModules;
    RTL_TEST_MODULE_ENTRY Modules[1];
} RTL_TEST_MODULES;

typedef struct _RTL_PC_CONTENTION_CTX
{
    volatile LONG Ready;
    volatile LONG Stop;
    PVOID ProbeAddress;
    PVOID SessionProbe;
    PVOID SessionBase;
    BOOLEAN SessionPcMatched;
    BOOLEAN SessionUnwindFaulted;
    PVOID SessionUnwindResult;
    PVOID SessionUnwindBase;
} RTL_PC_CONTENTION_CTX;

static
VOID
NTAPI
RtlPcContentionWorker(
    _In_ PVOID Context)
{
    RTL_PC_CONTENTION_CTX *Ctx = Context;
    PVOID Base;

    if (Ctx->SessionProbe != NULL)
    {
        DWORD64 Base64 = 0;
        PVOID PcRet = RtlPcToFileHeader(Ctx->SessionProbe, &Base);
        Ctx->SessionPcMatched = (PcRet == Ctx->SessionBase && Base == Ctx->SessionBase);
        _SEH2_TRY
        {
            Ctx->SessionUnwindResult = RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)Ctx->SessionProbe, &Base64, NULL);
            Ctx->SessionUnwindBase = (PVOID)(ULONG_PTR)Base64;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Ctx->SessionUnwindFaulted = TRUE;
        }
        _SEH2_END;
    }

    InterlockedExchange(&Ctx->Ready, 1);
    while (!InterlockedCompareExchange(&Ctx->Stop, 0, 0))
    {
        RtlPcToFileHeader(Ctx->ProbeAddress, &Base);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
FindSessionModuleProbe(
    _Out_ PVOID *OutProbe,
    _Out_ PVOID *OutBase)
{
    ULONG Need = 0;
    RTL_TEST_MODULES *Mods;
    ULONG i;

    *OutProbe = NULL;
    *OutBase = NULL;

    ZwQuerySystemInformation(11, NULL, 0, &Need);
    if (Need == 0)
        Need = 65536;
    Need += 4096;

    Mods = ExAllocatePoolWithTag(PagedPool, Need, 'kmtS');
    if (Mods == NULL)
        return;

    if (NT_SUCCESS(ZwQuerySystemInformation(11, Mods, Need, &Need)))
    {
        for (i = 0; i < Mods->NumberOfModules; i++)
        {
            PVOID Base = Mods->Modules[i].ImageBase;
            ULONG Size = Mods->Modules[i].ImageSize;
            const char *Name = (const char *)Mods->Modules[i].FullPathName +
                               Mods->Modules[i].OffsetToFileName;
            if (Base != NULL && Size >= 0x2000 && _stricmp(Name, "win32k.sys") == 0)
            {
                *OutBase = Base;
                *OutProbe = (PUCHAR)Base + 0x1000;
                break;
            }
        }
    }

    ExFreePoolWithTag(Mods, 'kmtS');
}

DECLSPEC_NOINLINE
static
NTSTATUS
RaiseAndCatchAtCurrentIrql(
    _In_ NTSTATUS Code)
{
    NTSTATUS Caught = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ExRaiseStatus(Code);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Caught = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Caught;
}
#endif

extern char __ImageBase;

DECLSPEC_NOINLINE
static
VOID
TestRtlPcToFileHeader(VOID)
{
    PVOID ImageBase, Result;
    PTEB Teb;
    PPEB Peb;

    /* First test a function from this image */
    Result = RtlPcToFileHeader(&TestRtlPcToFileHeader, &ImageBase);
    ok_eq_pointer(Result, ImageBase);
    ok_eq_pointer(ImageBase, &__ImageBase);

#ifndef NTOS_MODE_USER
    {
        PIMAGE_DOS_HEADER DosHeader = (PIMAGE_DOS_HEADER)&__ImageBase;
        PIMAGE_NT_HEADERS NtHeaders = (PIMAGE_NT_HEADERS)((PUCHAR)&__ImageBase + DosHeader->e_lfanew);
        ULONG SizeOfImage = NtHeaders->OptionalHeader.SizeOfImage;
        DWORD64 Base64 = 0;
        PVOID Rf;
        KIRQL OldIrql;
        NTSTATUS Caught;
        RTL_PC_CONTENTION_CTX Ctx;
        HANDLE ThreadHandle;
        PVOID ThreadObject = NULL;
        ULONG HighMisses = 0;
        ULONG i;

        Result = RtlPcToFileHeader(&__ImageBase, &ImageBase);
        ok_eq_pointer(Result, &__ImageBase);
        ok_eq_pointer(ImageBase, &__ImageBase);

        Result = RtlPcToFileHeader((PUCHAR)&__ImageBase + SizeOfImage - 1, &ImageBase);
        ok_eq_pointer(Result, &__ImageBase);
        ok_eq_pointer(ImageBase, &__ImageBase);

        Result = RtlPcToFileHeader((PUCHAR)&__ImageBase + SizeOfImage, &ImageBase);
        ok(Result != &__ImageBase, "Image end unexpectedly resolved to &__ImageBase\n");

        Result = RtlPcToFileHeader((PVOID)(ULONG_PTR)&KeWaitForSingleObject, &ImageBase);
        ok(Result != NULL && Result == ImageBase, "ntoskrnl lookup failed: %p / %p\n", Result, ImageBase);

        Rf = RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)&TestRtlPcToFileHeader, &Base64, NULL);
        ok(Rf != NULL && Base64 == (DWORD64)(ULONG_PTR)&__ImageBase,
           "PASSIVE RtlLookupFunctionEntry failed: %p / %I64x\n", Rf, Base64);

        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        Result = RtlPcToFileHeader(&TestRtlPcToFileHeader, &ImageBase);
        Base64 = 0;
        Rf = RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)&TestRtlPcToFileHeader, &Base64, NULL);
        Caught = RaiseAndCatchAtCurrentIrql(STATUS_INTEGER_OVERFLOW);
        KeLowerIrql(OldIrql);
        ok_eq_pointer(Result, &__ImageBase);
        ok_eq_pointer(ImageBase, &__ImageBase);
        ok(Rf != NULL && Base64 == (DWORD64)(ULONG_PTR)&__ImageBase,
           "DISPATCH RtlLookupFunctionEntry failed: %p / %I64x\n", Rf, Base64);
        ok_eq_hex(Caught, STATUS_INTEGER_OVERFLOW);

        KeRaiseIrql(HIGH_LEVEL, &OldIrql);
        Result = RtlPcToFileHeader(&TestRtlPcToFileHeader, &ImageBase);
        Base64 = 0;
        Rf = RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)&TestRtlPcToFileHeader, &Base64, NULL);
        KeLowerIrql(OldIrql);
        ok_eq_pointer(Result, &__ImageBase);
        ok_eq_pointer(ImageBase, &__ImageBase);
        ok(Rf != NULL && Base64 == (DWORD64)(ULONG_PTR)&__ImageBase,
           "HIGH RtlLookupFunctionEntry failed: %p / %I64x\n", Rf, Base64);

        RtlZeroMemory(&Ctx, sizeof(Ctx));
        Ctx.ProbeAddress = (PVOID)&TestRtlPcToFileHeader;
        FindSessionModuleProbe(&Ctx.SessionProbe, &Ctx.SessionBase);

        if (Ctx.SessionProbe != NULL)
        {
            Result = RtlPcToFileHeader(Ctx.SessionProbe, &ImageBase);
            ok_eq_pointer(Result, Ctx.SessionBase);
            ok_eq_pointer(ImageBase, Ctx.SessionBase);

            Base64 = 0;
            Rf = RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)Ctx.SessionProbe, &Base64, NULL);
            if (Rf != NULL)
                ok_eq_pointer((PVOID)(ULONG_PTR)Base64, Ctx.SessionBase);
        }

        if (NT_SUCCESS(PsCreateSystemThread(&ThreadHandle,
                                            THREAD_ALL_ACCESS,
                                            NULL,
                                            NULL,
                                            NULL,
                                            RtlPcContentionWorker,
                                            &Ctx)))
        {
            if (NT_SUCCESS(ObReferenceObjectByHandle(ThreadHandle,
                                                     THREAD_ALL_ACCESS,
                                                     *PsThreadType,
                                                     KernelMode,
                                                     &ThreadObject,
                                                     NULL)))
            {
                ZwClose(ThreadHandle);
                while (!InterlockedCompareExchange(&Ctx.Ready, 0, 0))
                    YieldProcessor();

                if (Ctx.SessionProbe != NULL)
                {
                    ok(Ctx.SessionPcMatched, "System thread RtlPcToFileHeader missed session image\n");
                    ok(!Ctx.SessionUnwindFaulted, "System thread RtlLookupFunctionEntry faulted on session image\n");
                    ok(Ctx.SessionUnwindResult == NULL || Ctx.SessionUnwindBase == Ctx.SessionBase,
                       "System thread RtlLookupFunctionEntry returned %p with base %p (expected %p)\n",
                       Ctx.SessionUnwindResult, Ctx.SessionUnwindBase, Ctx.SessionBase);
                }

                for (i = 0; i < 4096; i++)
                {
                    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
                    Result = RtlPcToFileHeader(&TestRtlPcToFileHeader, &ImageBase);
                    KeLowerIrql(OldIrql);
                    if (Result != &__ImageBase || ImageBase != &__ImageBase)
                        HighMisses++;
                }

                Caught = RaiseAndCatchAtCurrentIrql(STATUS_PRIVILEGED_INSTRUCTION);
                ok_eq_hex(Caught, STATUS_PRIVILEGED_INSTRUCTION);

                InterlockedExchange(&Ctx.Stop, 1);
                KeWaitForSingleObject(ThreadObject, Executive, KernelMode, FALSE, NULL);
                ObDereferenceObject(ThreadObject);
                ok_eq_ulong(HighMisses, 0);
            }
            else
            {
                InterlockedExchange(&Ctx.Stop, 1);
                ZwClose(ThreadHandle);
            }
        }
    }
#endif

#ifdef NTOS_MODE_USER
    Teb = NtCurrentTeb();
#else
    Teb = PsGetCurrentThreadTeb();
#endif
    ok(Teb != NULL, "Teb is NULL!\n");
    if (Teb == NULL)
    {
        return;
    }

    _SEH2_TRY
    {
        Peb = Teb->ProcessEnvironmentBlock;
        ok(Peb != NULL, "Peb is NULL!\n");
        if (Peb == NULL)
        {
            return;
        }

        /* Test an address somewhere within the main image of the current process */
        Result = RtlPcToFileHeader((PUCHAR)Peb->ImageBaseAddress + 0x1000, &ImageBase);
        ok_eq_pointer(Result, ImageBase);
#ifdef NTOS_MODE_USER
        ok_eq_pointer(ImageBase, Peb->ImageBaseAddress);
#else
        ok_eq_pointer(ImageBase, NULL);
#endif
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ok(FALSE, "Got an exception!\n");
    }
    _SEH2_END
}
#endif // _M_AMD64 || _M_ARM64

START_TEST(RtlStack)
{
    TestStackWalk1();
#if defined(_M_AMD64) || defined(_M_ARM64)
    TestRtlPcToFileHeader();
#endif // _M_AMD64 || _M_ARM64
}
