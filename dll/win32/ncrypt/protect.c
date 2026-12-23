/*
 * PROJECT:     LiberNT CNG Key Storage
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CNG DPAPI protection descriptors and protected secrets
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "wincrypt.h"
#include "ncrypt.h"
#include "ncryptprotect.h"
#include "bcrypt.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ncrypt);

#define DESCRIPTOR_MAGIC 0x52435344

#define KEY_SIZE   32
#define NONCE_SIZE 12
#define TAG_SIZE   16
#define WRAP_SIZE  (KEY_SIZE + 8)

typedef struct _PROTECTOR
{
    LPWSTR Name;
    LPWSTR Value;
} PROTECTOR;

typedef struct _PROTECTOR_GROUP
{
    PROTECTOR *Items;
    ULONG Count;
} PROTECTOR_GROUP;

typedef struct _DESCRIPTOR
{
    DWORD Magic;
    LPWSTR String;
    PROTECTOR_GROUP *Groups;
    ULONG Count;
} DESCRIPTOR;

typedef struct _BUFFER
{
    BYTE *Data;
    ULONG Size;
} BUFFER;

static const BYTE OidEnvelopedData[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x03 };
static const BYTE OidData[] = { 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x07, 0x01 };
static const BYTE OidKeyProtection[] = { 0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x4a, 0x01 };
static const BYTE OidProtectorList[] = { 0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x4a, 0x01, 0x08 };
static const BYTE OidProtectorAnd[] = { 0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x4a, 0x01, 0x04 };
static const BYTE OidAes256Wrap[] = { 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x01, 0x2d };
static const BYTE OidAes256Gcm[] = { 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x01, 0x2e };
static const BYTE OidSha256[] = { 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01 };

static const WCHAR *const KnownProtectors[] =
{
    NCRYPT_KEY_PROTECTION_ALGORITHM_SID, NCRYPT_KEY_PROTECTION_ALGORITHM_SDDL, NCRYPT_KEY_PROTECTION_ALGORITHM_LOCAL,
    NCRYPT_KEY_PROTECTION_ALGORITHM_WEBCREDENTIALS, NCRYPT_KEY_PROTECTION_ALGORITHM_LOCKEDCREDENTIALS,
    NCRYPT_KEY_PROTECTION_ALGORITHM_CERTIFICATE
};

static void *AllocOutput(const NCRYPT_ALLOC_PARA *Para, SIZE_T Size)
{
    return Para ? Para->pfnAlloc(Size) : LocalAlloc(LMEM_FIXED, Size);
}

static BOOL ValidAllocPara(const NCRYPT_ALLOC_PARA *Para)
{
    return !Para || (Para->cbSize == sizeof(*Para) && Para->pfnAlloc && Para->pfnFree);
}

static LPWSTR DuplicateRange(LPCWSTR Text, SIZE_T Length)
{
    LPWSTR Copy = malloc((Length + 1) * sizeof(WCHAR));

    if (Copy)
    {
        memcpy(Copy, Text, Length * sizeof(WCHAR));
        Copy[Length] = 0;
    }
    return Copy;
}

static void FreeDescriptor(DESCRIPTOR *Descriptor)
{
    ULONG Group, Item;

    if (!Descriptor)
        return;
    for (Group = 0; Group < Descriptor->Count; Group++)
    {
        for (Item = 0; Item < Descriptor->Groups[Group].Count; Item++)
        {
            free(Descriptor->Groups[Group].Items[Item].Name);
            free(Descriptor->Groups[Group].Items[Item].Value);
        }
        free(Descriptor->Groups[Group].Items);
    }
    free(Descriptor->Groups);
    free(Descriptor->String);
    Descriptor->Magic = 0;
    free(Descriptor);
}

static DESCRIPTOR *DescriptorFromHandle(NCRYPT_DESCRIPTOR_HANDLE Handle)
{
    DESCRIPTOR *Descriptor = (DESCRIPTOR *)Handle;

    if (!Descriptor || Descriptor->Magic != DESCRIPTOR_MAGIC)
        return NULL;
    return Descriptor;
}

static SECURITY_STATUS AddProtector(DESCRIPTOR *Descriptor, BOOL NewGroup, LPWSTR Name, LPWSTR Value)
{
    PROTECTOR_GROUP *Groups, *Group;
    PROTECTOR *Items;

    if (NewGroup || !Descriptor->Count)
    {
        if (!(Groups = realloc(Descriptor->Groups, (Descriptor->Count + 1) * sizeof(*Groups))))
            return NTE_NO_MEMORY;
        Descriptor->Groups = Groups;
        Groups[Descriptor->Count].Items = NULL;
        Groups[Descriptor->Count].Count = 0;
        Descriptor->Count++;
    }
    Group = &Descriptor->Groups[Descriptor->Count - 1];
    if (!(Items = realloc(Group->Items, (Group->Count + 1) * sizeof(*Items))))
        return NTE_NO_MEMORY;
    Group->Items = Items;
    Items[Group->Count].Name = Name;
    Items[Group->Count].Value = Value;
    Group->Count++;
    return ERROR_SUCCESS;
}

static SECURITY_STATUS BuildDescriptorString(DESCRIPTOR *Descriptor)
{
    SIZE_T Length = 1;
    ULONG Group, Item;
    LPWSTR Out;

    for (Group = 0; Group < Descriptor->Count; Group++)
    {
        for (Item = 0; Item < Descriptor->Groups[Group].Count; Item++)
            Length += wcslen(Descriptor->Groups[Group].Items[Item].Name) +
                      wcslen(Descriptor->Groups[Group].Items[Item].Value) + 1 + 3;
        Length += 2;
    }
    if (!(Descriptor->String = Out = malloc(Length * sizeof(WCHAR))))
        return NTE_NO_MEMORY;
    *Out = 0;
    for (Group = 0; Group < Descriptor->Count; Group++)
    {
        if (Group)
            wcscat(Out, NCRYPT_DESCR_DELIMITER_OR);
        for (Item = 0; Item < Descriptor->Groups[Group].Count; Item++)
        {
            if (Item)
                wcscat(Out, NCRYPT_DESCR_DELIMITER_AND);
            wcscat(Out, Descriptor->Groups[Group].Items[Item].Name);
            wcscat(Out, NCRYPT_DESCR_EQUAL);
            wcscat(Out, Descriptor->Groups[Group].Items[Item].Value);
        }
    }
    return ERROR_SUCCESS;
}

static BOOL IsNameChar(WCHAR Char)
{
    return (Char >= 'A' && Char <= 'Z') || (Char >= 'a' && Char <= 'z') || (Char >= '0' && Char <= '9') || Char == '_';
}

static BOOL IsKeyword(LPCWSTR Text, LPCWSTR Keyword)
{
    SIZE_T Length = wcslen(Keyword);

    return !wcsncmp(Text, Keyword, Length) && (!Text[Length] || iswspace(Text[Length]));
}

static SECURITY_STATUS ParseDescriptor(LPCWSTR Text, DESCRIPTOR **Out)
{
    LPCWSTR Name, Value;
    SIZE_T NameLength, ValueLength;
    LPWSTR NameCopy, ValueCopy;
    DESCRIPTOR *Descriptor;
    BOOL NewGroup = TRUE, Known;
    SECURITY_STATUS Status;
    ULONG Index;

    *Out = NULL;
    if (!(Descriptor = calloc(1, sizeof(*Descriptor))))
        return NTE_NO_MEMORY;
    Descriptor->Magic = DESCRIPTOR_MAGIC;
    for (;;)
    {
        while (iswspace(*Text))
            Text++;
        if (!*Text)
            break;
        for (Name = Text; IsNameChar(*Text); Text++)
            ;
        NameLength = Text - Name;
        while (iswspace(*Text))
            Text++;
        if (!NameLength || *Text != '=')
        {
            FreeDescriptor(Descriptor);
            return NTE_BAD_DATA;
        }
        for (Text++; iswspace(*Text); Text++)
            ;
        if (*Text == '"')
        {
            for (Value = ++Text; *Text && *Text != '"'; Text++)
                ;
            ValueLength = Text - Value;
            if (!*Text)
            {
                FreeDescriptor(Descriptor);
                return NTE_BAD_DATA;
            }
            Text++;
        }
        else
        {
            for (Value = Text; *Text && !iswspace(*Text); Text++)
                ;
            ValueLength = Text - Value;
        }
        if (!ValueLength)
        {
            FreeDescriptor(Descriptor);
            return NTE_BAD_DATA;
        }
        for (Known = FALSE, Index = 0; Index < ARRAYSIZE(KnownProtectors) && !Known; Index++)
            Known = wcslen(KnownProtectors[Index]) == NameLength && !_wcsnicmp(Name, KnownProtectors[Index], NameLength);
        if (!Known)
        {
            FreeDescriptor(Descriptor);
            return STATUS_NOT_FOUND;
        }
        NameCopy = DuplicateRange(Name, NameLength);
        ValueCopy = DuplicateRange(Value, ValueLength);
        if (!NameCopy || !ValueCopy || (Status = AddProtector(Descriptor, NewGroup, NameCopy, ValueCopy)))
        {
            free(NameCopy);
            free(ValueCopy);
            FreeDescriptor(Descriptor);
            return NTE_NO_MEMORY;
        }
        while (iswspace(*Text))
            Text++;
        if (!*Text)
            break;
        if (IsKeyword(Text, NCRYPT_DESCR_DELIMITER_AND))
        {
            NewGroup = FALSE;
            Text += 3;
        }
        else if (IsKeyword(Text, NCRYPT_DESCR_DELIMITER_OR))
        {
            NewGroup = TRUE;
            Text += 2;
        }
        else
        {
            FreeDescriptor(Descriptor);
            return NTE_BAD_DATA;
        }
    }
    if (!Descriptor->Count)
    {
        FreeDescriptor(Descriptor);
        return NTE_BAD_DATA;
    }
    if ((Status = BuildDescriptorString(Descriptor)))
    {
        FreeDescriptor(Descriptor);
        return Status;
    }
    *Out = Descriptor;
    return ERROR_SUCCESS;
}

SECURITY_STATUS WINAPI NCryptCreateProtectionDescriptor(LPCWSTR String, DWORD Flags,
                                                        NCRYPT_DESCRIPTOR_HANDLE *Handle)
{
    DESCRIPTOR *Descriptor;
    SECURITY_STATUS Status;

    TRACE("(%s, %#lx, %p)\n", debugstr_w(String), Flags, Handle);

    if (Flags & ~(NCRYPT_NAMED_DESCRIPTOR_FLAG | NCRYPT_MACHINE_KEY_FLAG))
        return NTE_BAD_FLAGS;
    if (!Handle || !String || !*String)
        return NTE_INVALID_PARAMETER;
    *Handle = NULL;
    if (Flags & NCRYPT_NAMED_DESCRIPTOR_FLAG)
    {
        /* TODO: look the name up once NCryptRegisterProtectionDescriptorName stores names */
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }
    if ((Status = ParseDescriptor(String, &Descriptor)))
        return Status;
    *Handle = (NCRYPT_DESCRIPTOR_HANDLE)Descriptor;
    return ERROR_SUCCESS;
}

