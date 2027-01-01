/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The property store of a shell link, kept in one of its data blocks as [MS-PROPSTORE] describes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <propvarutil.h>
#include <propkey.h>

#define STORAGE_VERSION 0x53505331

/* A storage holds the values of one format. One without a size ends the list, and so does a value without a size */
struct STORAGE_HEADER
{
    DWORD Size;
    DWORD Version;
    FMTID Format;
};

#pragma pack(push, 1)
struct VALUE_HEADER
{
    DWORD Size;
    DWORD Id;
    BYTE Reserved;
};
#pragma pack(pop)

/* These two are kept, but not shown: the names instead of numbers of the first are not read, the second has the owner */
static const FMTID NamedProperties =
    { 0xd5cdd505, 0x2e9c, 0x101b, { 0x93, 0x97, 0x08, 0x00, 0x2b, 0x2c, 0xf9, 0xae } };
static const FMTID LinkOwner =
    { 0x46588ae2, 0x4cbc, 0x4338, { 0xbb, 0xfc, 0x13, 0x93, 0x26, 0x98, 0x6d, 0xce } };

static void ReadStorage(IPropertyStore *Store, REFFMTID Format, const BYTE *Data, ULONG Size)
{
    VALUE_HEADER Header;
    PROPERTYKEY Key;
    PROPVARIANT Value;

    Key.fmtid = Format;
    while (Size >= sizeof(Header))
    {
        CopyMemory(&Header, Data, sizeof(Header));
        if (Header.Size <= sizeof(Header) || Header.Size > Size)
            break;
        Key.pid = Header.Id;
        if (SUCCEEDED(StgDeserializePropVariant((const SERIALIZEDPROPERTYVALUE *)(Data + sizeof(Header)),
                                                Header.Size - sizeof(Header), &Value)))
        {
            Store->SetValue(Key, Value);
            PropVariantClear(&Value);
        }
        Data += Header.Size;
        Size -= Header.Size;
    }
}

/* Reads the block when the properties are asked for the first time */
HRESULT CShellLink::LoadProperties()
{
    const EXP_PROPERTYSTORAGE *Block;
    CComPtr<IPropertyStore> Store;
    CComHeapPtr<BYTE> Hidden;
    STORAGE_HEADER Header;
    const BYTE *Data;
    ULONG Size, HiddenSize = 0;
    HRESULT hr;

    if (m_Properties)
        return S_OK;
    hr = PSCreateMemoryPropertyStore(IID_PPV_ARG(IPropertyStore, &Store));
    if (FAILED(hr))
        return hr;

    Block = (const EXP_PROPERTYSTORAGE *)SHFindDataBlock(m_Blocks, EXP_PROPERTYSTORAGE_SIG);
    if (Block && Block->cbSize > FIELD_OFFSET(EXP_PROPERTYSTORAGE, abPropertyStorage))
    {
        Data = Block->abPropertyStorage;
        Size = Block->cbSize - FIELD_OFFSET(EXP_PROPERTYSTORAGE, abPropertyStorage);
        if (!Hidden.AllocateBytes(Size))
            return E_OUTOFMEMORY;
        while (Size >= sizeof(Header))
        {
            CopyMemory(&Header, Data, sizeof(Header));
            if (Header.Size < sizeof(Header) || Header.Size > Size || Header.Version != STORAGE_VERSION)
                break;
            if (IsEqualGUID(Header.Format, NamedProperties) || IsEqualGUID(Header.Format, LinkOwner))
            {
                CopyMemory(Hidden + HiddenSize, Data, Header.Size);
                HiddenSize += Header.Size;
            }
            else
            {
                ReadStorage(Store, Header.Format, Data + sizeof(Header), Header.Size - sizeof(Header));
            }
            Data += Header.Size;
            Size -= Header.Size;
        }
    }

    m_HiddenStorages.Free();
    m_HiddenStorages.Attach(Hidden.Detach());
    m_HiddenSize = HiddenSize;
    m_Properties = Store;
    return S_OK;
}

/* Appends to a block that grows, the first bytes of which are its header */
static HRESULT AppendBytes(CComHeapPtr<BYTE> &Data, ULONG *Used, const void *Bytes, ULONG Size)
{
    BYTE *Larger;

    if (Size > MAXLONG - *Used)
        return E_OUTOFMEMORY;
    Larger = (BYTE *)CoTaskMemRealloc(Data, *Used + Size);
    if (!Larger)
        return E_OUTOFMEMORY;
    Data.Detach();
    Data.Attach(Larger);
    CopyMemory(Larger + *Used, Bytes, Size);
    *Used += Size;
    return S_OK;
}

static HRESULT AppendValue(CComHeapPtr<BYTE> &Data, ULONG *Used, PROPID Id, REFPROPVARIANT Value)
{
    SERIALIZEDPROPERTYVALUE *Serialized;
    VALUE_HEADER Header = {};
    ULONG Size;
    HRESULT hr;

    /* A value that has no stored form is left out */
    if (FAILED(StgSerializePropVariant(&Value, &Serialized, &Size)))
        return S_OK;
    Header.Size = sizeof(Header) + Size;
    Header.Id = Id;
    hr = AppendBytes(Data, Used, &Header, sizeof(Header));
    if (SUCCEEDED(hr))
        hr = AppendBytes(Data, Used, Serialized, Size);
    CoTaskMemFree(Serialized);
    return hr;
}

