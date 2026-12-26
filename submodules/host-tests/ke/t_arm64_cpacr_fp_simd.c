/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Execute the ARM64 EL1 entry CPACR fixtures and pin the value visible at EL1
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t UINT64;
#define _In_
#define TRUE 1
#define FALSE 0

#include "arm64_cpacr_fp_simd.h"

#ifndef LIBERNT_SOURCE_ROOT
#error "LIBERNT_SOURCE_ROOT must name the source tree"
#endif

#define HCR_E2H (1ULL << 34)
#define MAX_LINE 256
#define MAX_LINES 128
#define MAX_LABELS 32

static int Failures;
#define CHECK(e) do { if (!(e)) { Failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

typedef struct {
    int El;
    UINT64 HcrEl2;
    UINT64 CpacrEl1;
    UINT64 CptrEl2;
    UINT64 X[31];
    int Error;
} FixtureState;

typedef struct {
    char Text[MAX_LINE];
    char Label[64];
} FixtureLine;

static char *ReadFile(const char *RelativePath)
{
    char Path[1024];
    FILE *File;
    char *Text;
    long Size;
    size_t Read;

    snprintf(Path, sizeof(Path), "%s/%s", LIBERNT_SOURCE_ROOT, RelativePath);
    File = fopen(Path, "rb");
    CHECK(File != NULL);
    if (!File) return NULL;
    if (fseek(File, 0, SEEK_END) != 0) { fclose(File); CHECK(FALSE); return NULL; }
    Size = ftell(File);
    rewind(File);
    if (Size <= 0) { fclose(File); CHECK(FALSE); return NULL; }
    Text = (char *)malloc((size_t)Size + 1);
    CHECK(Text != NULL);
    if (!Text) { fclose(File); return NULL; }
    Read = fread(Text, 1, (size_t)Size, File);
    fclose(File);
    Text[Read] = '\0';
    return Text;
}

/* Copy the lines after a start marker up to, but not including, an end marker. */
static char *ExtractBlock(const char *Source, const char *StartMarker, const char *EndMarker)
{
    const char *Line = Source;
    const char *Begin = NULL;
    const char *End = NULL;
    char *Block;
    size_t Length;

    while (*Line)
    {
        const char *Next = strchr(Line, '\n');
        size_t LineLength = Next ? (size_t)(Next - Line) : strlen(Line);
        if (strncmp(Line, StartMarker, strlen(StartMarker)) == 0)
        {
            Begin = Next ? Next + 1 : Line + LineLength;
            Line = Begin;
            break;
        }
        if (!Next) break;
        Line = Next + 1;
    }
    if (!Begin)
    {
        Failures++;
        printf("FAIL missing marker %s\n", StartMarker);
        return NULL;
    }
    Line = Begin;
    while (*Line)
    {
        const char *Next = strchr(Line, '\n');
        if (strncmp(Line, EndMarker, strlen(EndMarker)) == 0)
        {
            End = Line;
            break;
        }
        if (!Next) break;
        Line = Next + 1;
    }
    if (!End)
    {
        Failures++;
        printf("FAIL missing marker %s\n", EndMarker);
        return NULL;
    }
    Length = (size_t)(End - Begin);
    Block = (char *)malloc(Length + 1);
    CHECK(Block != NULL);
    if (!Block) return NULL;
    memcpy(Block, Begin, Length);
    Block[Length] = '\0';
    return Block;
}

static void StripComments(char *Line)
{
    char *Start;
    char *End;

    while ((Start = strstr(Line, "/*")) != NULL)
    {
        End = strstr(Start + 2, "*/");
        if (!End)
        {
            *Start = '\0';
            break;
        }
        memmove(Start, End + 2, strlen(End + 2) + 1);
    }
    if ((Start = strstr(Line, "//")) != NULL)
        *Start = '\0';
}

static int ParseReg(const char *Text)
{
    if (Text[0] != 'x' || !isdigit((unsigned char)Text[1]))
        return -1;
    return atoi(Text + 1);
}

static unsigned ParseImm(const char *Text)
{
    while (*Text == '#' || *Text == ' ') Text++;
    return (unsigned)strtoull(Text, NULL, 0);
}