SECURITY_STATUS WINAPI NCryptCloseProtectionDescriptor(NCRYPT_DESCRIPTOR_HANDLE Handle)
{
    DESCRIPTOR *Descriptor = DescriptorFromHandle(Handle);

    TRACE("(%p)\n", Handle);

    if (!Descriptor)
        return NTE_INVALID_HANDLE;
    FreeDescriptor(Descriptor);
    return ERROR_SUCCESS;
}

SECURITY_STATUS WINAPI NCryptGetProtectionDescriptorInfo(NCRYPT_DESCRIPTOR_HANDLE Handle, const NCRYPT_ALLOC_PARA *Para,
                                                         DWORD InfoType, void **Info)
{
    DESCRIPTOR *Descriptor = DescriptorFromHandle(Handle);
    SIZE_T Size;
    LPWSTR Copy;

    TRACE("(%p, %p, %lu, %p)\n", Handle, Para, InfoType, Info);

    if (!Descriptor)
        return NTE_INVALID_HANDLE;
    if (!Info || !ValidAllocPara(Para))
        return NTE_INVALID_PARAMETER;
    *Info = NULL;
    if (InfoType != NCRYPT_PROTECTION_INFO_TYPE_DESCRIPTOR_STRING)
        return NTE_NOT_SUPPORTED;
    Size = (wcslen(Descriptor->String) + 1) * sizeof(WCHAR);
    if (!(Copy = AllocOutput(Para, Size)))
        return NTE_NO_MEMORY;
    memcpy(Copy, Descriptor->String, Size);
    *Info = Copy;
    return ERROR_SUCCESS;
}

