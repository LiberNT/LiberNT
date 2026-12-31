/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Font system services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fontp.h"

#define W32K_FONT_PATH_CHARS 0x8000
#define W32K_FONT_INFO_MAX 0x100000
#define W32K_TEXT_OPTIONS (ETO_OPAQUE | ETO_CLIPPED | ETO_GLYPH_INDEX | ETO_RTLREADING | ETO_NUMERICSLOCAL | \
                           ETO_NUMERICSLATIN | ETO_IGNORELANGUAGE | ETO_PDY)

static
PVOID
W32kFontCaptureIn(
    _In_reads_bytes_opt_(Size) const VOID *Source,
    _In_ SIZE_T Size,
    _In_ ULONG Alignment)
{
    PVOID Copy;

    if (Source == NULL || Size == 0)
        return NULL;
    Copy = W32kFontAlloc(Size, TRUE);
    if (Copy == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(Source, Size, Alignment);
        RtlCopyMemory(Copy, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kFontFree(Copy);
        Copy = NULL;
    }
    _SEH2_END;
    return Copy;
}

static
BOOLEAN
W32kFontCopyOut(
    _Out_writes_bytes_opt_(Size) PVOID Target,
    _In_reads_bytes_(Size) const VOID *Source,
    _In_ SIZE_T Size,
    _In_ ULONG Alignment)
{
    BOOLEAN Copied = TRUE;

    if (Target == NULL || Size == 0)
        return TRUE;
    _SEH2_TRY
    {
        ProbeForWrite(Target, Size, Alignment);
        RtlCopyMemory(Target, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Copied = FALSE;
    }
    _SEH2_END;
    return Copied;
}

static
BOOLEAN
W32kFontArraySize(
    _In_ SIZE_T Count,
    _In_ SIZE_T Element,
    _Out_ SIZE_T *Size)
{
    if (Element != 0 && Count > MAXULONG / Element)
        return FALSE;
    *Size = Count * Element;
    return TRUE;
}

static
PVOID
W32kFontOutputBuffer(
    _In_opt_ PVOID UserBuffer,
    _In_ SIZE_T Size)
{
    if (UserBuffer == NULL || Size == 0)
        return NULL;
    return W32kFontAlloc(Size, TRUE);
}

BOOL
APIENTRY
NtGdiGetTextMetricsW(
    _In_ HDC Handle,
    _Out_ TEXTMETRICW *Metrics,
    _In_ ULONG Flags)
{
    TEXTMETRICW Captured;
    BOOL Result;

    if (Metrics == NULL)
        return FALSE;
    RtlZeroMemory(&Captured, sizeof(Captured));
    Result = GreGetTextMetricsW(Handle, &Captured, Flags);
    if (Result && !W32kFontCopyOut(Metrics, &Captured, sizeof(Captured), sizeof(ULONG)))
        return FALSE;
    return Result;
}

BOOL
APIENTRY
NtGdiGetTextExtentExW(
    _In_ HDC Handle,
    _In_reads_opt_(Count) const WCHAR *String,
    _In_ INT Count,
    _In_ INT MaxExtent,
    _Out_opt_ INT *Fit,
    _Out_writes_opt_(Count) INT *Dx,
    _Out_ SIZE *Size,
    _In_ UINT Flags)
{
    WCHAR *Captured = NULL;
    INT *CapturedDx = NULL;
    SIZE CapturedSize = { 0, 0 };
    INT CapturedFit = 0;
    SIZE_T Bytes;
    BOOL Result;

    if (Count < 0 || Size == NULL || !W32kFontArraySize(Count, sizeof(INT), &Bytes))
        return FALSE;
    if (Count != 0)
    {
        if (String == NULL)
            return FALSE;
        Captured = W32kFontCaptureIn(String, Count * sizeof(WCHAR), sizeof(WCHAR));
        if (Captured == NULL)
            return FALSE;
        CapturedDx = W32kFontOutputBuffer(Dx, Bytes);
        if (Dx != NULL && CapturedDx == NULL)
        {
            W32kFontFree(Captured);
            return FALSE;
        }
    }
    Result = GreGetTextExtentExW(Handle, Captured, Count, MaxExtent, Fit != NULL ? &CapturedFit : NULL,
                                 CapturedDx, &CapturedSize, Flags);
    if (Result)
    {
        Result = W32kFontCopyOut(Size, &CapturedSize, sizeof(CapturedSize), sizeof(ULONG)) &&
                 W32kFontCopyOut(Fit, &CapturedFit, sizeof(CapturedFit), sizeof(ULONG)) &&
                 (CapturedDx == NULL || W32kFontCopyOut(Dx, CapturedDx, Bytes, sizeof(ULONG)));
    }
    W32kFontFree(CapturedDx);
    W32kFontFree(Captured);
    return Result;
}

INT
APIENTRY
NtGdiGetTextFaceW(
    _In_ HDC Handle,
    _In_ INT Count,
    _Out_writes_to_opt_(Count, return) WCHAR *Name,
    _In_ BOOL AliasName)
{
    WCHAR *Captured = NULL;
    INT Result;

    if (Name != NULL)
    {
        if (Count <= 0)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        Captured = W32kFontAlloc((SIZE_T)Count * sizeof(WCHAR), TRUE);
        if (Captured == NULL)
            return 0;
    }
    Result = GreGetTextFaceW(Handle, Count, Captured, AliasName);
    if (Captured != NULL && Result > 0 &&
        !W32kFontCopyOut(Name, Captured, (SIZE_T)min(Result, Count) * sizeof(WCHAR), sizeof(WCHAR)))
        Result = 0;
    W32kFontFree(Captured);
    return Result;
}

UINT
APIENTRY
NtGdiGetTextCharsetInfo(
    _In_ HDC Handle,
    _Out_opt_ FONTSIGNATURE *Signature,
    _In_ DWORD Flags)
{
    FONTSIGNATURE Captured;
    UINT Result;

    RtlZeroMemory(&Captured, sizeof(Captured));
    Result = GreGetTextCharsetInfo(Handle, Signature != NULL ? &Captured : NULL, Flags);
    if (Signature != NULL && !W32kFontCopyOut(Signature, &Captured, sizeof(Captured), sizeof(ULONG)))
        return DEFAULT_CHARSET;
    return Result;
}

static
BOOLEAN
W32kFontWidthRange(
    _In_ UINT First,
    _In_ UINT Last,
    _In_opt_ const WCHAR *Chars,
    _In_ BOOL Indices,
    _In_ SIZE_T Element,
    _Out_ UINT *Count,
    _Out_ SIZE_T *Bytes)
{
    /* A range of glyphs is given by its first glyph and its length, a range of characters by its first and last one */
    if (Chars != NULL || Indices)
        *Count = Last;
    else if (Last < First || Last - First == MAXUINT)
        return FALSE;
    else
        *Count = Last - First + 1;
    return *Count != 0 && W32kFontArraySize(*Count, Element, Bytes);
}

BOOL
APIENTRY
NtGdiGetCharWidthW(
    _In_ HDC Handle,
    _In_ UINT First,
    _In_ UINT Last,
    _In_reads_opt_(Last) WCHAR *Chars,
    _In_ ULONG Flags,
    _Out_ PVOID Buffer)
{
    WCHAR *CapturedChars = NULL;
    PVOID Captured;
    SIZE_T Bytes;
    UINT Count;
    BOOL Result;

    C_ASSERT(sizeof(INT) == sizeof(FLOAT));
    if (Buffer == NULL || !W32kFontWidthRange(First, Last, Chars, (Flags & NTGDI_GETCHARWIDTH_INDICES) != 0, sizeof(INT), &Count, &Bytes))
        return FALSE;
    if (Chars != NULL)
    {
        CapturedChars = W32kFontCaptureIn(Chars, (SIZE_T)Count * sizeof(WCHAR), sizeof(WCHAR));
        if (CapturedChars == NULL)
            return FALSE;
    }
    Captured = W32kFontAlloc(Bytes, TRUE);
    if (Captured == NULL)
    {
        W32kFontFree(CapturedChars);
        return FALSE;
    }
    Result = GreGetCharWidthW(Handle, First, Last, CapturedChars, Flags, Captured);
    if (Result)
        Result = W32kFontCopyOut(Buffer, Captured, Bytes, sizeof(ULONG));
    W32kFontFree(Captured);
    W32kFontFree(CapturedChars);
    return Result;
}

BOOL
APIENTRY
NtGdiGetCharABCWidthsW(
    _In_ HDC Handle,
    _In_ UINT First,
    _In_ UINT Last,
    _In_reads_opt_(Last) WCHAR *Chars,
    _In_ ULONG Flags,
    _Out_ PVOID Buffer)
{
    WCHAR *CapturedChars = NULL;
    PVOID Captured;
    SIZE_T Bytes;
    UINT Count;
    BOOL Result;

    C_ASSERT(sizeof(ABC) == sizeof(ABCFLOAT));
    if (Buffer == NULL || !W32kFontWidthRange(First, Last, Chars, (Flags & NTGDI_GETCHARABCWIDTHS_INDICES) != 0, sizeof(ABC), &Count, &Bytes))
        return FALSE;
    if (Chars != NULL)
    {
        CapturedChars = W32kFontCaptureIn(Chars, (SIZE_T)Count * sizeof(WCHAR), sizeof(WCHAR));
        if (CapturedChars == NULL)
            return FALSE;
    }
    Captured = W32kFontAlloc(Bytes, TRUE);
    if (Captured == NULL)
    {
        W32kFontFree(CapturedChars);
        return FALSE;
    }
    Result = GreGetCharABCWidthsW(Handle, First, Last, CapturedChars, Flags, Captured);
    if (Result)
        Result = W32kFontCopyOut(Buffer, Captured, Bytes, sizeof(ULONG));
    W32kFontFree(Captured);
    W32kFontFree(CapturedChars);
    return Result;
}

DWORD
APIENTRY
NtGdiGetGlyphIndicesW(
    _In_ HDC Handle,
    _In_reads_opt_(Count) const WCHAR *String,
    _In_ INT Count,
    _Out_writes_opt_(Count) WORD *Indices,
    _In_ DWORD Flags)
{
    WCHAR *Captured;
    WORD *CapturedIndices;
    DWORD Result;

    if (Count == 0 && String == NULL && Indices == NULL)
        return GreGetFontGlyphCount(Handle);
    if (Count <= 0 || String == NULL || Indices == NULL)
        return GDI_ERROR;
    Captured = W32kFontCaptureIn(String, (SIZE_T)Count * sizeof(WCHAR), sizeof(WCHAR));
    if (Captured == NULL)
        return GDI_ERROR;
    CapturedIndices = W32kFontAlloc((SIZE_T)Count * sizeof(WORD), TRUE);
    if (CapturedIndices == NULL)
    {
        W32kFontFree(Captured);
        return GDI_ERROR;
    }
    Result = GreGetGlyphIndicesW(Handle, Captured, Count, CapturedIndices, Flags);
    if (Result != GDI_ERROR && !W32kFontCopyOut(Indices, CapturedIndices, (SIZE_T)Count * sizeof(WORD), sizeof(WORD)))
        Result = GDI_ERROR;
    W32kFontFree(CapturedIndices);
    W32kFontFree(Captured);
    return Result;
}

/* FIXME: the last argument is a TMDIFF output in the published prototype, whose layout is not published; it is read as Wine's options */
UINT
APIENTRY
NtGdiGetOutlineTextMetricsInternalW(
    _In_ HDC Handle,
    _In_ UINT Size,
    _Out_writes_bytes_opt_(Size) OUTLINETEXTMETRICW *Metrics,
    _In_ ULONG Options)
{
    OUTLINETEXTMETRICW *Captured;
    UINT Result;

    if (Metrics == NULL)
        return GreGetOutlineTextMetricsInternalW(Handle, 0, NULL, Options);
    if (Size == 0)
        return 0;
    Captured = W32kFontAlloc(max(Size, sizeof(*Captured)), TRUE);
    if (Captured == NULL)
        return 0;
    Result = GreGetOutlineTextMetricsInternalW(Handle, Size, Captured, Options);
    if (Result != 0 && !W32kFontCopyOut(Metrics, Captured, min(Result, Size), sizeof(ULONG)))
        Result = 0;
    W32kFontFree(Captured);
    return Result;
}

DWORD
APIENTRY
NtGdiGetFontData(
    _In_ HDC Handle,
    _In_ DWORD Table,
    _In_ DWORD Offset,
    _Out_writes_bytes_to_opt_(Length, return) PVOID Buffer,
    _In_ DWORD Length)
{
    PVOID Captured;
    DWORD Result;

    if (Buffer == NULL || Length == 0)
        return GreGetFontData(Handle, Table, Offset, NULL, 0);
    Captured = W32kFontAlloc(Length, TRUE);
    if (Captured == NULL)
        return GDI_ERROR;
    Result = GreGetFontData(Handle, Table, Offset, Captured, Length);
    if (Result != GDI_ERROR && !W32kFontCopyOut(Buffer, Captured, min(Result, Length), 1))
        Result = GDI_ERROR;
    W32kFontFree(Captured);
    return Result;
}

static
BOOLEAN
W32kFontIsDc(
    _In_ HDC Handle)
{
    PW32K_DC Dc = W32kReferenceDc(Handle);

    if (Dc == NULL)
        return FALSE;
    W32kDereferenceGdiObject(Dc);
    return TRUE;
}

DWORD
APIENTRY
NtGdiGetKerningPairs(
    _In_ HDC Handle,
    _In_ DWORD Count,
    _Out_writes_to_opt_(Count, return) KERNINGPAIR *Pairs)
{
    KERNINGPAIR *Captured;
    SIZE_T Bytes;
    DWORD Result;

    if (!W32kFontIsDc(Handle))
        return 0;
    if (Pairs == NULL)
        return GreGetKerningPairs(Handle, 0, NULL);
    if (Count == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (!W32kFontArraySize(Count, sizeof(KERNINGPAIR), &Bytes))
        return 0;
    Captured = W32kFontAlloc(Bytes, TRUE);
    if (Captured == NULL)
        return 0;
    Result = GreGetKerningPairs(Handle, Count, Captured);
    if (Result != 0 && !W32kFontCopyOut(Pairs, Captured, (SIZE_T)min(Result, Count) * sizeof(KERNINGPAIR), sizeof(ULONG)))
        Result = 0;
    W32kFontFree(Captured);
    return Result;
}

DWORD
APIENTRY
NtGdiGetGlyphOutline(
    _In_ HDC Handle,
    _In_ UINT Char,
    _In_ UINT Format,
    _Out_ GLYPHMETRICS *Metrics,
    _In_ DWORD Size,
    _Out_writes_bytes_opt_(Size) PVOID Buffer,
    _In_opt_ const MAT2 *Transform,
    _In_ BOOL IgnoreRotation)
{
    GLYPHMETRICS CapturedMetrics;
    MAT2 CapturedTransform;
    TEXTMETRICW Text;
    PVOID Captured = NULL;
    DWORD Result;

    /* The glyphs of a bitmap font have no outline */
    if (Metrics == NULL ||
        (GreGetTextMetricsW(Handle, &Text, 0) && !(Text.tmPitchAndFamily & (TMPF_VECTOR | TMPF_TRUETYPE))))
        return GDI_ERROR;
    if (Transform != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(Transform, sizeof(*Transform), 1);
            CapturedTransform = *Transform;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return GDI_ERROR);
        }
        _SEH2_END;
    }
    if (Buffer != NULL && Size != 0)
    {
        Captured = W32kFontAlloc(Size, TRUE);
        if (Captured == NULL)
            return GDI_ERROR;
    }
    RtlZeroMemory(&CapturedMetrics, sizeof(CapturedMetrics));
    Result = GreGetGlyphOutline(Handle, Char, Format, &CapturedMetrics, Captured != NULL ? Size : 0, Captured,
                                Transform != NULL ? &CapturedTransform : NULL, IgnoreRotation);
    if (Result != GDI_ERROR)
    {
        if (!W32kFontCopyOut(Metrics, &CapturedMetrics, sizeof(CapturedMetrics), 1) ||
            (Captured != NULL && !W32kFontCopyOut(Buffer, Captured, min(Result, Size), 1)))
            Result = GDI_ERROR;
    }
    W32kFontFree(Captured);
    return Result;
}

BOOL
APIENTRY
NtGdiGetRealizationInfo(
    _In_ HDC Handle,
    _Inout_ struct font_realization_info *Info)
{
    struct font_realization_info Captured;
    BOOL Result;

    RtlZeroMemory(&Captured, sizeof(Captured));
    _SEH2_TRY
    {
        ProbeForWrite(Info, FIELD_OFFSET(struct font_realization_info, file_count), sizeof(ULONG));
        Captured.size = Info->size;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Captured.size != sizeof(Captured) && Captured.size != FIELD_OFFSET(struct font_realization_info, file_count))
        return FALSE;
    Result = GreGetRealizationInfo(Handle, &Captured);
    if (Result && !W32kFontCopyOut(Info, &Captured, Captured.size, sizeof(ULONG)))
        return FALSE;
    return Result;
}

BOOL
APIENTRY
NtGdiGetCharWidthInfo(
    _In_ HDC Handle,
    _Out_ struct char_width_info *Info)
{
    struct char_width_info Captured;
    BOOL Result;

    RtlZeroMemory(&Captured, sizeof(Captured));
    Result = GreGetCharWidthInfo(Handle, &Captured);
    if (Result && !W32kFontCopyOut(Info, &Captured, sizeof(Captured), sizeof(ULONG)))
        return FALSE;
    return Result;
}

DWORD
APIENTRY
NtGdiGetFontUnicodeRanges(
    _In_ HDC Handle,
    _Out_opt_ GLYPHSET *GlyphSet)
{
    GLYPHSET *Captured;
    DWORD Needed;
    DWORD Result;

    if (!W32kFontIsDc(Handle))
        return 0;
    Needed = GreGetFontUnicodeRanges(Handle, NULL);
    if (GlyphSet == NULL || Needed < sizeof(GLYPHSET))
        return Needed;
    Captured = W32kFontAlloc(Needed, TRUE);
    if (Captured == NULL)
        return 0;
    Result = GreGetFontUnicodeRanges(Handle, Captured);
    if (Result != Needed || !W32kFontCopyOut(GlyphSet, Captured, Needed, sizeof(ULONG)))
        Result = 0;
    W32kFontFree(Captured);
    return Result;
}

BOOL
APIENTRY
NtGdiFontIsLinked(
    _In_ HDC Handle)
{
    return GreFontIsLinked(Handle);
}

BOOL
APIENTRY
NtGdiGetRasterizerCaps(
    _Out_writes_bytes_(Size) RASTERIZER_STATUS *Status,
    _In_ UINT Size)
{
    RASTERIZER_STATUS Captured;

    if (Status == NULL || Size == 0)
        return FALSE;
    RtlZeroMemory(&Captured, sizeof(Captured));
    if (!GreGetRasterizerCaps(&Captured, sizeof(Captured)))
        return FALSE;
    return W32kFontCopyOut(Status, &Captured, min(Size, sizeof(Captured)), sizeof(SHORT));
}

BOOL
APIENTRY
NtGdiEnumFonts(
    _In_ HDC Handle,
    _In_ ULONG Type,
    _In_ ULONG Win32Compat,
    _In_ ULONG FaceNameLength,
    _In_reads_opt_(FaceNameLength) const WCHAR *FaceName,
    _In_ ULONG Charset,
    _Inout_ ULONG *Count,
    _Out_writes_bytes_opt_(*Count) PVOID Buffer)
{
    WCHAR Face[LF_FACESIZE];
    ULONG CapturedCount;
    PVOID Captured = NULL;
    BOOL Result;

    RtlZeroMemory(Face, sizeof(Face));
    if (FaceNameLength >= LF_FACESIZE || (FaceNameLength != 0 && FaceName == NULL))
        return FALSE;
    _SEH2_TRY
    {
        ProbeForWrite(Count, sizeof(*Count), sizeof(ULONG));
        CapturedCount = *Count;
        if (FaceNameLength != 0)
        {
            ProbeForRead(FaceName, FaceNameLength * sizeof(WCHAR), sizeof(WCHAR));
            RtlCopyMemory(Face, FaceName, FaceNameLength * sizeof(WCHAR));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Buffer != NULL)
    {
        CapturedCount -= CapturedCount % sizeof(struct font_enum_entry);
        if (CapturedCount != 0)
        {
            Captured = W32kFontAlloc(CapturedCount, TRUE);
            if (Captured == NULL)
                return FALSE;
        }
    }
    else
    {
        CapturedCount = 0;
    }
    Result = GreEnumFonts(Handle, Type, Win32Compat, FaceNameLength, Face, Charset, &CapturedCount,
                          Buffer != NULL ? Captured : NULL);
    if (Result && Captured != NULL && !W32kFontCopyOut(Buffer, Captured, CapturedCount, sizeof(ULONG)))
        Result = FALSE;
    if (!W32kFontCopyOut(Count, &CapturedCount, sizeof(CapturedCount), sizeof(ULONG)))
        Result = FALSE;
    W32kFontFree(Captured);
    return Result;
}

BOOL
APIENTRY
NtGdiSetTextJustification(
    _In_ HDC Handle,
    _In_ INT Extra,
    _In_ INT Breaks)
{
    return GreSetTextJustification(Handle, Extra, Breaks);
}

static
WCHAR *
W32kFontCapturePaths(
    _In_reads_(Size) const WCHAR *Paths,
    _In_ ULONG Size)
{
    WCHAR *Captured;

    if (Paths == NULL || Size == 0 || Size > W32K_FONT_PATH_CHARS)
        return NULL;
    Captured = W32kFontAlloc(((SIZE_T)Size + 1) * sizeof(WCHAR), TRUE);
    if (Captured == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(Paths, (SIZE_T)Size * sizeof(WCHAR), sizeof(WCHAR));
        RtlCopyMemory(Captured, Paths, (SIZE_T)Size * sizeof(WCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kFontFree(Captured);
        Captured = NULL;
    }
    _SEH2_END;
    if (Captured != NULL && Captured[Size - 1] != 0)
    {
        W32kFontFree(Captured);
        Captured = NULL;
    }
    return Captured;
}

INT
APIENTRY
NtGdiAddFontResourceW(
    _In_reads_(Size) const WCHAR *Paths,
    _In_ ULONG Size,
    _In_ ULONG Files,
    _In_ DWORD Flags,
    _In_ DWORD ThreadId,
    _In_opt_ PVOID Design)
{
    WCHAR *Captured;
    INT Result;

    UNREFERENCED_PARAMETER(Design);
    Captured = W32kFontCapturePaths(Paths, Size);
    if (Captured == NULL)
        return 0;
    if (Files == 2)
    {
        Result = W32kAddType1Font(Captured, Size, Flags);
        if (Result != 0 && !(Flags & FR_PRIVATE))
            GrePublicFontsChanged();
        W32kFontFree(Captured);
        return Result;
    }
    W32kFontEnsureLoaded();
    /* TODO: the DESIGNVECTOR of multiple master fonts */
    Result = GreAddFontResourceW(Captured, Size, Files, Flags, ThreadId, NULL);
    W32kFontFree(Captured);
    return Result;
}

BOOL
APIENTRY
NtGdiRemoveFontResourceW(
    _In_reads_(Size) const WCHAR *Paths,
    _In_ ULONG Size,
    _In_ ULONG Files,
    _In_ DWORD Flags,
    _In_ DWORD ThreadId,
    _In_opt_ PVOID Design)
{
    WCHAR *Captured;
    BOOL Result;

    UNREFERENCED_PARAMETER(Design);
    Captured = W32kFontCapturePaths(Paths, Size);
    if (Captured == NULL)
        return FALSE;
    if (Files == 2)
    {
        Result = W32kRemoveType1Font(Captured, Size, Flags);
        if (Result && !(Flags & FR_PRIVATE))
            GrePublicFontsChanged();
        W32kFontFree(Captured);
        return Result;
    }
    W32kFontEnsureLoaded();
    Result = GreRemoveFontResourceW(Captured, Size, Files, Flags, ThreadId, NULL);
    W32kFontFree(Captured);
    return Result;
}

#define W32K_FONTDIR_SIZE 251

ULONG
APIENTRY
NtGdiMakeFontDir(
    _In_ FLONG Embed,
    _Out_writes_bytes_(Size) PBYTE Buffer,
    _In_ UINT Size,
    _In_reads_bytes_(PathSize) LPWSTR Path,
    _In_ UINT PathSize)
{
    UCHAR FontDir[W32K_FONTDIR_SIZE];
    NTSTATUS Status = STATUS_SUCCESS;
    WCHAR *Captured;
    ULONG Result;

    if (Buffer == NULL || Path == NULL || Size < W32K_FONTDIR_SIZE || PathSize <= sizeof(WCHAR) ||
        PathSize > UNICODE_STRING_MAX_BYTES || (PathSize % sizeof(WCHAR)) != 0)
        return 0;
    Captured = W32kFontAlloc(PathSize, FALSE);
    if (Captured == NULL)
        return 0;
    _SEH2_TRY
    {
        ProbeForRead(Path, PathSize, sizeof(WCHAR));
        RtlCopyMemory(Captured, Path, PathSize);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kFontFree(Captured);
        return 0;
    }
    W32kFontEnsureLoaded();
    Result = GreMakeFontDir(Embed, FontDir, sizeof(FontDir), Captured, PathSize);
    W32kFontFree(Captured);
    if (Result != 0 && !W32kFontCopyOut(Buffer, FontDir, sizeof(FontDir), 1))
        Result = 0;
    return Result;
}

HANDLE
APIENTRY
NtGdiAddFontMemResourceEx(
    _In_reads_bytes_(Size) const VOID *Buffer,
    _In_ DWORD Size,
    _In_reads_bytes_opt_(DesignSize) const DESIGNVECTOR *Design,
    _In_ ULONG DesignSize,
    _Out_ PDWORD UserCount)
{
    NTSTATUS Status = STATUS_SUCCESS;
    DWORD Count = 0;
    HANDLE Result;
    PVOID Copy;

    UNREFERENCED_PARAMETER(Design);
    UNREFERENCED_PARAMETER(DesignSize);
    if (Buffer == NULL || Size == 0 || UserCount == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (Size > W32K_UMFD_MAX_DATA)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Copy = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_GDIFULL);
    if (Copy == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    _SEH2_TRY
    {
        ProbeForRead(Buffer, Size, sizeof(UCHAR));
        RtlCopyMemory(Copy, Buffer, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Copy, W32K_TAG_GDIFULL);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    W32kFontEnsureLoaded();
    /* TODO: the DESIGNVECTOR of multiple master fonts */
    Result = GreAddFontMemResourceEx(Copy, Size, NULL, 0, &Count);
    ExFreePoolWithTag(Copy, W32K_TAG_GDIFULL);
    if (Result == NULL)
        return NULL;
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(DWORD));
        *UserCount = Count;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        GreRemoveFontMemResourceEx(Result);
        return NULL;
    }
    return Result;
}

BOOL
APIENTRY
NtGdiRemoveFontMemResourceEx(
    _In_ HANDLE Handle)
{
    W32kFontEnsureLoaded();
    return GreRemoveFontMemResourceEx(Handle);
}

BOOL
APIENTRY
NtGdiGetFontFileData(
    _In_ DWORD InstanceId,
    _In_ DWORD FileIndex,
    _Inout_ UINT64 *Offset,
    _Out_writes_bytes_(BufferSize) PVOID Buffer,
    _In_ SIZE_T BufferSize)
{
    UINT64 CapturedOffset;
    PVOID Captured;
    BOOL Result;

    if (Buffer == NULL || BufferSize == 0 || BufferSize > MAXULONG)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(Offset, sizeof(*Offset), sizeof(ULONG));
        CapturedOffset = *Offset;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    Captured = W32kFontAlloc(BufferSize, TRUE);
    if (Captured == NULL)
        return FALSE;
    Result = GreGetFontFileData(InstanceId, FileIndex, &CapturedOffset, Captured, BufferSize);
    if (Result && !W32kFontCopyOut(Buffer, Captured, BufferSize, 1))
        Result = FALSE;
    W32kFontFree(Captured);
    return Result;
}

BOOL
APIENTRY
NtGdiGetFontFileInfo(
    _In_ DWORD InstanceId,
    _In_ DWORD FileIndex,
    _Out_writes_bytes_(Size) struct font_fileinfo *Info,
    _In_ SIZE_T Size,
    _Out_opt_ SIZE_T *Needed)
{
    struct font_fileinfo *Captured = NULL;
    SIZE_T CapturedNeeded = 0;
    BOOL Result;

    if (Size > MAXULONG)
        return FALSE;
    if (Info != NULL && Size != 0)
    {
        Captured = W32kFontAlloc(Size, TRUE);
        if (Captured == NULL)
            return FALSE;
    }
    Result = GreGetFontFileInfo(InstanceId, FileIndex, Captured, Captured != NULL ? Size : 0, &CapturedNeeded);
    if (Result && Captured != NULL && !W32kFontCopyOut(Info, Captured, Size, sizeof(ULONG)))
        Result = FALSE;
    if (Needed != NULL && !W32kFontCopyOut(Needed, &CapturedNeeded, sizeof(CapturedNeeded), sizeof(ULONG_PTR)))
        Result = FALSE;
    W32kFontFree(Captured);
    return Result;
}

INT
APIENTRY
NtGdiExtEscape(
    _In_opt_ HDC Handle,
    _In_reads_opt_(DriverLength) WCHAR *Driver,
    _In_ INT DriverLength,
    _In_ INT Escape,
    _In_ INT InputSize,
    _In_reads_bytes_opt_(InputSize) const char *Input,
    _In_ INT OutputSize,
    _Out_writes_bytes_opt_(OutputSize) char *Output)
{
    if (Escape == W32K_UMFD_ESCAPE && Handle == NULL && Driver == NULL)
        return W32kUmfdEscape(InputSize, Input, OutputSize, Output);
    if (Escape == W32K_DWM_ESCAPE && Handle == NULL && Driver == NULL && OutputSize == 0)
        return W32kDwmEscape(InputSize, Input);
    /* TODO: the escapes of printer drivers and of a device named by the caller */
    if (Driver != NULL)
        return -1;
    return W32kDisplayEscape(Handle, Escape, InputSize, Input, OutputSize, Output);
}

static
BOOL
W32kExtTextOutCaptured(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _In_ UINT Flags,
    _In_opt_ const RECT *CapturedRect,
    _In_reads_opt_(Count) const WCHAR *String,
    _In_ UINT Count,
    _In_reads_opt_(_Inexpressible_(Count)) const INT *Dx,
    _In_ DWORD CodePage)
{
    WCHAR *Captured = NULL;
    INT *CapturedDx = NULL;
    PW32K_DC Dc;
    SIZE_T DxBytes;
    BOOL Result;

    if (Flags & ~W32K_TEXT_OPTIONS)
        return FALSE;
    if ((Flags & ETO_PDY) && Dx == NULL && Count != 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Dc = W32kReferenceDc(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kDereferenceGdiObject(Dc);
    if (Count > INT_MAX || !W32kFontArraySize(Count, (Flags & ETO_PDY) ? 2 * sizeof(INT) : sizeof(INT), &DxBytes))
        return FALSE;
    if (Count != 0)
    {
        if (String == NULL)
            return FALSE;
        Captured = W32kFontCaptureIn(String, (SIZE_T)Count * sizeof(WCHAR), sizeof(WCHAR));
        if (Captured == NULL)
            return FALSE;
        if (Dx != NULL)
        {
            CapturedDx = W32kFontCaptureIn(Dx, DxBytes, 1);
            if (CapturedDx == NULL)
            {
                W32kFontFree(Captured);
                return FALSE;
            }
        }
    }
    W32kMergeFramesUnder(Handle, NULL);
    Result = GreExtTextOutW(Handle, X, Y, Flags, CapturedRect, Captured, Count, CapturedDx, CodePage);
    W32kFontFree(CapturedDx);
    W32kFontFree(Captured);
    return Result;
}

BOOL
APIENTRY
NtGdiExtTextOutW(
    _In_ HDC Handle,
    _In_ INT X,
    _In_ INT Y,
    _In_ UINT Flags,
    _In_opt_ const RECT *Rect,
    _In_reads_opt_(Count) const WCHAR *String,
    _In_ UINT Count,
    _In_reads_opt_(_Inexpressible_(Count)) const INT *Dx,
    _In_ DWORD CodePage)
{
    RECT CapturedRect;

    if (Rect != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(Rect, sizeof(*Rect), sizeof(ULONG));
            CapturedRect = *Rect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
    }
    return W32kExtTextOutCaptured(Handle, X, Y, Flags, Rect != NULL ? &CapturedRect : NULL, String, Count, Dx,
                                  CodePage);
}

BOOL
APIENTRY
NtGdiPolyTextOutW(
    _In_ HDC Handle,
    _In_reads_(Count) POLYTEXTW *UserTexts,
    _In_ UINT Count,
    _In_ DWORD CodePage)
{
    POLYTEXTW *Texts;
    SIZE_T Bytes;
    UINT Index;
    BOOL Result = TRUE;

    if (Count == 0)
        return TRUE;
    if (Count > INT_MAX || !W32kFontArraySize(Count, sizeof(POLYTEXTW), &Bytes))
        return FALSE;
    Texts = W32kFontCaptureIn(UserTexts, Bytes, sizeof(ULONG_PTR));
    if (Texts == NULL)
        return FALSE;
    for (Index = 0; Index < Count && Result; Index++)
    {
        Result = W32kExtTextOutCaptured(Handle, Texts[Index].x, Texts[Index].y, Texts[Index].uiFlags,
                                        &Texts[Index].rcl, Texts[Index].lpstr, Texts[Index].n, Texts[Index].pdx,
                                        CodePage);
    }
    W32kFontFree(Texts);
    return Result;
}

BOOL
APIENTRY
NtGdiGetTextExtent(
    _In_ HDC Handle,
    _In_reads_(Count) LPWSTR String,
    _In_ INT Count,
    _Out_ LPSIZE Size,
    _In_ UINT Flags)
{
    return NtGdiGetTextExtentExW(Handle, String, Count, 0, NULL, NULL, Size, Flags);
}

/* FIXME: the character set in the high word and the code page in the low word stand in until measured */
DWORD
APIENTRY
NtGdiGetCharSet(
    _In_ HDC Handle)
{
    W32K_DC_ATTR Attr;
    PW32K_DC Dc;
    UINT CharSet;

    CharSet = GreGetTextCharsetInfo(Handle, NULL, 0);
    Dc = W32kLockDc(Handle);
    if (Dc == NULL)
        return 0;
    W32kDcReadAttr(Dc, &Attr);
    W32kUnlockDc(Dc);
    ASSERT(CharSet <= 0xFF);
    return ((DWORD)CharSet << 16) | (Attr.FontCodePage & 0xFFFF);
}

UINT
APIENTRY
NtGdiGetPublicFontTableChangeCookie(VOID)
{
    return GreGetPublicFontTableChangeCookie();
}

BOOL
APIENTRY
NtGdiAnyLinkedFonts(VOID)
{
    return GreAnyLinkedFonts();
}

BOOL
APIENTRY
NtGdiWaitForTextReady(VOID)
{
    /* The fonts of the session load synchronously at logon, so text is ready once a caller runs */
    return TRUE;
}

static
INT *
W32kKerningForString(
    _In_ HDC Handle,
    _In_reads_(Count) const WCHAR *String,
    _In_ INT Count,
    _Out_ INT *Total)
{
    KERNINGPAIR *Pairs = NULL;
    SIZE_T Bytes;
    DWORD PairCount;
    DWORD Pair;
    INT *Kerning;
    INT Index;

    *Total = 0;
    if (!W32kFontArraySize((SIZE_T)Count, sizeof(INT), &Bytes))
        return NULL;
    Kerning = W32kFontAlloc(Bytes, TRUE);
    if (Kerning == NULL)
        return NULL;
    PairCount = GreGetKerningPairs(Handle, 0, NULL);
    if (PairCount == 0)
        return Kerning;
    if (!W32kFontArraySize(PairCount, sizeof(*Pairs), &Bytes))
        return Kerning;
    Pairs = W32kFontAlloc(Bytes, TRUE);
    if (Pairs == NULL)
    {
        W32kFontFree(Kerning);
        return NULL;
    }
    PairCount = GreGetKerningPairs(Handle, PairCount, Pairs);
    for (Index = 0; Index + 1 < Count; Index++)
    {
        for (Pair = 0; Pair < PairCount; Pair++)
        {
            if (Pairs[Pair].wFirst == String[Index] && Pairs[Pair].wSecond == String[Index + 1])
            {
                Kerning[Index] = Pairs[Pair].iKernAmount;
                *Total += Pairs[Pair].iKernAmount;
                break;
            }
        }
    }
    W32kFontFree(Pairs);
    return Kerning;
}

/* TODO: GCP_REORDER, GCP_LIGATE, GCP_GLYPHSHAPE, GCP_DIACRITIC, GCP_KASHIDA, GCP_JUSTIFY and lpClass, which the language pack does in user mode for complex scripts; the output stays in logical order */
/* FIXME: the extent returned with GCP_MAXEXTENT is that of the whole string, and nMaxFit is written only with GCP_MAXEXTENT */
DWORD
APIENTRY
NtGdiGetCharacterPlacementW(
    _In_ HDC Handle,
    _In_reads_(Count) LPWSTR String,
    _In_ INT Count,
    _In_ INT MaxExtent,
    _Inout_opt_ LPGCP_RESULTSW UserResults,
    _In_ DWORD Flags)
{
    GCP_RESULTSW Results;
    WCHAR *Captured;
    WORD *Glyphs = NULL;
    INT *Kerning = NULL;
    INT *Dx;
    INT KernTotal = 0;
    INT Fit = 0;
    INT Index;
    SIZE Size;
    SIZE_T Bytes;
    INT KernSum;
    UINT SetCount;
    DWORD Extent;
    BOOLEAN Faulted = FALSE;

    if (Count <= 0 || String == NULL || !W32kFontArraySize((SIZE_T)Count, sizeof(INT), &Bytes))
        return 0;
    Captured = W32kFontCaptureIn(String, (SIZE_T)Count * sizeof(WCHAR), sizeof(WCHAR));
    if (Captured == NULL)
        return 0;
    Dx = W32kFontAlloc(Bytes, TRUE);
    if (Dx == NULL || !GreGetTextExtentExW(Handle, Captured, Count, 0, NULL, Dx, &Size, 0))
    {
        W32kFontFree(Dx);
        W32kFontFree(Captured);
        return 0;
    }
    if (Flags & GCP_USEKERNING)
    {
        Kerning = W32kKerningForString(Handle, Captured, Count, &KernTotal);
        if (Kerning == NULL)
        {
            W32kFontFree(Dx);
            W32kFontFree(Captured);
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return 0;
        }
    }
    Extent = MAKELONG(Size.cx + KernTotal, Size.cy);
    if (UserResults == NULL)
    {
        W32kFontFree(Kerning);
        W32kFontFree(Dx);
        W32kFontFree(Captured);
        return Extent;
    }

    _SEH2_TRY
    {
        ProbeForWrite(UserResults, sizeof(*UserResults), sizeof(ULONG));
        Results = *UserResults;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Faulted = TRUE;
    }
    _SEH2_END;
    if (Faulted)
    {
        W32kFontFree(Kerning);
        W32kFontFree(Dx);
        W32kFontFree(Captured);
        return 0;
    }

    SetCount = min((UINT)Count, Results.nGlyphs);
    if (Results.lpGlyphs != NULL && SetCount != 0)
    {
        Glyphs = W32kFontAlloc((SIZE_T)SetCount * sizeof(WORD), TRUE);
        if (Glyphs == NULL || GreGetGlyphIndicesW(Handle, Captured, (INT)SetCount, Glyphs, 0) == GDI_ERROR)
        {
            W32kFontFree(Glyphs);
            Glyphs = NULL;
        }
    }
    if (Flags & GCP_MAXEXTENT)
    {
        KernSum = 0;
        for (Fit = 0; Fit < Count; Fit++)
        {
            if (Dx[Fit] + KernSum > MaxExtent)
                break;
            if (Kerning != NULL)
                KernSum += Kerning[Fit];
        }
    }

    _SEH2_TRY
    {
        if (Results.lpOutString != NULL)
        {
            ProbeForWrite(Results.lpOutString, (SIZE_T)SetCount * sizeof(WCHAR), sizeof(WCHAR));
            RtlCopyMemory(Results.lpOutString, Captured, (SIZE_T)SetCount * sizeof(WCHAR));
        }
        if (Results.lpOrder != NULL)
        {
            ProbeForWrite(Results.lpOrder, (SIZE_T)SetCount * sizeof(UINT), sizeof(UINT));
            for (Index = 0; Index < (INT)SetCount; Index++)
                Results.lpOrder[Index] = (UINT)Index;
        }
        if (Results.lpDx != NULL)
        {
            ProbeForWrite(Results.lpDx, (SIZE_T)SetCount * sizeof(INT), sizeof(INT));
            for (Index = 0; Index < (INT)SetCount; Index++)
            {
                Results.lpDx[Index] = Dx[Index] - (Index > 0 ? Dx[Index - 1] : 0) +
                                      (Kerning != NULL ? Kerning[Index] : 0);
            }
        }
        if (Results.lpCaretPos != NULL && SetCount != 0)
        {
            ProbeForWrite(Results.lpCaretPos, (SIZE_T)SetCount * sizeof(INT), sizeof(INT));
            KernSum = 0;
            Results.lpCaretPos[0] = 0;
            for (Index = 1; Index < (INT)SetCount; Index++)
            {
                if (Kerning != NULL)
                    KernSum += Kerning[Index - 1];
                Results.lpCaretPos[Index] = Dx[Index - 1] + KernSum;
            }
        }
        if (Glyphs != NULL)
        {
            ProbeForWrite(Results.lpGlyphs, (SIZE_T)SetCount * sizeof(WCHAR), sizeof(WCHAR));
            for (Index = 0; Index < (INT)SetCount; Index++)
                Results.lpGlyphs[Index] = Glyphs[Index];
        }
        UserResults->nGlyphs = SetCount;
        if (Flags & GCP_MAXEXTENT)
            UserResults->nMaxFit = Fit;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Faulted = TRUE;
    }
    _SEH2_END;

    W32kFontFree(Glyphs);
    W32kFontFree(Kerning);
    W32kFontFree(Dx);
    W32kFontFree(Captured);
    return Faulted ? 0 : Extent;
}

/* FIXME: the results and last errors of the services below stand in until measured */
typedef struct _W32K_FONT_SETTING_SESSION
{
    volatile LONG W32kFontEnumeration;
    volatile LONG W32kEudcEnabled;
} W32K_FONT_SETTING_SESSION;

static
VOID
NTAPI
W32kInitializeFontSettingSession(
    _Inout_ PVOID Part)
{
    W32K_FONT_SETTING_SESSION *Session = Part;

    Session->W32kEudcEnabled = TRUE;
}

W32K_DEFINE_SESSION_PART(W32kFontSettingSession, W32K_FONT_SETTING_SESSION, W32kInitializeFontSettingSession);

#define W32kFontSettingSessionOf() W32K_FULL_SESSION(W32kFontSettingSession, W32K_FONT_SETTING_SESSION)
#define W32kFontEnumeration (W32kFontSettingSessionOf()->W32kFontEnumeration)
#define W32kEudcEnabled (W32kFontSettingSessionOf()->W32kEudcEnabled)

DWORD
APIENTRY
NtGdiGetGlyphIndicesWInternal(
    _In_ HDC Handle,
    _In_reads_opt_(Count) LPWSTR String,
    _In_ INT Count,
    _Out_writes_opt_(Count) LPWORD Indices,
    _In_ DWORD Mode,
    _In_ BOOL Subset)
{
    /* TODO: the glyph subset of a font embedded in a spool file */
    UNREFERENCED_PARAMETER(Subset);
    return NtGdiGetGlyphIndicesW(Handle, String, Count, Indices, Mode);
}

ULONG
APIENTRY
NtGdiSetFontEnumeration(
    _In_ ULONG Type)
{
    /* TODO: act on the enumeration flags */
    return (ULONG)InterlockedExchange(&W32kFontEnumeration, (LONG)Type);
}

ULONG
APIENTRY
NtGdiQueryFontAssocInfo(
    _In_ HDC Handle)
{
    /* TODO: the charset of the association font once font association is kept */
    UNREFERENCED_PARAMETER(Handle);
    return 0;
}

BOOL
APIENTRY
NtGdiEnableEudc(
    _In_ BOOL Enable)
{
    /* TODO: link the end user defined characters into the fonts while they are enabled */
    InterlockedExchange(&W32kEudcEnabled, Enable ? TRUE : FALSE);
    return TRUE;
}

BOOL
APIENTRY
NtGdiEudcLoadUnloadLink(
    _In_reads_opt_(BaseChars) LPCWSTR BaseFaceName,
    _In_ UINT BaseChars,
    _In_reads_(PathChars) LPCWSTR EudcFontPath,
    _In_ UINT PathChars,
    _In_ INT Priority,
    _In_ INT LinkType,
    _In_ BOOL Load)
{
    /* TODO: load and unload the end user defined character fonts */
    UNREFERENCED_PARAMETER(BaseFaceName);
    UNREFERENCED_PARAMETER(BaseChars);
    UNREFERENCED_PARAMETER(EudcFontPath);
    UNREFERENCED_PARAMETER(PathChars);
    UNREFERENCED_PARAMETER(Priority);
    UNREFERENCED_PARAMETER(LinkType);
    UNREFERENCED_PARAMETER(Load);
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

ULONG
APIENTRY
NtGdiGetEudcTimeStampEx(
    _In_reads_opt_(BaseChars) LPWSTR BaseFaceName,
    _In_ ULONG BaseChars,
    _In_ BOOL SystemTimeStamp)
{
    UNREFERENCED_PARAMETER(BaseFaceName);
    UNREFERENCED_PARAMETER(BaseChars);
    UNREFERENCED_PARAMETER(SystemTimeStamp);
    return 0;
}

/* TODO: the fonts a spool file embeds; the process holds none, so the services below find nothing */
ULONG
APIENTRY
NtGdiGetEmbedFonts(VOID)
{
    return 0;
}

BOOL
APIENTRY
NtGdiAddEmbFontToDC(
    _In_ HDC Handle,
    _In_ PVOID *FontId)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(FontId);
    return FALSE;
}

BOOL
APIENTRY
NtGdiChangeGhostFont(
    _In_ PVOID *FontId,
    _In_ BOOL Load)
{
    UNREFERENCED_PARAMETER(FontId);
    UNREFERENCED_PARAMETER(Load);
    return FALSE;
}

BOOL
APIENTRY
NtGdiUnmapMemFont(
    _In_ PVOID View)
{
    UNREFERENCED_PARAMETER(View);
    return FALSE;
}

BOOL
APIENTRY
NtGdiRemoveMergeFont(
    _In_ HDC Handle,
    _In_ PVOID FontId)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(FontId);
    return FALSE;
}

BOOL
APIENTRY
NtGdiAddRemoteMMInstanceToDC(
    _In_ HDC Handle,
    _In_reads_bytes_(Size) PVOID DesignVector,
    _In_ ULONG Size)
{
    /* TODO: multiple master font instances */
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(DesignVector);
    UNREFERENCED_PARAMETER(Size);
    return FALSE;
}

BOOL
APIENTRY
NtGdiAddRemoteFontToDC(
    _In_ HDC Handle,
    _In_reads_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size,
    _In_opt_ PVOID FontId)
{
    NTSTATUS Status = STATUS_SUCCESS;
    HANDLE Result;
    DWORD Count = 0;
    PVOID Copy;

    UNREFERENCED_PARAMETER(FontId);
    /* FIXME: the font is added to the process instead of the DC alone */
    UNREFERENCED_PARAMETER(Handle);
    if (Buffer == NULL || Size == 0 || Size > W32K_UMFD_MAX_DATA)
        return FALSE;
    Copy = ExAllocatePoolWithTag(PagedPool, Size, W32K_TAG_GDIFULL);
    if (Copy == NULL)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(Buffer, Size, sizeof(UCHAR));
        RtlCopyMemory(Copy, Buffer, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Copy, W32K_TAG_GDIFULL);
        return FALSE;
    }
    W32kFontEnsureLoaded();
    Result = GreAddFontMemResourceEx(Copy, Size, NULL, 0, &Count);
    ExFreePoolWithTag(Copy, W32K_TAG_GDIFULL);
    return Result != NULL;
}

NTSTATUS
APIENTRY
NtGdiAddInitialFonts(VOID)
{
    W32kFontEnsureLoaded();
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
NtGdiGetProcessSessionFonts(
    _In_ HANDLE Process,
    _Out_writes_(*FileCount) HANDLE *Files,
    _Inout_ DWORD *FileCount,
    _Out_writes_all_(*PathsSize) PWSTR Paths,
    _Inout_ DWORD *PathsSize)
{
    /* TODO: hand the session's font files to the font driver host */
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Files);
    UNREFERENCED_PARAMETER(FileCount);
    UNREFERENCED_PARAMETER(Paths);
    UNREFERENCED_PARAMETER(PathsSize);
    return STATUS_NOT_SUPPORTED;
}

/* TODO: universal font ids for spool files and font linking; no font has one yet, so the services below find none */
BOOL
APIENTRY
NtGdiGetUFI(
    _In_ HDC Handle,
    _Out_ PVOID FontId,
    _Out_opt_ DESIGNVECTOR *Design,
    _Out_ ULONG *DesignSize,
    _Out_ ULONG *BaseCheckSum,
    _Out_ FLONG *Flags)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(FontId);
    UNREFERENCED_PARAMETER(Design);
    UNREFERENCED_PARAMETER(DesignSize);
    UNREFERENCED_PARAMETER(BaseCheckSum);
    UNREFERENCED_PARAMETER(Flags);
    return FALSE;
}

BOOL
APIENTRY
NtGdiGetEmbUFI(
    _In_ HDC Handle,
    _Out_ PVOID FontId,
    _Out_opt_ DESIGNVECTOR *Design,
    _Out_ ULONG *DesignSize,
    _Out_ ULONG *BaseCheckSum,
    _Out_ FLONG *Flags,
    _Out_ PVOID *EmbedFontId)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(FontId);
    UNREFERENCED_PARAMETER(Design);
    UNREFERENCED_PARAMETER(DesignSize);
    UNREFERENCED_PARAMETER(BaseCheckSum);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(EmbedFontId);
    return FALSE;
}

INT
APIENTRY
NtGdiQueryFonts(
    _Out_writes_(Count) PVOID FontIds,
    _In_ ULONG Count,
    _Out_ PLARGE_INTEGER TimeStamp)
{
    UNREFERENCED_PARAMETER(FontIds);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(TimeStamp);
    return 0;
}

BOOL
APIENTRY
NtGdiForceUFIMapping(
    _In_ HDC Handle,
    _In_ PVOID FontId)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(FontId);
    return FALSE;
}

BOOL
APIENTRY
NtGdiGetUFIPathname(
    _In_ PVOID FontId,
    _Out_ ULONG *Chars,
    _Out_writes_to_opt_(MAX_PATH * 3, *Chars) LPWSTR Pathname,
    _Out_opt_ ULONG *Files,
    _In_ FLONG Flags,
    _Out_opt_ BOOL *MemoryFont,
    _Out_opt_ ULONG *ViewSize,
    _Out_opt_ PVOID View,
    _Out_opt_ BOOL *Collection,
    _Out_opt_ ULONG *CollectionIndex)
{
    UNREFERENCED_PARAMETER(FontId);
    UNREFERENCED_PARAMETER(Chars);
    UNREFERENCED_PARAMETER(Pathname);
    UNREFERENCED_PARAMETER(Files);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(MemoryFont);
    UNREFERENCED_PARAMETER(ViewSize);
    UNREFERENCED_PARAMETER(View);
    UNREFERENCED_PARAMETER(Collection);
    UNREFERENCED_PARAMETER(CollectionIndex);
    return FALSE;
}

INT
APIENTRY
NtGdiGetLinkedUFIs(
    _In_ HDC Handle,
    _Out_writes_opt_(Count) PVOID FontIds,
    _In_ INT Count)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(FontIds);
    UNREFERENCED_PARAMETER(Count);
    return 0;
}

