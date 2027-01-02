/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Nonblocking sequenced-list head updates with bounded descriptor reclamation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "slist-core.h"

enum { DescriptorCount=2*ALPHA_SLIST_CPUS+1 };
enum { Undecided, Failed, Succeeded };

typedef struct __attribute__((aligned(128))) AlphaSListDescriptor
{
    uint64_t InUse,Token,Status;
    uint64_t *Head;
    AlphaSListValue Expected,Desired;
} AlphaSListDescriptor;

typedef struct __attribute__((aligned(128))) AlphaSListHazard
{
    uint64_t Token;
} AlphaSListHazard;

static AlphaSListDescriptor Descriptors[DescriptorCount];
static AlphaSListHazard Hazards[ALPHA_SLIST_CPUS];
static uint64_t Generation __attribute__((aligned(128)));

static uint64_t Load(const uint64_t *Value)
{
    return __atomic_load_n(Value,__ATOMIC_SEQ_CST);
}

static void Store(uint64_t *Value,uint64_t Desired)
{
    __atomic_store_n(Value,Desired,__ATOMIC_SEQ_CST);
}

static int Exchange(uint64_t *Value,uint64_t *Expected,uint64_t Desired)
{
    return __atomic_compare_exchange_n(Value,Expected,Desired,0,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
}

static int Help(uint64_t *Head,unsigned Cpu,uint64_t Token)
{
    unsigned Index=(unsigned)((Token>>4)&255);
    AlphaSListDescriptor *D;
    AlphaSListValue Old,New;
    uint64_t Status,Expected;
    if (Index>=DescriptorCount) return AlphaSListInvalid;
    Store(&Hazards[Cpu].Token,Token);
    if (Load(Head+1)!=Token)
    {
        Store(&Hazards[Cpu].Token,0);
        return AlphaSListSuccess;
    }
    D=Descriptors+Index;
    if (Load(&D->Token)!=Token || D->Head!=Head)
    {
        Store(&Hazards[Cpu].Token,0);
        return AlphaSListInvalid;
    }
    Old=D->Expected;New=D->Desired;Status=Load(&D->Status);
    if (Status==Undecided)
    {
        Expected=Undecided;
        Exchange(&D->Status,&Expected,Load(Head)==Old.Alignment ? Succeeded : Failed);
        Status=Load(&D->Status);
    }
    if (Status==Succeeded)
    {
        Expected=Old.Alignment;
        if (!Exchange(Head,&Expected,New.Alignment) && Expected!=New.Alignment && Load(Head+1)==Token)
        {
            Store(&Hazards[Cpu].Token,0);
            return AlphaSListInvalid;
        }
        Expected=Token;
        Exchange(Head+1,&Expected,New.Region);
    }
    else if (Status==Failed)
    {
        Expected=Token;
        Exchange(Head+1,&Expected,Old.Region);
    }
    else
    {
        Store(&Hazards[Cpu].Token,0);
        return AlphaSListInvalid;
    }
    Store(&Hazards[Cpu].Token,0);
    return AlphaSListSuccess;
}

static AlphaSListDescriptor *Reserve(unsigned *Index)
{
    for (;;)
    {
        for (unsigned I=0; I<DescriptorCount; ++I)
        {
            AlphaSListDescriptor *D=Descriptors+I;
            uint64_t Expected=0,Token;
            unsigned Cpu;
            if (!Exchange(&D->InUse,&Expected,1)) continue;
            Token=Load(&D->Token);
            for (Cpu=0; Token && Cpu<ALPHA_SLIST_CPUS; ++Cpu)
                if (Load(&Hazards[Cpu].Token)==Token) break;
            if (Token && Cpu<ALPHA_SLIST_CPUS)
            {
                Store(&D->InUse,0);
                continue;
            }
            *Index=I;
            return D;
        }
    }
}

int AlphaSListRead(uint64_t *Head,unsigned Cpu,AlphaSListValue *Value)
{
    uint64_t Region,Alignment;
    if (!Head || ((uintptr_t)Head&15) || !Value || Cpu>=ALPHA_SLIST_CPUS || Load(&Hazards[Cpu].Token))
        return AlphaSListInvalid;
    for (;;)
    {
        Region=Load(Head+1);
        if ((Region&15)==1)
        {
            if (Help(Head,Cpu,Region)!=AlphaSListSuccess) return AlphaSListInvalid;
            continue;
        }
        if (Region&15) return AlphaSListInvalid;
        Alignment=Load(Head);
        if (Load(Head+1)==Region)
        {
            *Value=(AlphaSListValue){Alignment,Region};
            return AlphaSListSuccess;
        }
    }
}

int AlphaSListUpdate(uint64_t *Head,unsigned Cpu,const AlphaSListValue *Expected,
    const AlphaSListValue *Desired)
{
    AlphaSListDescriptor *D;
    uint64_t Token,Region,Status;
    unsigned Index;
    if (!Head || ((uintptr_t)Head&15) || !Expected || !Desired || Cpu>=ALPHA_SLIST_CPUS ||
        Load(&Hazards[Cpu].Token) || ((Expected->Region|Desired->Region)&15) ||
        (Desired->Alignment>>16)!=(((Expected->Alignment>>16)+1)&ALPHA_SLIST_SEQUENCE_MASK))
        return AlphaSListInvalid;
    D=Reserve(&Index);
    Token=(__atomic_add_fetch(&Generation,1,__ATOMIC_SEQ_CST)<<12)|((uint64_t)Index<<4)|1;
    D->Head=Head;D->Expected=*Expected;D->Desired=*Desired;
    Store(&D->Token,Token);Store(&D->Status,Undecided);
    Region=Expected->Region;
    if (!Exchange(Head+1,&Region,Token))
    {
        Store(&D->InUse,0);
        return AlphaSListChanged;
    }
    if (Help(Head,Cpu,Token)!=AlphaSListSuccess) return AlphaSListInvalid;
    Status=Load(&D->Status);
    Store(&D->InUse,0);
    return Status==Succeeded ? AlphaSListSuccess : AlphaSListChanged;
}