static void FreeBuffer(BUFFER *Buffer)
{
    free(Buffer->Data);
    Buffer->Data = NULL;
    Buffer->Size = 0;
}

static ULONG LengthSize(ULONG Length)
{
    return Length < 0x80 ? 1 : Length < 0x100 ? 2 : Length < 0x10000 ? 3 : Length < 0x1000000 ? 4 : 5;
}

static BYTE *PutHeader(BYTE *Out, BYTE Tag, ULONG Length)
{
    ULONG Size = LengthSize(Length), Index;

    *Out++ = Tag;
    if (Size == 1)
    {
        *Out++ = (BYTE)Length;
        return Out;
    }
    *Out++ = (BYTE)(0x80 | (Size - 1));
    for (Index = Size - 1; Index; Index--)
        *Out++ = (BYTE)(Length >> ((Index - 1) * 8));
    return Out;
}

static BOOL Encode(BUFFER *Out, BYTE Tag, ULONG Count, ...)
{
    ULONG Length = 0, Index;
    const BUFFER *Part;
    va_list Parts;
    BYTE *Write;

    va_start(Parts, Count);
    for (Index = 0; Index < Count; Index++)
        Length += va_arg(Parts, const BUFFER *)->Size;
    va_end(Parts);
    Out->Size = 1 + LengthSize(Length) + Length;
    if (!(Out->Data = malloc(Out->Size)))
        return FALSE;
    Write = PutHeader(Out->Data, Tag, Length);
    va_start(Parts, Count);
    for (Index = 0; Index < Count; Index++)
    {
        Part = va_arg(Parts, const BUFFER *);
        memcpy(Write, Part->Data, Part->Size);
        Write += Part->Size;
    }
    va_end(Parts);
    return TRUE;
}

static BOOL EncodeBytes(BUFFER *Out, BYTE Tag, const void *Data, ULONG Size)
{
    BUFFER Raw = { (BYTE *)Data, Size };

    return Encode(Out, Tag, 1, &Raw);
}

static BOOL EncodeList(BUFFER *Out, BYTE Tag, BUFFER *Parts, ULONG Count)
{
    ULONG Length = 0, Index;
    BYTE *Write;

    for (Index = 0; Index < Count; Index++)
        Length += Parts[Index].Size;
    Out->Size = 1 + LengthSize(Length) + Length;
    if (!(Out->Data = malloc(Out->Size)))
        return FALSE;
    Write = PutHeader(Out->Data, Tag, Length);
    for (Index = 0; Index < Count; Index++)
    {
        memcpy(Write, Parts[Index].Data, Parts[Index].Size);
        Write += Parts[Index].Size;
    }
    return TRUE;
}

static BOOL EncodeAlgorithm(BUFFER *Out, const BYTE *Oid, ULONG OidSize)
{
    BUFFER Id = { 0 };
    BOOL Result = EncodeBytes(&Id, 0x06, Oid, OidSize) && Encode(Out, 0x30, 1, &Id);

    FreeBuffer(&Id);
    return Result;
}

static BOOL EncodeUtf8(BUFFER *Out, LPCWSTR Text)
{
    int Size = WideCharToMultiByte(CP_UTF8, 0, Text, -1, NULL, 0, NULL, NULL);
    BOOL Result;
    char *Utf8;

    if (Size <= 0 || !(Utf8 = malloc(Size)))
        return FALSE;
    WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, Size, NULL, NULL);
    Result = EncodeBytes(Out, 0x0c, Utf8, Size - 1);
    free(Utf8);
    return Result;
}

static NTSTATUS AesKey(const BYTE *Secret, LPCWSTR Mode, BCRYPT_ALG_HANDLE *Algorithm, BCRYPT_KEY_HANDLE *Key)
{
    NTSTATUS Status;

    *Key = NULL;
    if ((Status = BCryptOpenAlgorithmProvider(Algorithm, BCRYPT_AES_ALGORITHM, NULL, 0)))
        return Status;
    if (!(Status = BCryptSetProperty(*Algorithm, BCRYPT_CHAINING_MODE, (UCHAR *)Mode,
                                     (wcslen(Mode) + 1) * sizeof(WCHAR), 0)))
        Status = BCryptGenerateSymmetricKey(*Algorithm, Key, NULL, 0, (UCHAR *)Secret, KEY_SIZE, 0);
    if (Status)
        BCryptCloseAlgorithmProvider(*Algorithm, 0);
    return Status;
}

static NTSTATUS AesBlock(BCRYPT_KEY_HANDLE Key, BOOL Encrypt, BYTE *Block)
{
    ULONG Done;

    return Encrypt ? BCryptEncrypt(Key, Block, 16, NULL, NULL, 0, Block, 16, &Done, 0)
                   : BCryptDecrypt(Key, Block, 16, NULL, NULL, 0, Block, 16, &Done, 0);
}

static NTSTATUS WrapKey(const BYTE *Kek, const BYTE *Plain, BYTE *Wrapped)
{
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_KEY_HANDLE Key;
    BYTE Block[16];
    ULONG Round, Index, Step;
    NTSTATUS Status;

    if ((Status = AesKey(Kek, BCRYPT_CHAIN_MODE_ECB, &Algorithm, &Key)))
        return Status;
    memset(Wrapped, 0xa6, 8);
    memcpy(Wrapped + 8, Plain, KEY_SIZE);
    for (Round = 0; Round < 6 && !Status; Round++)
    {
        for (Index = 1; Index <= KEY_SIZE / 8 && !Status; Index++)
        {
            memcpy(Block, Wrapped, 8);
            memcpy(Block + 8, Wrapped + Index * 8, 8);
            if ((Status = AesBlock(Key, TRUE, Block)))
                break;
            Step = Round * (KEY_SIZE / 8) + Index;
            Block[7] ^= (BYTE)Step;
            Block[6] ^= (BYTE)(Step >> 8);
            memcpy(Wrapped, Block, 8);
            memcpy(Wrapped + Index * 8, Block + 8, 8);
        }
    }
    SecureZeroMemory(Block, sizeof(Block));
    BCryptDestroyKey(Key);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
    return Status;
}