BOOL
APIENTRY
NtGdiSetLinkedUFIs(
    _In_ HDC Handle,
    _In_reads_(Count) PVOID FontIds,
    _In_ ULONG Count)
{
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(FontIds);
    UNREFERENCED_PARAMETER(Count);
    return FALSE;
}

BOOL
APIENTRY
NtGdiGetFontResourceInfoInternalW(
    _In_reads_(Chars) LPWSTR Files,
    _In_ ULONG Chars,
    _In_ ULONG FileCount,
    _In_ UINT Size,
    _Out_ LPDWORD Written,
    _Out_writes_bytes_(Size) LPVOID Buffer,
    _In_ DWORD Type)
{
    PVOID Captured = NULL;
    WCHAR *Path;
    UINT Needed = 0;
    BOOL Result = FALSE;

    if (FileCount != 1 || Type > 5 || Size > W32K_FONT_INFO_MAX)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Size != 0 && Buffer == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Path = W32kFontCapturePaths(Files, Chars);
    if (Path == NULL)
        return FALSE;
    if (Size != 0)
    {
        Captured = W32kFontAlloc(Size, TRUE);
        if (Captured == NULL)
        {
            W32kFontFree(Path);
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
    }
    W32kFontEnsureLoaded();
    if (Type <= 2)
    {
        Result = GreGetFontResourceInfo(Path, Type, Size, Captured, &Needed);
    }
    else if (GreGetFontResourceInfo(Path, 0, 0, NULL, &Needed))
    {
        Result = TRUE;
        if (Type == 4)
        {
            PCWSTR Name = Path;

            if (wcsncmp(Name, L"\\??\\", 4) == 0)
                Name += 4;
            Needed = (UINT)((wcslen(Name) + 1) * sizeof(WCHAR));
            if (Size >= Needed)
                RtlCopyMemory(Captured, Name, Needed);
        }
        else
        {
            Needed = sizeof(ULONG);
            if (Size >= Needed)
                *(PULONG)Captured = Type == 3;
        }
    }
    if (Result && Size != 0 && Size < Needed)
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        Result = FALSE;
    }
    if (Result && Size != 0)
        Result = W32kFontCopyOut(Buffer, Captured, Needed, sizeof(UCHAR));
    if (Result)
        Result = W32kFontCopyOut(Written, &Needed, sizeof(Needed), sizeof(ULONG));
    W32kFontFree(Captured);
    W32kFontFree(Path);
    return Result;
}

