/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The full name of a key is either complete or refused, however deep the key is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cmlib.h>

#define _Out_writes_(Count)
#define PagedPool TRUE
#define OBJ_NAME_PATH_SEPARATOR L'\\'
#define ExAllocatePoolZero(Type, Size, Tag) calloc(1, Size)
#ifndef MAXUSHORT
#define MAXUSHORT 0xFFFF
#endif
#ifndef MAXULONG
#define MAXULONG 0xFFFFFFFF
#endif
#define CMP_KEY_PATH_MAX (MAXUSHORT - 1)
#define LONGEST 65534
#define COMPONENT 255

typedef struct _CM_NAME_CONTROL_BLOCK
{
    BOOLEAN Compressed;
    USHORT NameLength;
    WCHAR Name[COMPONENT];
} CM_NAME_CONTROL_BLOCK, *PCM_NAME_CONTROL_BLOCK;

typedef struct _CM_KEY_CONTROL_BLOCK
{
    struct _CM_KEY_CONTROL_BLOCK *ParentKcb;
    PCM_NAME_CONTROL_BLOCK NameBlock;
} CM_KEY_CONTROL_BLOCK;

static WCHAR RootName[] = L"\\REGISTRY";
static UNICODE_STRING CmpRegistryRootName = { sizeof(RootName) - sizeof(WCHAR), sizeof(RootName), RootName };

#include "cmkeyname.inc"

static WCHAR
Letter(ULONG Level, ULONG Index)
{
    return L'A' + (Level + Index) % 26;
}

static int
TryLength(ULONG Length, BOOLEAN Compressed)
{
    ULONG Total = CmpRegistryRootName.Length, Levels = 1, Count, Level, i;
    PCM_KEY_CONTROL_BLOCK Kcbs = calloc(Length / 4 + 2, sizeof(*Kcbs));
    PCM_NAME_CONTROL_BLOCK Block;
    PUNICODE_STRING Name;
    PWCHAR Next;
    int Failed = 0;

    Kcbs[0].NameBlock = calloc(1, sizeof(*Block));
    while (Total < Length)
    {
        Count = (Length - Total) / sizeof(WCHAR) - 1;
        if (Count > COMPONENT)
            Count = Count == COMPONENT + 1 ? COMPONENT - 1 : COMPONENT;
        Block = calloc(1, sizeof(*Block));
        Block->Compressed = Compressed;
        Block->NameLength = Compressed ? Count : Count * sizeof(WCHAR);
        for (i = 0; i < Count; i++)
        {
            if (Compressed)
                ((PUCHAR)Block->Name)[i] = Letter(Levels, i);
            else
                Block->Name[i] = Letter(Levels, i);
        }
        Kcbs[Levels].NameBlock = Block;
        Kcbs[Levels].ParentKcb = &Kcbs[Levels - 1];
        Levels++;
        Total += (Count + 1) * sizeof(WCHAR);
    }
    if (Total != Length)
        abort();

    Name = CmpConstructName(&Kcbs[Levels - 1]);
    if ((Name != NULL) != (Length <= LONGEST))
    {
        Failed = 1;
    }
    else if (Name != NULL)
    {
        Failed = Name->Length != Length || Name->MaximumLength < Length ||
                 memcmp(Name->Buffer, RootName, CmpRegistryRootName.Length);
        Next = Name->Buffer + CmpRegistryRootName.Length / sizeof(WCHAR);
        for (Level = 1; !Failed && Level < Levels; Level++)
        {
            Block = Kcbs[Level].NameBlock;
            Failed |= *Next++ != OBJ_NAME_PATH_SEPARATOR;
            for (i = 0; i < Block->NameLength / (Compressed ? 1 : sizeof(WCHAR)); i++)
                Failed |= *Next++ != Letter(Level, i);
        }
    }
    printf("%s: %u bytes, %s names\n", Failed ? "FAILED" : "ok", (unsigned)Length, Compressed ? "compressed" : "wide");
    return Failed;
}

int
main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    return TryLength(atoi(argv[1]), FALSE) | TryLength(atoi(argv[1]), TRUE);
}