static NTSTATUS UnwrapKey(const BYTE *Kek, const BYTE *Wrapped, BYTE *Plain)
{
    static const BYTE Iv[8] = { 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6 };
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_KEY_HANDLE Key;
    BYTE State[WRAP_SIZE], Block[16];
    ULONG Round, Index, Step;
    NTSTATUS Status;

    if ((Status = AesKey(Kek, BCRYPT_CHAIN_MODE_ECB, &Algorithm, &Key)))
        return Status;
    memcpy(State, Wrapped, WRAP_SIZE);
    for (Round = 6; Round-- && !Status;)
    {
        for (Index = KEY_SIZE / 8; Index >= 1 && !Status; Index--)
        {
            Step = Round * (KEY_SIZE / 8) + Index;
            memcpy(Block, State, 8);
            Block[7] ^= (BYTE)Step;
            Block[6] ^= (BYTE)(Step >> 8);
            memcpy(Block + 8, State + Index * 8, 8);
            if ((Status = AesBlock(Key, FALSE, Block)))
                break;
            memcpy(State, Block, 8);
            memcpy(State + Index * 8, Block + 8, 8);
        }
    }
    if (!Status && memcmp(State, Iv, sizeof(Iv)))
        Status = STATUS_AUTH_TAG_MISMATCH;
    if (!Status)
        memcpy(Plain, State + 8, KEY_SIZE);
    SecureZeroMemory(State, sizeof(State));
    SecureZeroMemory(Block, sizeof(Block));
    BCryptDestroyKey(Key);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
    return Status;
}

static NTSTATUS GcmCrypt(const BYTE *Cek, const BYTE *Nonce, BOOL Encrypt, const BYTE *Input, ULONG Size, BYTE *Output,
                         BYTE *Tag)
{
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO Info;
    BCRYPT_ALG_HANDLE Algorithm;
    BCRYPT_KEY_HANDLE Key;
    NTSTATUS Status;
    ULONG Done;

    if ((Status = AesKey(Cek, BCRYPT_CHAIN_MODE_GCM, &Algorithm, &Key)))
        return Status;
    BCRYPT_INIT_AUTH_MODE_INFO(Info);
    Info.pbNonce = (UCHAR *)Nonce;
    Info.cbNonce = NONCE_SIZE;
    Info.pbTag = Tag;
    Info.cbTag = TAG_SIZE;
    Status = Encrypt ? BCryptEncrypt(Key, (UCHAR *)Input, Size, &Info, NULL, 0, Output, Size, &Done, 0)
                     : BCryptDecrypt(Key, (UCHAR *)Input, Size, &Info, NULL, 0, Output, Size, &Done, 0);
    BCryptDestroyKey(Key);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
    return Status;
}

static NTSTATUS CombineShares(const BYTE *Shares, ULONG Count, BYTE *Kek)
{
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, (UCHAR *)Shares, Count * KEY_SIZE, Kek, KEY_SIZE);
}

static SECURITY_STATUS ProtectorKind(const PROTECTOR *Protector, DWORD *Kind)
{
    if (_wcsicmp(Protector->Name, NCRYPT_KEY_PROTECTION_ALGORITHM_LOCAL))
    {
        /* TODO: SID, SDDL, WEBCREDENTIALS, LOCKEDCREDENTIALS and CERTIFICATE protectors */
        return NTE_ENCRYPTION_FAILURE;
    }
    if (!_wcsicmp(Protector->Value, NCRYPT_KEY_PROTECTION_LOCAL_USER))
        *Kind = 0;
    else if (!_wcsicmp(Protector->Value, NCRYPT_KEY_PROTECTION_LOCAL_MACHINE))
        *Kind = CRYPTPROTECT_LOCAL_MACHINE;
    else if (!_wcsicmp(Protector->Value, NCRYPT_KEY_PROTECTION_LOCAL_LOGON))
        *Kind = ~0u;
    else
        return NTE_ENCRYPTION_FAILURE;
    return ERROR_SUCCESS;
}

static SECURITY_STATUS ProtectKek(const PROTECTOR *Protector, const BYTE *Kek, BUFFER *Identifier)
{
    DATA_BLOB In = { KEY_SIZE, (BYTE *)Kek }, Out = { 0 };
    SECURITY_STATUS Status;
    DWORD Kind;

    if ((Status = ProtectorKind(Protector, &Kind)))
        return Status;
    if (Kind == ~0u)
    {
        BYTE Copy[KEY_SIZE];
        BOOL Result;

        memcpy(Copy, Kek, KEY_SIZE);
        Result = CryptProtectMemory(Copy, KEY_SIZE, CRYPTPROTECTMEMORY_SAME_LOGON) &&
                 EncodeBytes(Identifier, 0x04, Copy, KEY_SIZE);
        SecureZeroMemory(Copy, sizeof(Copy));
        return Result ? ERROR_SUCCESS : NTE_ENCRYPTION_FAILURE;
    }
    if (!CryptProtectData(&In, L"", NULL, NULL, NULL, Kind, &Out))
        return NTE_ENCRYPTION_FAILURE;
    Status = EncodeBytes(Identifier, 0x04, Out.pbData, Out.cbData) ? ERROR_SUCCESS : NTE_NO_MEMORY;
    LocalFree(Out.pbData);
    return Status;
}

