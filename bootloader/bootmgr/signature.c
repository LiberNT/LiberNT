/*
 * PROJECT:     LiberNT Boot Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Give a disk written from a LiberNT image its own signature before the first start
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <bl.h>
#include <sha256.h>

#define BM_SIGNATURE_STATE    L"\\EFI\\LiberNT\\Boot\\disk.sig"
#define BM_SIGNATURE_PREFIX   "Signature="
#define BM_SIGNATURE_REQUIRED "required"
#define BM_SIGNATURE_COMPLETE "complete"
#define BM_SIGNATURE_DIGITS   8
#define BM_SIGNATURE_VALUE    (sizeof(BM_SIGNATURE_PREFIX) - 1)
#define BM_SIGNATURE_CHARS    (sizeof(BM_SIGNATURE_PREFIX BM_SIGNATURE_REQUIRED "\r\n") - 1)
#define BM_SIGNATURE_ATTEMPTS 16

static const PCWSTR BmSignatureStores[] =
{
    L"\\EFI\\LiberNT\\Boot\\BCD",
    L"\\Boot\\BCD",
};

static
BOOLEAN
BmReadSignatureState(
    _Out_writes_z_(BM_SIGNATURE_DIGITS + 1) PSTR Value)
{
    PUCHAR Data;
    ULONG Size;
    BOOLEAN Valid;

    Data = FwReadBootFile(BM_SIGNATURE_STATE, &Size);
    if (!Data)
        return FALSE;

    Valid = Size == BM_SIGNATURE_CHARS && RtlEqualMemory(Data, BM_SIGNATURE_PREFIX, BM_SIGNATURE_VALUE);
    if (Valid)
    {
        RtlCopyMemory(Value, Data + BM_SIGNATURE_VALUE, BM_SIGNATURE_DIGITS);
        Value[BM_SIGNATURE_DIGITS] = ANSI_NULL;
    }
    FwFreePages(Data, Size);
    return Valid;
}

static
BOOLEAN
BmWriteSignatureState(
    _In_ PCSTR Value)
{
    CHAR Text[BM_SIGNATURE_CHARS + 1];

    ASSERT(strlen(Value) == BM_SIGNATURE_DIGITS);
    return NT_SUCCESS(RtlStringCbPrintfA(Text, sizeof(Text), BM_SIGNATURE_PREFIX "%s\r\n", Value)) &&
           FwRewriteBootFile(BM_SIGNATURE_STATE, Text, BM_SIGNATURE_CHARS);
}

static
BOOLEAN
BmParseSignature(
    _In_ PCSTR Value,
    _Out_ PULONG Signature)
{
    ULONG i, Digit;

    *Signature = 0;
    for (i = 0; i < BM_SIGNATURE_DIGITS; i++)
    {
        if (Value[i] >= '0' && Value[i] <= '9')
            Digit = Value[i] - '0';
        else if (Value[i] >= 'a' && Value[i] <= 'f')
            Digit = Value[i] - 'a' + 10;
        else
            return FALSE;
        *Signature = (*Signature << 4) | Digit;
    }

    return *Signature != 0 && *Signature != LIBERNT_STANDARD_SIGNATURE;
}

static
BOOLEAN
BmChooseSignature(
    _Out_ PULONG Signature)
{
    UCHAR Entropy[FW_ENTROPY_SIZE], Digest[BL_SHA256_SIZE];
    BL_SHA256 Hash;
    ULONG Attempt;

    FwGetEntropy(Entropy);
    for (Attempt = 0; Attempt < BM_SIGNATURE_ATTEMPTS; Attempt++)
    {
        BlSha256Init(&Hash);
        BlSha256Update(&Hash, Entropy, sizeof(Entropy));
        BlSha256Update(&Hash, &Attempt, sizeof(Attempt));
        BlSha256Final(&Hash, Digest);
        *Signature = LeUlong(Digest);
        if (*Signature != 0 && *Signature != LIBERNT_STANDARD_SIGNATURE && !DkIsSignatureInUse(*Signature))
            return TRUE;
    }

    return FALSE;
}

static
BOOLEAN
BmReplaceStoreSignature(
    _In_ ULONG OldSignature,
    _In_ ULONG NewSignature)
{
    PVOID Store, Image;
    ULONG Size, ImageSize, i;
    BOOLEAN Found = FALSE, Written = TRUE;

    for (i = 0; i < RTL_NUMBER_OF(BmSignatureStores); i++)
    {
        Store = BcdReadStoreFile(NULL, BmSignatureStores[i], &Size);
        if (!Store)
            continue;

        Found = TRUE;
        if (!BcdOpenStore(Store, Size))
        {
            Written = FALSE;
        }
        else if (BcdReplaceSignature(OldSignature, NewSignature) != 0)
        {
            Image = BcdGetStoreImage(&ImageSize);
            if (!FwRewriteBootFile(BmSignatureStores[i], Image, ImageSize))
                Written = FALSE;
        }
        FwFreePages(Store, Size);
    }

    return Found && Written;
}

/* The state file holds the new signature until the stores and then the disk have it, so an interrupted change is finished */
VOID
BmMakeBootDiskUnique(VOID)
{
    CHAR Value[BM_SIGNATURE_DIGITS + 1];
    ULONG Current, Signature;

    if (!BmReadSignatureState(Value) ||
        strcmp(Value, BM_SIGNATURE_COMPLETE) == 0 ||
        !DkGetBootDiskSignature(&Current))
    {
        return;
    }

    if (Current == LIBERNT_STANDARD_SIGNATURE)
    {
        if (strcmp(Value, BM_SIGNATURE_REQUIRED) == 0)
        {
            if (!BmChooseSignature(&Signature) ||
                !NT_SUCCESS(RtlStringCbPrintfA(Value, sizeof(Value), "%08lx", Signature)) ||
                !BmWriteSignatureState(Value))
            {
                return;
            }
        }
        else if (!BmParseSignature(Value, &Signature))
        {
            return;
        }

        if (!BmReplaceStoreSignature(LIBERNT_STANDARD_SIGNATURE, Signature) ||
            !DkSetBootDiskSignature(Signature))
        {
            BmReplaceStoreSignature(Signature, LIBERNT_STANDARD_SIGNATURE);
            return;
        }
    }

    BmWriteSignatureState(BM_SIGNATURE_COMPLETE);
}
