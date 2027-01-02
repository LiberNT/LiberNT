/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel sequenced lists over full-width helped head updates
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <ndk/rtlfuncs.h>
#include <pseh/pseh2.h>
#include <internal/alpha/interrupt-control.h>
#include "slist-core.h"

C_ASSERT(sizeof(SLIST_HEADER)==16);
C_ASSERT(__alignof(SLIST_HEADER)==16);
C_ASSERT(sizeof(SLIST_ENTRY)==16);
C_ASSERT(FIELD_OFFSET(SLIST_HEADER,Alignment)==0);
C_ASSERT(FIELD_OFFSET(SLIST_HEADER,Region)==8);

BOOLEAN RtlpUse16ByteSLists=TRUE;
extern const unsigned char RtlpAlphaSListReadNextFault[];

typedef struct AlphaSListScope
{
    ULONG_PTR Token;
    unsigned Cpu;
} AlphaSListScope;

static void CheckHead(const SLIST_HEADER *Head)
{
    if ((ULONG_PTR)Head&15) RtlRaiseStatus(STATUS_DATATYPE_MISALIGNMENT);
}

static void CheckEntry(const SLIST_ENTRY *Entry)
{
    if (!Entry || ((ULONG_PTR)Entry&15)) RtlRaiseStatus(STATUS_DATATYPE_MISALIGNMENT);
}

static volatile LONG AlphaSListLock;

static AlphaSListScope Enter(void)
{
    AlphaSListScope Scope;
    NTSTATUS Status=KiAlphaBeginInterruptScope(&Scope.Token);
    if (!NT_SUCCESS(Status)) RtlRaiseStatus(Status);
    Scope.Cpu=KeGetCurrentProcessorNumber();
    if (Scope.Cpu>=ALPHA_SLIST_CPUS)
    {
        Status=KiAlphaEndInterruptScope(Scope.Token);
        if (!NT_SUCCESS(Status)) KiAlphaInterruptControlFailure(Status);
        RtlRaiseStatus(STATUS_NOT_SUPPORTED);
    }
    while (__atomic_exchange_n(&AlphaSListLock, 1, __ATOMIC_ACQUIRE) != 0)
        __asm__ __volatile__("mb" ::: "memory");
    return Scope;
}

static void Leave(AlphaSListScope Scope)
{
    NTSTATUS Status;
    __atomic_store_n(&AlphaSListLock, 0, __ATOMIC_RELEASE);
    Status=KiAlphaEndInterruptScope(Scope.Token);
    if (!NT_SUCCESS(Status)) KiAlphaInterruptControlFailure(Status);
}

static AlphaSListValue Read(PSLIST_HEADER Head,unsigned Cpu)
{
    AlphaSListValue Value;
    if (AlphaSListRead((uint64_t *)Head,Cpu,&Value)!=AlphaSListSuccess)
        RtlRaiseStatus(STATUS_INVALID_PARAMETER);
    return Value;
}

static int Update(PSLIST_HEADER Head,unsigned Cpu,const AlphaSListValue *Old,const AlphaSListValue *New)
{
    int Status=AlphaSListUpdate((uint64_t *)Head,Cpu,Old,New);
    if (Status==AlphaSListInvalid) RtlRaiseStatus(STATUS_INVALID_PARAMETER);
    return Status==AlphaSListSuccess;
}

static uint64_t Alignment(uint64_t Old,LONG Delta)
{
    return ((((Old>>16)+1)&ALPHA_SLIST_SEQUENCE_MASK)<<16)|((Old+(uint64_t)(LONG64)Delta)&0xffff);
}

static __attribute__((noinline,noclone)) PSLIST_ENTRY ReadNext(PSLIST_ENTRY Entry)
{
    PSLIST_ENTRY Next;
    __asm__ __volatile__(".globl RtlpAlphaSListReadNextFault\n"
        "RtlpAlphaSListReadNextFault:\n\tldq %0,0(%1)\n\tmb"
        : "=r"(Next) : "r"(Entry) : "memory");
    return Next;
}