static BOOL EncodeKeyAttribute(BUFFER *Out, const PROTECTOR *Protector)
{
    BUFFER Name = { 0 }, Value = { 0 }, Pair = { 0 }, Level1 = { 0 }, Level2 = { 0 }, List = { 0 }, ListId = { 0 };
    BUFFER Id = { 0 };
    WCHAR UpperName[32];
    BOOL Result;

    lstrcpynW(UpperName, Protector->Name, ARRAYSIZE(UpperName));
    _wcsupr(UpperName);
    Result = EncodeUtf8(&Name, UpperName) && EncodeUtf8(&Value, Protector->Value) &&
             Encode(&Pair, 0x30, 2, &Name, &Value) && Encode(&Level1, 0x30, 1, &Pair) &&
             Encode(&Level2, 0x30, 1, &Level1) &&
             EncodeBytes(&ListId, 0x06, OidProtectorList, sizeof(OidProtectorList)) &&
             Encode(&List, 0x30, 2, &ListId, &Level2) &&
             EncodeBytes(&Id, 0x06, OidKeyProtection, sizeof(OidKeyProtection)) &&
             Encode(Out, 0x30, 2, &Id, &List);
    FreeBuffer(&Name);
    FreeBuffer(&Value);
    FreeBuffer(&Pair);
    FreeBuffer(&Level1);
    FreeBuffer(&Level2);
    FreeBuffer(&ListId);
    FreeBuffer(&List);
    FreeBuffer(&Id);
    return Result;
}

static SECURITY_STATUS EncodeKekRecipient(const PROTECTOR *Protector, const BYTE *Secret, BUFFER *Out)
{
    BUFFER Version = { 0 }, Identifier = { 0 }, Attribute = { 0 }, KekId = { 0 }, Algorithm = { 0 }, Encrypted = { 0 };
    static const BYTE Four = 4;
    BYTE Kek[KEY_SIZE], Wrapped[WRAP_SIZE];
    SECURITY_STATUS Status;

    if (BCryptGenRandom(NULL, Kek, KEY_SIZE, BCRYPT_USE_SYSTEM_PREFERRED_RNG))
        return NTE_FAIL;
    Status = ProtectKek(Protector, Kek, &Identifier);
    if (!Status && WrapKey(Kek, Secret, Wrapped))
        Status = NTE_ENCRYPTION_FAILURE;
    if (!Status && !(EncodeBytes(&Version, 0x02, &Four, 1) && EncodeKeyAttribute(&Attribute, Protector) &&
                     Encode(&KekId, 0x30, 2, &Identifier, &Attribute) &&
                     EncodeAlgorithm(&Algorithm, OidAes256Wrap, sizeof(OidAes256Wrap)) &&
                     EncodeBytes(&Encrypted, 0x04, Wrapped, WRAP_SIZE) &&
                     Encode(Out, 0xa2, 4, &Version, &KekId, &Algorithm, &Encrypted)))
        Status = NTE_NO_MEMORY;
    SecureZeroMemory(Kek, sizeof(Kek));
    FreeBuffer(&Version);
    FreeBuffer(&Identifier);
    FreeBuffer(&Attribute);
    FreeBuffer(&KekId);
    FreeBuffer(&Algorithm);
    FreeBuffer(&Encrypted);
    return Status;
}

static SECURITY_STATUS EncodeRecipient(const PROTECTOR_GROUP *Group, const BYTE *Cek, BUFFER *Out)
{
    BUFFER Type = { 0 }, Version = { 0 }, List = { 0 }, Hash = { 0 }, Algorithm = { 0 }, Encrypted = { 0 }, Value = { 0 };
    static const BYTE Zero = 0;
    BYTE *Shares, Kek[KEY_SIZE], Wrapped[WRAP_SIZE];
    SECURITY_STATUS Status = ERROR_SUCCESS;
    BUFFER *Parts;
    ULONG Index;

    if (Group->Count == 1)
        return EncodeKekRecipient(&Group->Items[0], Cek, Out);
    Shares = malloc(Group->Count * KEY_SIZE);
    Parts = calloc(Group->Count, sizeof(*Parts));
    if (!Shares || !Parts)
        Status = NTE_NO_MEMORY;
    else if (BCryptGenRandom(NULL, Shares, Group->Count * KEY_SIZE, BCRYPT_USE_SYSTEM_PREFERRED_RNG))
        Status = NTE_FAIL;
    for (Index = 0; !Status && Index < Group->Count; Index++)
        Status = EncodeKekRecipient(&Group->Items[Index], Shares + Index * KEY_SIZE, &Parts[Index]);
    if (!Status && (CombineShares(Shares, Group->Count, Kek) || WrapKey(Kek, Cek, Wrapped)))
        Status = NTE_ENCRYPTION_FAILURE;
    if (!Status && !(EncodeBytes(&Type, 0x06, OidProtectorAnd, sizeof(OidProtectorAnd)) &&
                     EncodeBytes(&Version, 0x02, &Zero, 1) && EncodeList(&List, 0x30, Parts, Group->Count) &&
                     EncodeAlgorithm(&Hash, OidSha256, sizeof(OidSha256)) &&
                     EncodeAlgorithm(&Algorithm, OidAes256Wrap, sizeof(OidAes256Wrap)) &&
                     EncodeBytes(&Encrypted, 0x04, Wrapped, WRAP_SIZE) &&
                     Encode(&Value, 0x30, 5, &Version, &List, &Hash, &Algorithm, &Encrypted) &&
                     Encode(Out, 0xa4, 2, &Type, &Value)))
        Status = NTE_NO_MEMORY;
    SecureZeroMemory(Kek, sizeof(Kek));
    if (Shares)
        SecureZeroMemory(Shares, Group->Count * KEY_SIZE);
    free(Shares);
    for (Index = 0; Parts && Index < Group->Count; Index++)
        FreeBuffer(&Parts[Index]);
    free(Parts);
    FreeBuffer(&Type);
    FreeBuffer(&Version);
    FreeBuffer(&List);
    FreeBuffer(&Hash);
    FreeBuffer(&Algorithm);
    FreeBuffer(&Encrypted);
    FreeBuffer(&Value);
    return Status;
}