/* Writes the values of a format when the property at an index is the first one of it */
static HRESULT AppendStorage(CComHeapPtr<BYTE> &Data, ULONG *Used, IPropertyStore *Store, DWORD First, DWORD Count)
{
    const ULONG Start = *Used;
    STORAGE_HEADER Header = {};
    PROPERTYKEY FirstKey, Key;
    PROPVARIANT Value;
    const DWORD End = 0;
    HRESULT hr;

    if (FAILED(Store->GetAt(First, &FirstKey)))
        return S_OK;
    for (DWORD i = 0; i < First; i++)
    {
        if (SUCCEEDED(Store->GetAt(i, &Key)) && IsEqualGUID(Key.fmtid, FirstKey.fmtid))
            return S_OK;
    }

    Header.Version = STORAGE_VERSION;
    Header.Format = FirstKey.fmtid;
    hr = AppendBytes(Data, Used, &Header, sizeof(Header));
    for (DWORD i = First; i < Count && SUCCEEDED(hr); i++)
    {
        if (FAILED(Store->GetAt(i, &Key)) || !IsEqualGUID(Key.fmtid, FirstKey.fmtid) || FAILED(Store->GetValue(Key, &Value)))
            continue;
        hr = AppendValue(Data, Used, Key.pid, Value);
        PropVariantClear(&Value);
    }
    if (SUCCEEDED(hr))
        hr = AppendBytes(Data, Used, &End, sizeof(End));
    if (FAILED(hr))
        return hr;
    Header.Size = *Used - Start;
    CopyMemory(Data + Start, &Header.Size, sizeof(Header.Size));
    return S_OK;
}

/* Puts changed properties back into the block */
HRESULT CShellLink::StoreProperties()
{
    DATABLOCK_HEADER Header = { 0, EXP_PROPERTYSTORAGE_SIG };
    CComHeapPtr<BYTE> Data;
    const DWORD End = 0;
    DWORD Count = 0;
    ULONG Used = 0;
    HRESULT hr;

    if (!m_PropertiesChanged)
        return S_OK;
    hr = m_Properties->GetCount(&Count);
    if (SUCCEEDED(hr))
        hr = AppendBytes(Data, &Used, &Header, sizeof(Header));
    for (DWORD i = 0; i < Count && SUCCEEDED(hr); i++)
        hr = AppendStorage(Data, &Used, m_Properties, i, Count);
    if (SUCCEEDED(hr) && m_HiddenSize)
        hr = AppendBytes(Data, &Used, m_HiddenStorages, m_HiddenSize);
    if (SUCCEEDED(hr))
        hr = AppendBytes(Data, &Used, &End, sizeof(End));
    if (FAILED(hr))
        return hr;

    SHRemoveDataBlock(&m_Blocks, EXP_PROPERTYSTORAGE_SIG);
    if (Used > sizeof(Header) + sizeof(End))
    {
        ((DATABLOCK_HEADER *)(BYTE *)Data)->cbSize = Used;
        if (!SHAddDataBlock(&m_Blocks, (const DATABLOCK_HEADER *)(BYTE *)Data))
            return E_OUTOFMEMORY;
    }
    m_PropertiesChanged = FALSE;
    return S_OK;
}

/* The description counts as a property, the arguments can only be asked for */
HRESULT STDMETHODCALLTYPE CShellLink::GetCount(DWORD *Count)
{
    HRESULT hr;

    if (!Count)
        return E_POINTER;
    *Count = 0;
    hr = LoadProperties();
    if (SUCCEEDED(hr))
        hr = m_Properties->GetCount(Count);
    if (SUCCEEDED(hr) && m_Description)
        ++*Count;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetAt(DWORD Index, PROPERTYKEY *Key)
{
    DWORD Count;
    HRESULT hr;

    if (!Key)
        return E_POINTER;
    hr = LoadProperties();
    if (SUCCEEDED(hr))
        hr = m_Properties->GetCount(&Count);
    if (FAILED(hr))
        return hr;
    if (Index != Count || !m_Description)
        return m_Properties->GetAt(Index, Key);
    *Key = PKEY_Comment;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetValue(REFPROPERTYKEY Key, PROPVARIANT *Value)
{
    HRESULT hr;

    if (!Value)
        return E_POINTER;
    PropVariantInit(Value);
    if (m_Description && IsEqualPropertyKey(Key, PKEY_Comment))
        return InitPropVariantFromString(m_Description, Value);
    if (m_Arguments && IsEqualPropertyKey(Key, PKEY_Link_Arguments))
        return InitPropVariantFromString(m_Arguments, Value);
    hr = LoadProperties();
    return FAILED(hr) ? hr : m_Properties->GetValue(Key, Value);
}

/* The description has its own method, and a link that was opened for reading keeps its properties */
HRESULT STDMETHODCALLTYPE CShellLink::SetValue(REFPROPERTYKEY Key, REFPROPVARIANT Value)
{
    HRESULT hr;

    if (IsEqualPropertyKey(Key, PKEY_Comment) || m_Mode == STGM_READ)
        return STG_E_ACCESSDENIED;
    hr = LoadProperties();
    if (SUCCEEDED(hr))
        hr = m_Properties->SetValue(Key, Value);
    if (SUCCEEDED(hr))
        m_Dirty = m_PropertiesChanged = TRUE;
    return hr;
}

/* The values go into the file when the link is saved */
HRESULT STDMETHODCALLTYPE CShellLink::Commit()
{
    return m_Mode == STGM_READ ? STG_E_ACCESSDENIED : S_OK;
}