static LONG Retry(PEXCEPTION_POINTERS Information)
{
    return Information && Information->ExceptionRecord->ExceptionCode==STATUS_ACCESS_VIOLATION &&
        Information->ExceptionRecord->ExceptionAddress==(PVOID)RtlpAlphaSListReadNextFault ?
        EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

VOID NTAPI RtlInitializeSListHead(PSLIST_HEADER Head)
{
    CheckHead(Head);
    __atomic_store_n(&Head->Alignment,0,__ATOMIC_RELAXED);
    __atomic_store_n(&Head->Region,0,__ATOMIC_RELEASE);
}

PSLIST_ENTRY NTAPI RtlFirstEntrySList(const SLIST_HEADER *Head)
{
    PSLIST_ENTRY Result;
    uint64_t Region;
    CheckHead(Head);
    Region=__atomic_load_n(&Head->Region,__ATOMIC_ACQUIRE);
    if (!(Region&15)) return (PSLIST_ENTRY)(ULONG_PTR)Region;
    AlphaSListScope Scope=Enter();
    _SEH2_TRY
    {
        Result=(PSLIST_ENTRY)(ULONG_PTR)Read((PSLIST_HEADER)Head,Scope.Cpu).Region;
    }
    _SEH2_FINALLY
    {
        Leave(Scope);
    }
    _SEH2_END;
    return Result;
}

USHORT NTAPI RtlQueryDepthSList(PSLIST_HEADER Head)
{
    CheckHead(Head);
    return (USHORT)__atomic_load_n(&Head->Alignment,__ATOMIC_ACQUIRE);
}

PSLIST_ENTRY FASTCALL RtlInterlockedPushListSList(PSLIST_HEADER Head,PSLIST_ENTRY List,
    PSLIST_ENTRY ListEnd,ULONG Count)
{
    PSLIST_ENTRY Result;
    AlphaSListScope Scope;
    CheckHead(Head);CheckEntry(List);CheckEntry(ListEnd);
    if (!Count) RtlRaiseStatus(STATUS_INVALID_PARAMETER);
    Scope=Enter();
    _SEH2_TRY
    {
        for (;;)
        {
            AlphaSListValue Old=Read(Head,Scope.Cpu);
            AlphaSListValue New={Alignment(Old.Alignment,(LONG)Count),(uint64_t)(ULONG_PTR)List};
            __atomic_store_n(&ListEnd->Next,(PSLIST_ENTRY)(ULONG_PTR)Old.Region,__ATOMIC_RELEASE);
            if (Update(Head,Scope.Cpu,&Old,&New))
            {
                Result=(PSLIST_ENTRY)(ULONG_PTR)Old.Region;
                break;
            }
        }
    }
    _SEH2_FINALLY
    {
        Leave(Scope);
    }
    _SEH2_END;
    return Result;
}

PSLIST_ENTRY NTAPI RtlInterlockedPushEntrySList(PSLIST_HEADER Head,PSLIST_ENTRY Entry)
{
    return RtlInterlockedPushListSList(Head,Entry,Entry,1);
}

PSLIST_ENTRY NTAPI RtlInterlockedPopEntrySList(PSLIST_HEADER Head)
{
    PSLIST_ENTRY Result=NULL;
    AlphaSListScope Scope;
    CheckHead(Head);Scope=Enter();
    _SEH2_TRY
    {
        for (;;)
        {
            AlphaSListValue Old=Read(Head,Scope.Cpu),New;
            PSLIST_ENTRY Next=NULL;
            BOOLEAN Loaded=FALSE;
            if (!Old.Region) break;
            _SEH2_TRY
            {
                Next=ReadNext((PSLIST_ENTRY)(ULONG_PTR)Old.Region);
                Loaded=TRUE;
            }
            _SEH2_EXCEPT(Retry(_SEH2_GetExceptionInformation()))
            {
            }
            _SEH2_END;
            if (!Loaded) continue;
            New=(AlphaSListValue){Alignment(Old.Alignment,-1),(uint64_t)(ULONG_PTR)Next};
            if (Update(Head,Scope.Cpu,&Old,&New))
            {
                Result=(PSLIST_ENTRY)(ULONG_PTR)Old.Region;
                break;
            }
        }
    }
    _SEH2_FINALLY
    {
        Leave(Scope);
    }
    _SEH2_END;
    return Result;
}

PSLIST_ENTRY NTAPI RtlInterlockedFlushSList(PSLIST_HEADER Head)
{
    PSLIST_ENTRY Result=NULL;
    AlphaSListScope Scope;
    CheckHead(Head);Scope=Enter();
    _SEH2_TRY
    {
        for (;;)
        {
            AlphaSListValue Old=Read(Head,Scope.Cpu),New;
            if (!Old.Region) break;
            New=(AlphaSListValue){Alignment(Old.Alignment,0)&~UINT64_C(0xffff),0};
            if (Update(Head,Scope.Cpu,&Old,&New))
            {
                Result=(PSLIST_ENTRY)(ULONG_PTR)Old.Region;
                break;
            }
        }
    }
    _SEH2_FINALLY
    {
        Leave(Scope);
    }
    _SEH2_END;
    return Result;
}

PSLIST_ENTRY NTAPI ExpInterlockedPushEntrySList(PSLIST_HEADER Head,PSLIST_ENTRY Entry)
{
    return RtlInterlockedPushEntrySList(Head,Entry);
}

PSLIST_ENTRY NTAPI ExpInterlockedPopEntrySList(PSLIST_HEADER Head)
{
    return RtlInterlockedPopEntrySList(Head);
}

PSLIST_ENTRY NTAPI ExpInterlockedFlushSList(PSLIST_HEADER Head)
{
    return RtlInterlockedFlushSList(Head);
}