SECURITY_STATUS WINAPI NCryptProtectSecret(NCRYPT_DESCRIPTOR_HANDLE Handle, DWORD Flags, const BYTE *Data,
                                           ULONG Size, const NCRYPT_ALLOC_PARA *Para, HWND Window, BYTE **Blob,
                                           ULONG *BlobSize)
{
    BUFFER ContentType = { 0 }, Algorithm = { 0 }, AlgorithmId = { 0 }, Nonce = { 0 }, TagSize = { 0 };
    BUFFER Parameters = { 0 }, Content = { 0 }, ContentInfo = { 0 }, Version = { 0 }, Recipients = { 0 };
    BUFFER Enveloped = { 0 }, Explicit = { 0 }, Type = { 0 }, Message = { 0 }, *Parts = NULL;
    static const BYTE Two = 2, Sixteen = TAG_SIZE;
    DESCRIPTOR *Descriptor = DescriptorFromHandle(Handle);
    BYTE Cek[KEY_SIZE], NonceBytes[NONCE_SIZE], *Sealed = NULL;
    SECURITY_STATUS Status = ERROR_SUCCESS;
    ULONG Index;

    TRACE("(%p, %#lx, %p, %lu, %p, %p, %p, %p)\n", Handle, Flags, Data, Size, Para, Window, Blob, BlobSize);

    if (Flags & ~NCRYPT_SILENT_FLAG)
        return NTE_BAD_FLAGS;
    if (!Descriptor)
        return NTE_INVALID_HANDLE;
    if (!Data || !Size || !Blob || !BlobSize || !ValidAllocPara(Para))
        return NTE_INVALID_PARAMETER;
    *Blob = NULL;
    *BlobSize = 0;

    if (!(Sealed = malloc(Size + TAG_SIZE)) || !(Parts = calloc(Descriptor->Count, sizeof(*Parts))))
        Status = NTE_NO_MEMORY;
    else if (BCryptGenRandom(NULL, Cek, KEY_SIZE, BCRYPT_USE_SYSTEM_PREFERRED_RNG) ||
             BCryptGenRandom(NULL, NonceBytes, NONCE_SIZE, BCRYPT_USE_SYSTEM_PREFERRED_RNG))
        Status = NTE_FAIL;
    for (Index = 0; !Status && Index < Descriptor->Count; Index++)
        Status = EncodeRecipient(&Descriptor->Groups[Index], Cek, &Parts[Index]);
    if (!Status && GcmCrypt(Cek, NonceBytes, TRUE, Data, Size, Sealed, Sealed + Size))
        Status = NTE_ENCRYPTION_FAILURE;
    if (!Status && !(EncodeBytes(&ContentType, 0x06, OidData, sizeof(OidData)) &&
                     EncodeBytes(&AlgorithmId, 0x06, OidAes256Gcm, sizeof(OidAes256Gcm)) &&
                     EncodeBytes(&Nonce, 0x04, NonceBytes, NONCE_SIZE) &&
                     EncodeBytes(&TagSize, 0x02, &Sixteen, 1) &&
                     Encode(&Parameters, 0x30, 2, &Nonce, &TagSize) &&
                     Encode(&Algorithm, 0x30, 2, &AlgorithmId, &Parameters) &&
                     EncodeBytes(&Content, 0x80, Sealed, Size + TAG_SIZE) &&
                     Encode(&ContentInfo, 0x30, 3, &ContentType, &Algorithm, &Content) &&
                     EncodeBytes(&Version, 0x02, &Two, 1) &&
                     EncodeList(&Recipients, 0x31, Parts, Descriptor->Count) &&
                     Encode(&Enveloped, 0x30, 3, &Version, &Recipients, &ContentInfo) &&
                     Encode(&Explicit, 0xa0, 1, &Enveloped) &&
                     EncodeBytes(&Type, 0x06, OidEnvelopedData, sizeof(OidEnvelopedData)) &&
                     Encode(&Message, 0x30, 2, &Type, &Explicit)))
        Status = NTE_NO_MEMORY;
    if (!Status)
    {
        if ((*Blob = AllocOutput(Para, Message.Size)))
        {
            memcpy(*Blob, Message.Data, Message.Size);
            *BlobSize = Message.Size;
        }
        else
            Status = NTE_NO_MEMORY;
    }
    SecureZeroMemory(Cek, sizeof(Cek));
    for (Index = 0; Parts && Index < Descriptor->Count; Index++)
        FreeBuffer(&Parts[Index]);
    free(Parts);
    free(Sealed);
    FreeBuffer(&ContentType);
    FreeBuffer(&Algorithm);
    FreeBuffer(&AlgorithmId);
    FreeBuffer(&Nonce);
    FreeBuffer(&TagSize);
    FreeBuffer(&Parameters);
    FreeBuffer(&Content);
    FreeBuffer(&ContentInfo);
    FreeBuffer(&Version);
    FreeBuffer(&Recipients);
    FreeBuffer(&Enveloped);
    FreeBuffer(&Explicit);
    FreeBuffer(&Type);
    FreeBuffer(&Message);
    return Status;
}

typedef struct _READER
{
    const BYTE *Data;
    ULONG Size;
} READER;

static SECURITY_STATUS ReadElement(READER *Reader, BYTE Tag, READER *Content)
{
    ULONG Length, Count, Offset = 2;

    if (Reader->Size < 2)
        return CRYPT_E_ASN1_EOD;
    if (Reader->Data[0] != Tag)
        return CRYPT_E_ASN1_BADTAG;
    Length = Reader->Data[1];
    if (Length & 0x80)
    {
        Count = Length & 0x7f;
        if (!Count || Count > 4)
            return CRYPT_E_ASN1_CORRUPT;
        if (Reader->Size < 2 + Count)
            return CRYPT_E_ASN1_EOD;
        for (Length = 0; Count; Count--)
            Length = (Length << 8) | Reader->Data[Offset++];
    }
    if (Length > Reader->Size - Offset)
        return CRYPT_E_ASN1_EOD;
    Content->Data = Reader->Data + Offset;
    Content->Size = Length;
    Reader->Data += Offset + Length;
    Reader->Size -= Offset + Length;
    return ERROR_SUCCESS;
}

static SECURITY_STATUS ExpectOid(READER *Reader, const BYTE *Oid, ULONG Size)
{
    SECURITY_STATUS Status;
    READER Value;

    if ((Status = ReadElement(Reader, 0x06, &Value)))
        return Status;
    return Value.Size == Size && !memcmp(Value.Data, Oid, Size) ? ERROR_SUCCESS : NTE_BAD_DATA;
}

