/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The full name of a key is either complete or refused, however deep the key is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmkeycache.c"
#include <hostrt.h>

#define LONGEST 65534
#define COMPONENT 255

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

    Kcbs[0].NameBlock = calloc(1, sizeof(*Block) + COMPONENT * sizeof(WCHAR));
    while (Total < Length)
    {
        Count = (Length - Total) / sizeof(WCHAR) - 1;
        if (Count > COMPONENT)
            Count = Count == COMPONENT + 1 ? COMPONENT - 1 : COMPONENT;
        Block = calloc(1, sizeof(*Block) + COMPONENT * sizeof(WCHAR));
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
                 memcmp(Name->Buffer, CmpRegistryRootName.Buffer, CmpRegistryRootName.Length);
        Next = Name->Buffer + CmpRegistryRootName.Length / sizeof(WCHAR);
        for (Level = 1; !Failed && Level < Levels; Level++)
        {
            Block = Kcbs[Level].NameBlock;
            Failed |= *Next++ != OBJ_NAME_PATH_SEPARATOR;
            for (i = 0; i < Block->NameLength / (Compressed ? 1 : sizeof(WCHAR)); i++)
                Failed |= *Next++ != Letter(Level, i);
        }
    }
    if (Name != NULL)
        ExFreePoolWithTag(Name, TAG_CM);
    while (Levels--)
        free(Kcbs[Levels].NameBlock);
    free(Kcbs);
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