BOOL
APIENTRY
NtGdiGetETM(
    _In_ HDC Handle,
    _Out_opt_ PVOID Metrics)
{
    /* FIXME: extended text metrics come from printer fonts only; every DC reports none */
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Metrics);
    return FALSE;
}

BOOL
APIENTRY
NtGdiGetWidthTable(
    _In_ HDC Handle,
    _In_ ULONG Special,
    _In_reads_(Count) const WCHAR *Chars,
    _In_ ULONG Count,
    _Out_writes_(Count) USHORT *Widths,
    _Out_opt_ PVOID WidthData,
    _Out_ FLONG *Info)
{
    /* TODO: the width table gdi32 caches for the selected font; without it gdi32 asks for each width */
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Special);
    UNREFERENCED_PARAMETER(Chars);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Widths);
    UNREFERENCED_PARAMETER(WidthData);
    UNREFERENCED_PARAMETER(Info);
    return FALSE;
}

UINT
APIENTRY
NtGdiGetStringBitmapW(
    _In_ HDC Handle,
    _In_ LPWSTR String,
    _In_ UINT Count,
    _In_ UINT Size,
    _Out_writes_bytes_(Size) BYTE *Bitmap)
{
    /* TODO: the string bitmaps of the IME */
    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(String);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Bitmap);
    return 0;
}