static LPWSTR ReadUtf8(READER *Reader, SECURITY_STATUS *Status)
{
    READER Value;
    LPWSTR Text;
    int Length;

    if ((*Status = ReadElement(Reader, 0x0c, &Value)))
        return NULL;
    Length = MultiByteToWideChar(CP_UTF8, 0, (const char *)Value.Data, Value.Size, NULL, 0);
    if (!(Text = malloc((Length + 1) * sizeof(WCHAR))))
    {
        *Status = NTE_NO_MEMORY;
        return NULL;
    }
    MultiByteToWideChar(CP_UTF8, 0, (const char *)Value.Data, Value.Size, Text, Length);
    Text[Length] = 0;
    if (!Length && Value.Size)
    {
        free(Text);
        *Status = NTE_BAD_DATA;
        return NULL;
    }
    return Text;
}

typedef struct _KEK_RECIPIENT
{
    READER Identifier;
    READER Wrapped;
    PROTECTOR Protector;
} KEK_RECIPIENT;

static SECURITY_STATUS ReadKekRecipient(READER *Reader, KEK_RECIPIENT *Recipient)
{
    READER Body, Version, KekId, Attribute, List, Level1, Level2, Pair, Algorithm;
    SECURITY_STATUS Status;

    memset(Recipient, 0, sizeof(*Recipient));
    if ((Status = ReadElement(Reader, 0xa2, &Body)) || (Status = ReadElement(&Body, 0x02, &Version)) ||
        (Status = ReadElement(&Body, 0x30, &KekId)) || (Status = ReadElement(&KekId, 0x04, &Recipient->Identifier)) ||
        (Status = ReadElement(&KekId, 0x30, &Attribute)) ||
        (Status = ExpectOid(&Attribute, OidKeyProtection, sizeof(OidKeyProtection))) ||
        (Status = ReadElement(&Attribute, 0x30, &List)) || (Status = ReadElement(&List, 0x06, &Algorithm)) ||
        (Status = ReadElement(&List, 0x30, &Level1)) || (Status = ReadElement(&Level1, 0x30, &Level2)) ||
        (Status = ReadElement(&Level2, 0x30, &Pair)))
        return Status;
    if (!(Recipient->Protector.Name = ReadUtf8(&Pair, &Status)))
        return Status;
    if (!(Recipient->Protector.Value = ReadUtf8(&Pair, &Status)))
        return Status;
    if ((Status = ReadElement(&Body, 0x30, &Algorithm)) ||
        (Status = ExpectOid(&Algorithm, OidAes256Wrap, sizeof(OidAes256Wrap))) ||
        (Status = ReadElement(&Body, 0x04, &Recipient->Wrapped)))
        return Status;
    return Recipient->Wrapped.Size == WRAP_SIZE ? ERROR_SUCCESS : NTE_BAD_DATA;
}

static void FreeKekRecipient(KEK_RECIPIENT *Recipient)
{
    free(Recipient->Protector.Name);
    free(Recipient->Protector.Value);
    Recipient->Protector.Name = Recipient->Protector.Value = NULL;
}

static NTSTATUS UnwrapWithRecipient(const KEK_RECIPIENT *Recipient, BYTE *Secret)
{
    DATA_BLOB In = { Recipient->Identifier.Size, (BYTE *)Recipient->Identifier.Data }, Out = { 0 };
    BYTE Kek[KEY_SIZE];
    NTSTATUS Status;
    DWORD Kind;

    if (ProtectorKind(&Recipient->Protector, &Kind))
        return STATUS_NOT_SUPPORTED;
    if (Kind == ~0u)
    {
        if (Recipient->Identifier.Size != KEY_SIZE)
            return STATUS_INVALID_PARAMETER;
        memcpy(Kek, Recipient->Identifier.Data, KEY_SIZE);
        if (!CryptUnprotectMemory(Kek, KEY_SIZE, CRYPTPROTECTMEMORY_SAME_LOGON))
            return STATUS_UNSUCCESSFUL;
    }
    else
    {
        if (!CryptUnprotectData(&In, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Out))
            return STATUS_UNSUCCESSFUL;
        if (Out.cbData != KEY_SIZE)
        {
            SecureZeroMemory(Out.pbData, Out.cbData);
            LocalFree(Out.pbData);
            return STATUS_INVALID_PARAMETER;
        }
        memcpy(Kek, Out.pbData, KEY_SIZE);
        SecureZeroMemory(Out.pbData, Out.cbData);
        LocalFree(Out.pbData);
    }
    Status = UnwrapKey(Kek, Recipient->Wrapped.Data, Secret);
    SecureZeroMemory(Kek, sizeof(Kek));
    return Status;
}