static void SetReg(FixtureState *State, const char *Name, UINT64 Value)
{
    int Reg = ParseReg(Name);
    if (Reg < 0 || Reg > 30)
    {
        State->Error = 1;
        return;
    }
    State->X[Reg] = Value;
}

static int ReadSysreg(FixtureState *State, const char *Name, UINT64 *Value)
{
    if (strcmp(Name, "hcr_el2") == 0)
    {
        if (State->El != 2) { State->Error = 1; return 0; }
        *Value = State->HcrEl2;
        return 1;
    }
    if (strcmp(Name, "cpacr_el1") == 0)
    {
        /* At EL2 with E2H=1, CPACR_EL1 is an alias of CPTR_EL2, not EL1's CPACR. */
        if (State->El == 2 && (State->HcrEl2 & HCR_E2H))
            *Value = State->CptrEl2;
        else
            *Value = State->CpacrEl1;
        return 1;
    }
    if (strcmp(Name, "cpacr_el12") == 0 || strcmp(Name, "S3_5_C1_C0_2") == 0)
    {
        /* CPACR_EL12 reaches the real CPACR_EL1; only defined when E2H=1. */
        if (State->El != 2 || !(State->HcrEl2 & HCR_E2H)) { State->Error = 1; return 0; }
        *Value = State->CpacrEl1;
        return 1;
    }
    State->Error = 1;
    return 0;
}

static int WriteSysreg(FixtureState *State, const char *Name, UINT64 Value)
{
    if (strcmp(Name, "hcr_el2") == 0)
    {
        if (State->El != 2) { State->Error = 1; return 0; }
        State->HcrEl2 = Value;
        return 1;
    }
    if (strcmp(Name, "cpacr_el1") == 0)
    {
        if (State->El == 2 && (State->HcrEl2 & HCR_E2H))
            State->CptrEl2 = Value;
        else
            State->CpacrEl1 = Value;
        return 1;
    }
    if (strcmp(Name, "cpacr_el12") == 0 || strcmp(Name, "S3_5_C1_C0_2") == 0)
    {
        if (State->El != 2 || !(State->HcrEl2 & HCR_E2H)) { State->Error = 1; return 0; }
        State->CpacrEl1 = Value;
        return 1;
    }
    State->Error = 1;
    return 0;
}

