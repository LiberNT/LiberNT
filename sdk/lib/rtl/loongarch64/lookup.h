/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Locate and bound LoongArch64 PE exception records
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _RTL_LA_TABLE
{
    ULONG_PTR Base;
    ULONG Size;
    PRUNTIME_FUNCTION Functions;
    ULONG Count;
} RTL_LA_TABLE;

typedef struct _RTL_LA_RECORD
{
    ULONG Length;
    BOOLEAN Single;
    ULONG Epilogues;
    const ULONG *Scopes;
    const UCHAR *Codes;
    ULONG Bytes;
    const ULONG *Handler;
} RTL_LA_RECORD;

static inline BOOLEAN
RtlpLaOpenTable(ULONG_PTR Base, ULONG Size, ULONG Rva, ULONG Bytes, RTL_LA_TABLE *Table)
{
    C_ASSERT(sizeof(RUNTIME_FUNCTION) == 8);
    if (!Base || Base > MAXULONG_PTR - Size || !Rva || ((Base | Rva) & 3) ||
        !Bytes || Bytes % sizeof(RUNTIME_FUNCTION) || Rva >= Size || Bytes > Size - Rva)
    {
        return FALSE;
    }
    Table->Base = Base;
    Table->Size = Size;
    Table->Functions = (PRUNTIME_FUNCTION)(Base + Rva);
    Table->Count = Bytes / sizeof(RUNTIME_FUNCTION);
    return TRUE;
}

static inline ULONG
RtlpLaFunctionLength(ULONG Header)
{
    return (Header & (3u << 18)) ? 0 : Header & 0x3ffff;
}

static inline BOOLEAN
RtlpLaOpenImage(ULONG_PTR Base, PIMAGE_NT_HEADERS Headers, RTL_LA_TABLE *Table)
{
    PIMAGE_OPTIONAL_HEADER Optional;
    PIMAGE_DATA_DIRECTORY Directory;

    if (!Headers || Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_LOONGARCH64 ||
        Headers->FileHeader.SizeOfOptionalHeader <
            FIELD_OFFSET(IMAGE_OPTIONAL_HEADER, DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION + 1]))
    {
        return FALSE;
    }

    Optional = &Headers->OptionalHeader;
    if (Optional->Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        Optional->NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXCEPTION)
    {
        return FALSE;
    }
    Directory = &Optional->DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    return RtlpLaOpenTable(Base,
                           Optional->SizeOfImage,
                           Directory->VirtualAddress,
                           Directory->Size,
                           Table);
}

static inline BOOLEAN
RtlpLaReadRecord(ULONG_PTR Base, ULONG Size, PRUNTIME_FUNCTION Function, RTL_LA_RECORD *Record)
{
    ULONG Rva = Function->UnwindData;
    ULONG Header, Words, Available, Scopes, Length, Epilogues;
    const ULONG *Cursor, *Handler = NULL;
    BOOLEAN Single;

    if (!Rva || ((Base | Rva | Function->BeginAddress) & 3) || Base > MAXULONG_PTR - Size ||
        Rva >= Size || Function->BeginAddress >= Size)
    {
        return FALSE;
    }
    Available = (Size - Rva) / sizeof(ULONG);
    if (!Available)
        return FALSE;
    Cursor = (const ULONG *)(Base + Rva);
    Header = *Cursor++;
    --Available;
    Length = RtlpLaFunctionLength(Header);
    if (!Length || Length > (Size - Function->BeginAddress) / 4)
        return FALSE;
    Words = Header >> 27;
    Epilogues = (Header >> 22) & 31;
    Single = !!(Header & (1u << 21));
    if (!Words && !Epilogues)
    {
        ULONG Extension;

        if (!Available)
            return FALSE;
        Extension = *Cursor++;
        --Available;
        if (Extension >> 24)
            return FALSE;
        Words = Extension >> 16;
        Epilogues = Extension & 0xffff;
    }
    Scopes = Single ? 0 : Epilogues;
    if (!Words || Scopes > Length || Scopes + Words > Available ||
        (Single && Epilogues >= Words * 4))
    {
        return FALSE;
    }
    if (Header & (1u << 20))
    {
        if (Scopes + Words == Available)
            return FALSE;
        Handler = Cursor + Scopes + Words;
        if (!*Handler || (*Handler & 3) || *Handler > Size - 4)
            return FALSE;
    }
    Record->Length = Length;
    Record->Single = Single;
    Record->Epilogues = Epilogues;
    Record->Scopes = Cursor;
    Record->Codes = (const UCHAR *)(Cursor + Scopes);
    Record->Bytes = Words * 4;
    Record->Handler = Handler;
    return TRUE;
}

static inline PRUNTIME_FUNCTION
RtlpLaFindFunction(const RTL_LA_TABLE *Table, ULONG_PTR Pc, RTL_LA_RECORD *Record)
{
    PRUNTIME_FUNCTION Function;
    ULONG Low = 0, High = Table->Count, Offset;

    if (Pc < Table->Base || Pc - Table->Base >= Table->Size)
        return NULL;
    Offset = (ULONG)(Pc - Table->Base);
    while (Low < High)
    {
        ULONG Mid = Low + (High - Low) / 2;

        if (Table->Functions[Mid].BeginAddress <= Offset)
            Low = Mid + 1;
        else
            High = Mid;
    }
    if (!Low)
        return NULL;
    Function = &Table->Functions[Low - 1];
    if (!RtlpLaReadRecord(Table->Base, Table->Size, Function, Record) ||
        Offset - Function->BeginAddress >= Record->Length * 4)
    {
        return NULL;
    }
    return Function;
}