static SECURITY_STATUS ReadRecipient(READER *Reader, DESCRIPTOR *Descriptor, BOOL Decrypt, BYTE *Cek, BOOL *Found)
{
    READER Body, Value, Version, List, Algorithm, Wrapped;
    KEK_RECIPIENT Recipient;
    SECURITY_STATUS Status;
    BYTE *Shares = NULL, Kek[KEY_SIZE];
    BOOL NewGroup = TRUE, Usable = Decrypt;
    ULONG Count = 0;

    if (Reader->Size && Reader->Data[0] == 0xa2)
    {
        if ((Status = ReadKekRecipient(Reader, &Recipient)))
        {
            FreeKekRecipient(&Recipient);
            return Status;
        }
        if ((Status = AddProtector(Descriptor, TRUE, Recipient.Protector.Name, Recipient.Protector.Value)))
        {
            FreeKekRecipient(&Recipient);
            return Status;
        }
        if (Decrypt && !*Found && !UnwrapWithRecipient(&Recipient, Cek))
            *Found = TRUE;
        return ERROR_SUCCESS;
    }
    if ((Status = ReadElement(Reader, 0xa4, &Body)) ||
        (Status = ExpectOid(&Body, OidProtectorAnd, sizeof(OidProtectorAnd))) ||
        (Status = ReadElement(&Body, 0x30, &Value)) || (Status = ReadElement(&Value, 0x02, &Version)) ||
        (Status = ReadElement(&Value, 0x30, &List)))
        return Status;
    while (List.Size)
    {
        BYTE *Grown;

        if ((Status = ReadKekRecipient(&List, &Recipient)))
        {
            FreeKekRecipient(&Recipient);
            break;
        }
        if ((Status = AddProtector(Descriptor, NewGroup, Recipient.Protector.Name, Recipient.Protector.Value)))
        {
            FreeKekRecipient(&Recipient);
            break;
        }
        NewGroup = FALSE;
        if (!(Grown = realloc(Shares, (Count + 1) * KEY_SIZE)))
        {
            Status = NTE_NO_MEMORY;
            break;
        }
        Shares = Grown;
        if (Usable && UnwrapWithRecipient(&Recipient, Shares + Count * KEY_SIZE))
            Usable = FALSE;
        Count++;
    }
    if (!Status && !Count)
        Status = NTE_BAD_DATA;
    if (!Status && !((Status = ReadElement(&Value, 0x30, &Algorithm)) ||
                     (Status = ExpectOid(&Algorithm, OidSha256, sizeof(OidSha256))) ||
                     (Status = ReadElement(&Value, 0x30, &Algorithm)) ||
                     (Status = ExpectOid(&Algorithm, OidAes256Wrap, sizeof(OidAes256Wrap))) ||
                     (Status = ReadElement(&Value, 0x04, &Wrapped))) && Wrapped.Size != WRAP_SIZE)
        Status = NTE_BAD_DATA;
    if (!Status && Usable && !*Found && !CombineShares(Shares, Count, Kek) && !UnwrapKey(Kek, Wrapped.Data, Cek))
        *Found = TRUE;
    SecureZeroMemory(Kek, sizeof(Kek));
    if (Shares)
        SecureZeroMemory(Shares, Count * KEY_SIZE);
    free(Shares);
    return Status;
}

SECURITY_STATUS WINAPI NCryptUnprotectSecret(NCRYPT_DESCRIPTOR_HANDLE *Handle, DWORD Flags, const BYTE *Blob,
                                             ULONG BlobSize, const NCRYPT_ALLOC_PARA *Para, HWND Window, BYTE **Data,
                                             ULONG *Size)
{
    READER Reader = { Blob, BlobSize }, Message, Explicit, Enveloped, Version, Recipients, ContentInfo, Algorithm;
    READER Parameters, Nonce, TagSize, Content;
    BOOL Decrypt = !(Flags & NCRYPT_UNPROTECT_NO_DECRYPT), Found = FALSE;
    DESCRIPTOR *Descriptor;
    SECURITY_STATUS Status;
    BYTE Cek[KEY_SIZE], Tag[TAG_SIZE], *Plain;
    ULONG PlainSize;

    TRACE("(%p, %#lx, %p, %lu, %p, %p, %p, %p)\n", Handle, Flags, Blob, BlobSize, Para, Window, Data, Size);

    if (Flags & ~(NCRYPT_UNPROTECT_NO_DECRYPT | NCRYPT_SILENT_FLAG))
        return NTE_BAD_FLAGS;
    if (!Blob || !BlobSize || !Data || !Size || !ValidAllocPara(Para))
        return NTE_INVALID_PARAMETER;
    if (Handle)
        *Handle = NULL;
    *Data = NULL;
    *Size = 0;
    if (!(Descriptor = calloc(1, sizeof(*Descriptor))))
        return NTE_NO_MEMORY;
    Descriptor->Magic = DESCRIPTOR_MAGIC;

    if ((Status = ReadElement(&Reader, 0x30, &Message)) ||
        (Status = ExpectOid(&Message, OidEnvelopedData, sizeof(OidEnvelopedData))) ||
        (Status = ReadElement(&Message, 0xa0, &Explicit)) || (Status = ReadElement(&Explicit, 0x30, &Enveloped)) ||
        (Status = ReadElement(&Enveloped, 0x02, &Version)) || (Status = ReadElement(&Enveloped, 0x31, &Recipients)))
        goto done;
    while (Recipients.Size && !Status)
        Status = ReadRecipient(&Recipients, Descriptor, Decrypt, Cek, &Found);
    if (Status)
        goto done;
    if (!Descriptor->Count)
    {
        Status = NTE_BAD_DATA;
        goto done;
    }
    if ((Status = ReadElement(&Enveloped, 0x30, &ContentInfo)) ||
        (Status = ExpectOid(&ContentInfo, OidData, sizeof(OidData))) ||
        (Status = ReadElement(&ContentInfo, 0x30, &Algorithm)) ||
        (Status = ExpectOid(&Algorithm, OidAes256Gcm, sizeof(OidAes256Gcm))) ||
        (Status = ReadElement(&Algorithm, 0x30, &Parameters)) || (Status = ReadElement(&Parameters, 0x04, &Nonce)) ||
        (Status = ReadElement(&Parameters, 0x02, &TagSize)) || (Status = ReadElement(&ContentInfo, 0x80, &Content)))
        goto done;
    if (Nonce.Size != NONCE_SIZE || TagSize.Size != 1 || TagSize.Data[0] != TAG_SIZE || Content.Size < TAG_SIZE)
    {
        Status = NTE_BAD_DATA;
        goto done;
    }
    if ((Status = BuildDescriptorString(Descriptor)))
        goto done;
    if (Decrypt)
    {
        if (!Found)
        {
            Status = NTE_DECRYPTION_FAILURE;
            goto done;
        }
        PlainSize = Content.Size - TAG_SIZE;
        memcpy(Tag, Content.Data + PlainSize, TAG_SIZE);
        if (!(Plain = AllocOutput(Para, max(PlainSize, 1))))
        {
            Status = NTE_NO_MEMORY;
            goto done;
        }
        if ((Status = GcmCrypt(Cek, Nonce.Data, FALSE, Content.Data, PlainSize, Plain, Tag)))
        {
            SecureZeroMemory(Plain, PlainSize);
            if (Para)
                Para->pfnFree(Plain);
            else
                LocalFree(Plain);
            goto done;
        }
        *Data = Plain;
        *Size = PlainSize;
    }
    if (Handle)
    {
        *Handle = (NCRYPT_DESCRIPTOR_HANDLE)Descriptor;
        Descriptor = NULL;
    }

done:
    SecureZeroMemory(Cek, sizeof(Cek));
    FreeDescriptor(Descriptor);
    return Status;
}