/* Execute the subset of AArch64 instructions used by the CPACR entry fixtures. */
static void ExecuteBlock(const char *Block, FixtureState *State)
{
    FixtureLine Lines[MAX_LINES];
    int LineCount = 0;
    const char *Cursor = Block;
    int Pc = 0;
    int Steps = 0;

    memset(Lines, 0, sizeof(Lines));
    while (*Cursor && LineCount < MAX_LINES)
    {
        const char *Next = strchr(Cursor, '\n');
        size_t Length = Next ? (size_t)(Next - Cursor) : strlen(Cursor);
        char Raw[MAX_LINE];
        char *Text;

        if (Length >= sizeof(Raw)) Length = sizeof(Raw) - 1;
        memcpy(Raw, Cursor, Length);
        Raw[Length] = '\0';
        StripComments(Raw);
        Text = Raw;
        while (*Text && isspace((unsigned char)*Text)) Text++;
        if (*Text)
        {
            char *End = Text + strlen(Text);
            char *Colon;
            while (End > Text && isspace((unsigned char)End[-1])) *--End = '\0';
            Colon = strchr(Text, ':');
            if (Colon && (Text[0] == '.' || isalpha((unsigned char)Text[0])))
            {
                size_t NameLength = (size_t)(Colon - Text);
                if (NameLength >= sizeof(Lines[LineCount].Label))
                    NameLength = sizeof(Lines[LineCount].Label) - 1;
                memcpy(Lines[LineCount].Label, Text, NameLength);
                Lines[LineCount].Label[NameLength] = '\0';
                Text = Colon + 1;
                while (*Text && isspace((unsigned char)*Text)) Text++;
            }
            if (*Text && *Text != '#' && *Text != '.' && strncmp(Text, "//", 2) != 0)
            {
                strncpy(Lines[LineCount].Text, Text, MAX_LINE - 1);
                Lines[LineCount].Text[MAX_LINE - 1] = '\0';
                LineCount++;
            }
            else if (Lines[LineCount].Label[0] != '\0')
            {
                /* A label-only line still occupies a slot so branches can land on it. */
                LineCount++;
            }
        }
        if (!Next) break;
        Cursor = Next + 1;
    }

    while (Pc >= 0 && Pc < LineCount && Steps++ < 200)
    {
        char Op[32];
        char Operands[MAX_LINE];
        const char *Line = Lines[Pc].Text;

        if (sscanf(Line, "%31s %255[^\n]", Op, Operands) < 1)
        {
            Pc++;
            continue;
        }
        if (strcmp(Op, "mrs") == 0)
        {
            char Reg[16], Sysreg[64];
            UINT64 Value;
            if (sscanf(Operands, "%15[^,], %63s", Reg, Sysreg) != 2 || !ReadSysreg(State, Sysreg, &Value))
                State->Error = 1;
            else
                SetReg(State, Reg, Value);
            Pc++;
        }
        else if (strcmp(Op, "msr") == 0)
        {
            char Reg[16], Sysreg[64];
            int R;
            if (sscanf(Operands, "%63[^,], %15s", Sysreg, Reg) != 2 ||
                (R = ParseReg(Reg)) < 0 || R > 30)
            {
                State->Error = 1;
            }
            else
            {
                (void)WriteSysreg(State, Sysreg, State->X[R]);
            }
            Pc++;
        }
        else if (strcmp(Op, "mov") == 0)
        {
            char Reg[16];
            if (sscanf(Operands, "%15[^,], %255s", Reg, Operands) != 2)
                State->Error = 1;
            else if (strcmp(Operands, "xzr") == 0)
                SetReg(State, Reg, 0);
            else
                SetReg(State, Reg, ParseImm(Operands));
            Pc++;
        }
        else if (strcmp(Op, "orr") == 0 || strcmp(Op, "bic") == 0)
        {
            char Dst[16], Src[16], ShiftReg[16], Shift[16];
            unsigned Amount = 0;
            int R;
            if (sscanf(Operands, "%15[^,], %15[^,], %15[^,], lsl %15s",
                       Dst, Src, ShiftReg, Shift) != 4 ||
                (R = ParseReg(ShiftReg)) < 0 || R > 30)
            {
                State->Error = 1;
            }
            else
            {
                Amount = ParseImm(Shift);
                if (strcmp(Op, "orr") == 0)
                    SetReg(State, Dst, State->X[ParseReg(Src)] | (State->X[R] << Amount));
                else
                    SetReg(State, Dst, State->X[ParseReg(Src)] & ~(State->X[R] << Amount));
            }
            Pc++;
        }
        else if (strcmp(Op, "tbnz") == 0)
        {
            char Reg[16], Target[64];
            unsigned Bit;
            int R;
            if (sscanf(Operands, "%15[^,], #%u, %63s", Reg, &Bit, Target) != 3 ||
                (R = ParseReg(Reg)) < 0 || R > 30)
            {
                State->Error = 1;
                Pc++;
            }
            else if (State->X[R] & (1ULL << Bit))
            {
                int I;
                for (I = 0; I < LineCount; I++)
                    if (strcmp(Lines[I].Label, Target) == 0) break;
                if (I == LineCount) { State->Error = 1; Pc++; }
                else Pc = I;
            }
            else
            {
                Pc++;
            }
        }
        else if (strcmp(Op, "b") == 0)
        {
            char Target[64];
            int I;
            if (sscanf(Operands, "%63s", Target) != 1)
            {
                State->Error = 1;
                Pc++;
                continue;
            }
            for (I = 0; I < LineCount; I++)
                if (strcmp(Lines[I].Label, Target) == 0) break;
            if (I == LineCount) { State->Error = 1; Pc++; }
            else Pc = I;
        }
        else if (strcmp(Op, "isb") == 0)
        {
            Pc++;
        }
        else
        {
            State->Error = 1;
            Pc++;
        }
    }
    if (Steps >= 200) State->Error = 1;
}

