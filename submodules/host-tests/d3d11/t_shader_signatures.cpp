/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The driver gets every field of a shader's signature entries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <limits.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d11/native.cpp"

#include <stdio.h>
#include <stdlib.h>

#define TAG(a, b, c, d) ((UINT)(a) | (UINT)(b) << 8 | (UINT)(c) << 16 | (UINT)(d) << 24)

static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { free(Block); return TRUE; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }

typedef struct _ENTRY
{
    UINT Stream, Type, Register;
    BYTE Mask;
    UINT Precision;
} ENTRY;

static const ENTRY Entries[] =
{
    { 0, 3, 0, 0x3, 1 },
    { 0, 1, 1, 0x1, 0 },
    { 0, 2, 2, 0xf, 2 },
    { 0, 0, 3, 0x7, 0 },
};

static UINT
AddSignature(UINT *Out, UINT Tag, UINT Dwords)
{
    const UINT Lead = Dwords > 6 ? 1 : 0;
    UINT At = 2;

    Out[0] = Tag;
    Out[At++] = ARRAYSIZE(Entries);
    Out[At++] = 8;
    for (UINT i = 0; i < ARRAYSIZE(Entries); i++, At += Dwords)
    {
        UINT *Entry = &Out[At];

        if (Lead)
            Entry[0] = Entries[i].Stream;
        Entry[Lead + 3] = Entries[i].Type;
        Entry[Lead + 4] = Entries[i].Register;
        Entry[Lead + 5] = Entries[i].Mask;
        if (Dwords == 8)
            Entry[7] = Entries[i].Precision;
    }
    Out[1] = (At - 2) * sizeof(UINT);
    return At;
}

static void
CheckEntries(const D3D11_1DDIARG_SIGNATURE_ENTRY2 *Modern, UINT Count, BOOL Precision)
{
    CHECK(Count == ARRAYSIZE(Entries));
    for (UINT i = 0; i < Count; i++)
    {
        CHECK(Modern[i].SystemValue == 0);
        CHECK(Modern[i].Register == Entries[i].Register);
        CHECK(Modern[i].Mask == Entries[i].Mask);
        CHECK(Modern[i].Stream == Entries[i].Stream);
        CHECK((UINT)Modern[i].RegisterComponentType == Entries[i].Type);
        CHECK((UINT)Modern[i].MinPrecision == (Precision ? Entries[i].Precision : 0));
    }
}

static void
CheckShader(UINT InputTag, UINT InputDwords, UINT OutputTag, UINT OutputDwords, UINT PatchTag, UINT PatchDwords)
{
    UINT Code[256] = { TAG('D', 'X', 'B', 'C'), 0, 0, 0, 0, 1, 0, 4 };
    UINT At = 12;
    NativeShaderBytecode Bytecode;

    Code[8] = At * sizeof(UINT);
    At += AddSignature(&Code[At], InputTag, InputDwords);
    Code[9] = At * sizeof(UINT);
    At += AddSignature(&Code[At], OutputTag, OutputDwords);
    Code[10] = At * sizeof(UINT);
    At += AddSignature(&Code[At], PatchTag, PatchDwords);
    Code[11] = At * sizeof(UINT);
    Code[At++] = TAG('S', 'H', 'E', 'X');
    Code[At++] = 2 * sizeof(UINT);
    Code[At++] = 0x10050;
    Code[At++] = 2;
    Code[6] = At * sizeof(UINT);

    CHECK(Bytecode.Parse(Code, Code[6], ~0u) == S_OK);
    CheckEntries(Bytecode.modern_signatures.pInputSignature, Bytecode.modern_signatures.NumInputSignatureEntries, InputDwords == 8);
    CheckEntries(Bytecode.modern_signatures.pOutputSignature, Bytecode.modern_signatures.NumOutputSignatureEntries, OutputDwords == 8);
    CheckEntries(Bytecode.modern_tessellation.pPatchConstantSignature, Bytecode.modern_tessellation.NumPatchConstantSignatureEntries,
                 PatchDwords == 8);
}

int
main(void)
{
    CheckShader(TAG('I', 'S', 'G', 'N'), 6, TAG('O', 'S', 'G', 'N'), 6, TAG('P', 'C', 'S', 'G'), 6);
    CheckShader(TAG('I', 'S', 'G', 'N'), 6, TAG('O', 'S', 'G', '5'), 7, TAG('P', 'C', 'S', 'G'), 6);
    CheckShader(TAG('I', 'S', 'G', '1'), 8, TAG('O', 'S', 'G', '1'), 8, TAG('P', 'S', 'G', '1'), 8);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