static void InitState(FixtureState *State, int El, UINT64 Hcr, UINT64 Cpacr, UINT64 Cptr)
{
    memset(State, 0, sizeof(*State));
    State->El = El;
    State->HcrEl2 = Hcr;
    State->CpacrEl1 = Cpacr;
    State->CptrEl2 = Cptr;
    State->X[5] = Hcr;
}

int main(void)
{
    static const UINT64 Keep = ~((3ULL << 16) | (3ULL << 20) | (3ULL << 24));
    char *Entry;
    char *El2Block;
    char *El1Block;
    char *ApBlock = NULL;
    FixtureState State;
    int Index;

    /* The C helper used for AP data must not propagate firmware FPEN=0. */
    for (Index = 0; Index < 2; Index++)
    {
        UINT64 Input = Index ? 0x0000000005010000ULL : 0ULL;
        UINT64 Output = HalpArm64CpacrWithBaseFpSimd(Input);
        CHECK((Output & (3ULL << 20)) == (3ULL << 20));
        CHECK((Output & (3ULL << 16)) == 0);
        CHECK((Output & (3ULL << 24)) == 0);
        CHECK((Output & Keep) == (Input & Keep));
    }

    Entry = ReadFile("bootloader/arch/arm64/entry.S");
    if (!Entry) return 1;
    El2Block = ExtractBlock(Entry, ".Lloader_cpacr_start:", ".Lloader_cpacr_end:");
    El1Block = ExtractBlock(Entry, ".Lloader_el1_fp:", ".Lloader_el1_fp_end:");
    if (!El2Block || !El1Block) return 1;

    /* EL2 with HCR_EL2.E2H=1: CPACR_EL1 is CPTR_EL2, so the update must use CPACR_EL12 and leave CPTR_EL2 alone. */
    InitState(&State, 2, HCR_E2H, 0, 0x300000);
    ExecuteBlock(El2Block, &State);
    CHECK(!State.Error);
    CHECK(State.CpacrEl1 == (3ULL << 20));
    CHECK(State.CptrEl2 == 0x300000);

    InitState(&State, 2, HCR_E2H, 0x0000000005010000ULL, 0);
    ExecuteBlock(El2Block, &State);
    CHECK(!State.Error);
    CHECK(State.CpacrEl1 == ((0x0000000005010000ULL | (3ULL << 20)) & ~((3ULL << 16) | (3ULL << 24))));
    CHECK(State.CptrEl2 == 0);

    /* EL2 without VHE: CPACR_EL1 is the real EL1 register; CPACR_EL12 is not used. */
    InitState(&State, 2, 0, 0, 0x300000);
    ExecuteBlock(El2Block, &State);
    CHECK(!State.Error);
    CHECK(State.CpacrEl1 == (3ULL << 20));
    CHECK(State.CptrEl2 == 0x300000);

    /* Direct EL1 entry: the same guarantee must hold at EL1. */
    InitState(&State, 1, 0, 0, 0);
    ExecuteBlock(El1Block, &State);
    CHECK(!State.Error);
    CHECK(State.CpacrEl1 == (3ULL << 20));

    InitState(&State, 1, 0, 0x0000000005010000ULL, 0);
    ExecuteBlock(El1Block, &State);
    CHECK(!State.Error);
    CHECK(State.CpacrEl1 == ((0x0000000005010000ULL | (3ULL << 20)) & ~((3ULL << 16) | (3ULL << 24))));

    /* AP trampoline runs after eret at EL1; it must also update the real CPACR_EL1. */
    {
        char *Trampoline = ReadFile("ntos/hal/arm64/smp_trampoline.S");
        if (!Trampoline) return 1;
        ApBlock = ExtractBlock(Trampoline, ".Lap_cpacr_start:", ".Lap_cpacr_end:");
        free(Trampoline);
        if (!ApBlock) return 1;
        InitState(&State, 1, 0, 0, 0);
        ExecuteBlock(ApBlock, &State);
        CHECK(!State.Error);
        CHECK(State.CpacrEl1 == (3ULL << 20));
    }

    free(Entry);
    free(El2Block);
    free(El1Block);
    free(ApBlock);

    if (Failures)
    {
        printf("arm64_cpacr_fp_simd: %d failure(s)\n", Failures);
        return 1;
    }
    printf("arm64_cpacr_fp_simd: PASS\n");
    return 0;
}
