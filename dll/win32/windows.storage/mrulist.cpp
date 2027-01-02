/*
 * PROJECT:     LiberNT Windows Storage
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Lists of recently used data and folders that are kept in the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "objects.h"

#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(storage);

/* The low bits of the flags of IMruDataList::InitData */
enum
{
    MRU_COMPARE_BYTES,
    MRU_COMPARE_TEXT_IGNORE_CASE,
    MRU_COMPARE_TEXT,
    MRU_COMPARE_PIDL,
    MRU_COMPARE_MASK = 0xF
};

/* What Windows writes into NodeSlots for a slot that is taken */
static const BYTE NODE_SLOT_TAKEN = 2;

/*
 * A registry key with numbered values and their order, the last used one first. A number stays with its value for as
 * long as the value lives; a position changes with every use. MRUListEx holds the numbers in order and ends with -1.
 */
class MruStore
{
    struct Value
    {
        BYTE *Data;
        DWORD Size;
        bool Read;
        bool Taken;
    };

    CRegKey m_Key;
    CHeapPtr<Value> m_Values;
    CHeapPtr<DWORD> m_Order;
    DWORD m_Capacity = 0;
    DWORD m_Count = 0;
    bool m_Changed = false;

    static void Name(DWORD Number, WCHAR (&Text)[12])
    {
        StringCchPrintfW(Text, _countof(Text), L"%lu", Number);
    }

    void ReadOrder();
    void TakeOverLetters();
    bool FreeNumber(DWORD &Number) const;

    void PutFirst(DWORD Position, DWORD Number)
    {
        MoveMemory(m_Order + 1, m_Order, Position * sizeof(DWORD));
        m_Order[0] = Number;
        m_Changed = true;
    }

public:
    MruStore() = default;
    MruStore(const MruStore &) = delete;
    MruStore &operator=(const MruStore &) = delete;
    ~MruStore() { Close(); }

    HRESULT Open(HKEY Parent, PCWSTR SubKey, DWORD Capacity);
    HRESULT OpenChild(DWORD Number, MruStore &Child) const;
    void Save();
    void Close();

    HKEY Key() const { return m_Key; }
    DWORD Capacity() const { return m_Capacity; }
    DWORD Count() const { return m_Count; }

    bool NumberAt(DWORD Position, DWORD &Number) const;
    bool Get(DWORD Number, const BYTE *&Data, DWORD &Size);
    HRESULT Set(DWORD Number, LPCVOID Data, DWORD Size);

    /* Makes the value at a position the last used one */
    DWORD Use(DWORD Position);

    /* Adds a value as the last used one, in place of the one unused for longest when there is no room */
    HRESULT Add(LPCVOID Data, DWORD Size, DWORD &Number);

    HRESULT Insert(DWORD Position, LPCVOID Data, DWORD Size, DWORD &Number);

    /* Deletes a value and the key of the same name, if there is one */
    bool Remove(DWORD Position);
};

HRESULT MruStore::Open(HKEY Parent, PCWSTR SubKey, DWORD Capacity)
{
    Close();

    if (SubKey)
    {
        HKEY Key;
        if (RegCreateKeyExWrapW(Parent, SubKey, 0, NULL, 0, MAXIMUM_ALLOWED, NULL, &Key, NULL) != ERROR_SUCCESS)
            return E_FAIL;
        m_Key.Attach(Key);
    }
    else
    {
        m_Key.Attach(SHRegDuplicateHKey(Parent));
        if (!m_Key)
            return E_FAIL;
    }

    if (Capacity > MAXDWORD / sizeof(Value) || !m_Values.Allocate(max(Capacity, 1u)) ||
        !m_Order.Allocate(Capacity + 1))
    {
        Close();
        return E_OUTOFMEMORY;
    }

    ZeroMemory(m_Values, Capacity * sizeof(Value));
    m_Capacity = Capacity;
    ReadOrder();
    return S_OK;
}

HRESULT MruStore::OpenChild(DWORD Number, MruStore &Child) const
{
    WCHAR Text[12];
    Name(Number, Text);
    return Child.Open(m_Key, Text, m_Capacity);
}

void MruStore::Close()
{
    Save();

    if (m_Values)
    {
        for (DWORD i = 0; i < m_Capacity; i++)
            LocalFree(m_Values[i].Data);
        m_Values.Free();
    }

    m_Order.Free();
    m_Key.Close();
    m_Capacity = m_Count = 0;
}

void MruStore::ReadOrder()
{
    DWORD Size = (m_Capacity + 1) * sizeof(DWORD);

    if (SHGetValueW(m_Key, NULL, L"MRUListEx", NULL, m_Order, &Size) != ERROR_SUCCESS)
    {
        TakeOverLetters();
        m_Changed = true;
        return;
    }

    while (m_Count < m_Capacity && m_Count < Size / sizeof(DWORD) && m_Order[m_Count] != MAXDWORD)
    {
        DWORD Number = m_Order[m_Count++];
        if (Number < m_Capacity)
            m_Values[Number].Taken = true;
    }
}

/* Older systems named the values a to z and kept the order as a string of these letters in MRUList */
void MruStore::TakeOverLetters()
{
    WCHAR Letters[27];
    DWORD Size = sizeof(Letters);

    if (SHGetValueW(m_Key, NULL, L"MRUList", NULL, Letters, &Size) == ERROR_SUCCESS)
    {
        for (DWORD i = 0; i < Size / sizeof(WCHAR) && m_Count < m_Capacity; i++)
        {
            const WCHAR Old[2] = { Letters[i], UNICODE_NULL };
            const DWORD Number = Letters[i] - L'a';
            CHeapPtr<BYTE> Data;
            DWORD DataSize = 0;

            if (Number >= m_Capacity || m_Values[Number].Taken)
                break;
            if (SHGetValueW(m_Key, NULL, Old, NULL, NULL, &DataSize) != ERROR_SUCCESS || !DataSize ||
                !Data.Allocate(DataSize) ||
                SHGetValueW(m_Key, NULL, Old, NULL, Data, &DataSize) != ERROR_SUCCESS)
            {
                break;
            }
            if (FAILED(Set(Number, Data, DataSize)))
                break;

            SHDeleteValueW(m_Key, NULL, Old);
            m_Order[m_Count++] = Number;
        }
    }

    SHDeleteValueW(m_Key, NULL, L"MRUList");
}

void MruStore::Save()
{
    if (!m_Changed || !m_Order)
        return;

    m_Order[m_Count] = MAXDWORD;
    SHSetValueW(m_Key, NULL, L"MRUListEx", REG_BINARY, m_Order, (m_Count + 1) * sizeof(DWORD));
    m_Changed = false;
}

bool MruStore::NumberAt(DWORD Position, DWORD &Number) const
{
    if (Position >= m_Count || m_Order[Position] >= m_Capacity)
        return false;

    Number = m_Order[Position];
    return true;
}

bool MruStore::FreeNumber(DWORD &Number) const
{
    for (Number = 0; Number < m_Capacity; Number++)
    {
        if (!m_Values[Number].Taken)
            return m_Count < m_Capacity;
    }
    return false;
}

bool MruStore::Get(DWORD Number, const BYTE *&Data, DWORD &Size)
{
    Value &Item = m_Values[Number];

    if (!Item.Read)
    {
        WCHAR Text[12];
        DWORD Bytes = 0;

        Name(Number, Text);
        Item.Read = true;
        if (SHGetValueW(m_Key, NULL, Text, NULL, NULL, &Bytes) == ERROR_SUCCESS && Bytes)
        {
            Item.Data = (BYTE *)LocalAlloc(LPTR, Bytes);
            if (Item.Data && SHGetValueW(m_Key, NULL, Text, NULL, Item.Data, &Bytes) != ERROR_SUCCESS)
                Item.Data = (BYTE *)LocalFree(Item.Data);
            Item.Size = Bytes;
        }
    }

    Data = Item.Data;
    Size = Item.Size;
    return Data != NULL;
}

HRESULT MruStore::Set(DWORD Number, LPCVOID Data, DWORD Size)
{
    Value &Item = m_Values[Number];
    WCHAR Text[12];
    BYTE *Copy;

    Name(Number, Text);
    if (SHSetValueW(m_Key, NULL, Text, REG_BINARY, Data, Size) != ERROR_SUCCESS)
        return E_OUTOFMEMORY;

    Copy = (BYTE *)LocalAlloc(LPTR, Size);
    if (!Copy)
        return E_FAIL;

    CopyMemory(Copy, Data, Size);
    LocalFree(Item.Data);
    Item.Data = Copy;
    Item.Size = Size;
    Item.Read = Item.Taken = true;
    return S_OK;
}

DWORD MruStore::Use(DWORD Position)
{
    const DWORD Number = m_Order[Position];

    if (Position)
        PutFirst(Position, Number);
    return Number;
}

HRESULT MruStore::Add(LPCVOID Data, DWORD Size, DWORD &Number)
{
    const bool Room = FreeNumber(Number);

    if (!Room && !NumberAt(m_Count - 1, Number))
        return E_FAIL;

    HRESULT hr = Set(Number, Data, Size);
    if (FAILED(hr))
        return hr;

    if (Room)
        m_Count++;
    PutFirst(m_Count - 1, Number);
    return S_OK;
}

HRESULT MruStore::Insert(DWORD Position, LPCVOID Data, DWORD Size, DWORD &Number)
{
    if (Position > m_Count || !FreeNumber(Number))
        return E_FAIL;

    HRESULT hr = Set(Number, Data, Size);
    if (FAILED(hr))
        return hr;

    MoveMemory(&m_Order[Position + 1], &m_Order[Position], (m_Count - Position) * sizeof(DWORD));
    m_Order[Position] = Number;
    m_Count++;
    m_Changed = true;
    return S_OK;
}

bool MruStore::Remove(DWORD Position)
{
    WCHAR Text[12];
    DWORD Number;

    if (!NumberAt(Position, Number))
        return false;

    Name(Number, Text);
    SHDeleteValueW(m_Key, NULL, Text);
    SHDeleteKeyW(m_Key, Text);

    LocalFree(m_Values[Number].Data);
    ZeroMemory(&m_Values[Number], sizeof(Value));

    m_Count--;
    MoveMemory(&m_Order[Position], &m_Order[Position + 1], (m_Count - Position) * sizeof(DWORD));
    m_Changed = true;
    return true;
}

class CMruDataList
    : public CComObjectRootEx<CComMultiThreadModelNoCS>
    , public IMruDataList2
{
    MruStore m_Store;
    UINT m_Flags = 0;
    SLOTCOMPARE m_Compare = NULL;
    CComPtr<IMruDataCompare> m_Comparer;

    bool IsSame(LPCVOID Wanted, DWORD WantedSize, const BYTE *Data, DWORD Size) const;

public:
    DECLARE_NOT_AGGREGATABLE(CMruDataList)
    BEGIN_COM_MAP(CMruDataList)
        COM_INTERFACE_ENTRY_IID(IID_IMruDataList2, IMruDataList2)
        COM_INTERFACE_ENTRY_IID(IID_IMruDataList, IMruDataList)
    END_COM_MAP()

    STDMETHOD(InitData)(UINT Capacity, UINT Flags, HKEY Key, LPCWSTR SubKey, SLOTCOMPARE Compare) override
    {
        m_Flags = Flags;
        m_Compare = Compare;
        return m_Store.Open(Key, SubKey, Capacity);
    }

    STDMETHOD(InitData2)(UINT Capacity, UINT Flags, HKEY Key, LPCWSTR SubKey, IMruDataCompare *Comparer) override
    {
        m_Comparer = Comparer;
        return InitData(Capacity, Flags, Key, SubKey, NULL);
    }

    STDMETHOD(AddData)(LPCVOID Data, DWORD Size, UINT *Slot) override;
    STDMETHOD(InsertData)(LPCVOID Data, UINT Position, DWORD Size, UINT *Slot) override;
    STDMETHOD(FindData)(LPCVOID Data, DWORD Size, UINT *Position) override;
    STDMETHOD(GetData)(UINT Position, LPVOID Data, DWORD Size) override;
    STDMETHOD(QueryInfo)(UINT Position, UINT *Slot, DWORD *Size) override;

    STDMETHOD(Delete)(UINT Position) override
    {
        return m_Store.Remove(Position) ? S_OK : E_FAIL;
    }
};

bool CMruDataList::IsSame(LPCVOID Wanted, DWORD WantedSize, const BYTE *Data, DWORD Size) const
{
    if (m_Comparer.p)
        return m_Comparer.p->CompareItems((const BYTE *)Wanted, WantedSize, Data, Size) == S_OK;
    if (m_Compare)
        return m_Compare(Wanted, Data, WantedSize) == 0;

    switch (m_Flags & MRU_COMPARE_MASK)
    {
        case MRU_COMPARE_BYTES:
            return Size == WantedSize && !memcmp(Wanted, Data, Size);
        case MRU_COMPARE_TEXT_IGNORE_CASE:
            return !StrCmpIW((PCWSTR)Wanted, (PCWSTR)Data);
        case MRU_COMPARE_TEXT:
            return !StrCmpW((PCWSTR)Wanted, (PCWSTR)Data);
        case MRU_COMPARE_PIDL:
            return !!IEILIsEqual((LPCITEMIDLIST)Wanted, (LPCITEMIDLIST)Data, FALSE);
    }

    FIXME("comparison %#x\n", m_Flags);
    return false;
}

STDMETHODIMP CMruDataList::FindData(LPCVOID Data, DWORD Size, UINT *Position)
{
    for (DWORD i = 0; i < m_Store.Count(); i++)
    {
        const BYTE *Known;
        DWORD Number, KnownSize;

        if (m_Store.NumberAt(i, Number) && m_Store.Get(Number, Known, KnownSize) &&
            IsSame(Data, Size, Known, KnownSize))
        {
            *Position = i;
            return S_OK;
        }
    }
    return E_FAIL;
}

STDMETHODIMP CMruDataList::AddData(LPCVOID Data, DWORD Size, UINT *Slot)
{
    DWORD Number;
    UINT Position;

    if (SUCCEEDED(FindData(Data, Size, &Position)))
    {
        Number = m_Store.Use(Position);
    }
    else
    {
        HRESULT hr = m_Store.Add(Data, Size, Number);
        if (FAILED(hr))
            return hr;
    }

    if (Slot)
        *Slot = Number;
    return S_OK;
}

STDMETHODIMP CMruDataList::InsertData(LPCVOID Data, UINT Position, DWORD Size, UINT *Slot)
{
    DWORD Number;
    HRESULT hr = m_Store.Insert(Position, Data, Size, Number);

    if (SUCCEEDED(hr) && Slot)
        *Slot = Number;
    return hr;
}

STDMETHODIMP CMruDataList::GetData(UINT Position, LPVOID Data, DWORD Size)
{
    const BYTE *Known;
    DWORD Number, KnownSize;

    if (!m_Store.NumberAt(Position, Number))
        return E_FAIL;
    if (!m_Store.Get(Number, Known, KnownSize))
        return E_OUTOFMEMORY;
    if (Size < KnownSize)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);

    CopyMemory(Data, Known, KnownSize);
    return S_OK;
}

STDMETHODIMP CMruDataList::QueryInfo(UINT Position, UINT *Slot, DWORD *Size)
{
    const BYTE *Known;
    DWORD Number, KnownSize;

    if (!m_Store.NumberAt(Position, Number))
        return E_FAIL;

    if (Slot)
        *Slot = Number;
    if (!Size)
        return S_OK;

    if (!m_Store.Get(Number, Known, KnownSize))
        return E_OUTOFMEMORY;
    *Size = KnownSize;
    return S_OK;
}

/* A folder of the list below: its last used child items, and in the same key its own node slot */
struct MruFolder
{
    MruStore Store;
    CComPtr<IShellFolder> Folder;
    MruFolder *Up = NULL;

    bool GetNodeSlot(DWORD &Slot) const
    {
        DWORD Size = sizeof(Slot);
        return SHGetValueW(Store.Key(), NULL, L"NodeSlot", NULL, &Slot, &Size) == ERROR_SUCCESS &&
               Size == sizeof(Slot);
    }

    bool SetNodeSlot(DWORD Slot) const
    {
        return SHSetValueW(Store.Key(), NULL, L"NodeSlot", REG_DWORD, &Slot, sizeof(Slot)) == ERROR_SUCCESS;
    }
};

/*
 * Numbers for the view settings of folders. The key of the list stands for the desktop and holds a tree of keys, one
 * level for each item of an ID list. A folder that has settings keeps their number, counted from 1, as NodeSlot in its
 * key. NodeSlots in the key of the list has a byte for every number.
 */
class CMruPidlList
    : public CComObjectRootEx<CComMultiThreadModelNoCS>
    , public IMruPidlList
{
    MruFolder m_Desktop;
    CHeapPtr<BYTE> m_Slots;
    DWORD m_SlotCount = 0;
    CHandle m_Mutex;

    /* The tree is shared with other processes, so each method holds the mutex while it uses it */
    class Lock
    {
        HANDLE m_Mutex;

    public:
        Lock(HANDLE Mutex) : m_Mutex(Mutex)
        {
            const DWORD Wait = WaitForSingleObject(Mutex, 500);
            if (Wait != WAIT_OBJECT_0 && Wait != WAIT_ABANDONED)
                m_Mutex = NULL;
        }
        ~Lock()
        {
            if (m_Mutex)
                ReleaseMutex(m_Mutex);
        }
        explicit operator bool() const { return m_Mutex != NULL; }
    };

    bool ReadSlots();
    void SaveSlots() const;
    bool TakeSlot(DWORD &Slot);
    bool TakeOldestSlot(DWORD &Slot);
    void ForgetChildren(MruStore &Store);
    HRESULT Walk(LPCITEMIDLIST Pidl, bool Create, MruFolder *&Last);
    void EndWalk(MruFolder *Last);

public:
    DECLARE_NOT_AGGREGATABLE(CMruPidlList)
    BEGIN_COM_MAP(CMruPidlList)
        COM_INTERFACE_ENTRY_IID(IID_IMruPidlList, IMruPidlList)
    END_COM_MAP()

    STDMETHOD(InitList)(UINT Capacity, HKEY Key, LPCWSTR SubKey) override;
    STDMETHOD(UsePidl)(LPCITEMIDLIST Pidl, UINT *Slot, INT *Used) override;
    STDMETHOD(QueryPidl)(LPCITEMIDLIST Pidl, UINT Room, UINT *Slots, UINT *Count) override;
    STDMETHOD(PruneKids)(LPCITEMIDLIST Pidl) override;
};

bool CMruPidlList::ReadSlots()
{
    DWORD Size = m_Desktop.Store.Capacity();

    if (!m_Slots || SHGetValueW(m_Desktop.Store.Key(), NULL, L"NodeSlots", NULL, m_Slots, &Size) != ERROR_SUCCESS)
        return false;

    m_SlotCount = Size;
    return true;
}

void CMruPidlList::SaveSlots() const
{
    SHSetValueW(m_Desktop.Store.Key(), NULL, L"NodeSlots", REG_BINARY, m_Slots, m_SlotCount);
}

STDMETHODIMP CMruPidlList::InitList(UINT Capacity, HKEY Key, LPCWSTR SubKey)
{
    HRESULT hr = m_Desktop.Store.Open(Key, SubKey, Capacity);
    if (FAILED(hr))
        return hr;

    m_Slots.Free();
    m_SlotCount = 0;
    if (!m_Slots.Allocate(max(Capacity, 1u)))
        return E_OUTOFMEMORY;
    ZeroMemory(m_Slots, max(Capacity, 1u));
    ReadSlots();
    SaveSlots();

    if (!m_Mutex)
        m_Mutex.Attach(CreateMutexW(NULL, FALSE, L"Shell.CMruPidlList"));
    return m_Mutex ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

/* Frees the folders of a walk, except the desktop, which every walk starts from */
void CMruPidlList::EndWalk(MruFolder *Last)
{
    while (Last != &m_Desktop)
    {
        MruFolder *Up = Last->Up;
        delete Last;
        Last = Up;
    }
}

/*
 * Goes down the tree along an ID list and makes each step the last used one of its folder. Without Create, S_FALSE says
 * that the tree ends before the ID list does; Last is then the deepest folder there is.
 */
HRESULT CMruPidlList::Walk(LPCITEMIDLIST Pidl, bool Create, MruFolder *&Last)
{
    HRESULT hr = S_OK;

    Last = &m_Desktop;
    for (; Pidl && Pidl->mkid.cb; Pidl = ILGetNext(Pidl))
    {
        if (!Last->Folder)
        {
            hr = SHGetDesktopFolder(&Last->Folder);
            if (FAILED(hr))
                hr = E_FAIL;
        }

        CComHeapPtr<ITEMIDLIST> Item(SUCCEEDED(hr) ? ILCloneFirst(Pidl) : NULL);
        if (SUCCEEDED(hr) && !Item)
            hr = E_OUTOFMEMORY;
        if (FAILED(hr))
            break;

        /* FIXME: Compares the bytes of the item, so a folder whose date has changed is not found again */
        const DWORD Size = Item->mkid.cb + sizeof(WORD);
        const BYTE *Known = NULL;
        DWORD Number = 0, KnownSize, Position;
        for (Position = 0; Position < Last->Store.Count(); Position++)
        {
            if (Last->Store.NumberAt(Position, Number) && Last->Store.Get(Number, Known, KnownSize) &&
                KnownSize == Size && !memcmp(Known, Item, Size))
            {
                break;
            }
        }

        if (Position < Last->Store.Count())
        {
            Last->Store.Use(Position);
        }
        else if (!Create)
        {
            return S_FALSE;
        }
        else
        {
            hr = Last->Store.Add(Item, Size, Number);
            if (FAILED(hr))
                break;
        }

        MruFolder *Next = new MruFolder;
        if (!Next)
        {
            hr = E_OUTOFMEMORY;
            break;
        }

        Next->Up = Last;
        hr = Last->Store.OpenChild(Number, Next->Store);
        Last->Store.Save();
        if (SUCCEEDED(hr) && ILGetNext(Pidl)->mkid.cb &&
            FAILED(Last->Folder->BindToObject(Item, NULL, IID_PPV_ARG(IShellFolder, &Next->Folder))))
        {
            hr = E_FAIL;
        }
        if (FAILED(hr))
        {
            delete Next;
            break;
        }
        Last = Next;
    }

    if (FAILED(hr))
    {
        EndWalk(Last);
        Last = NULL;
    }
    return hr;
}

/* Gives the number of the folder unused for longest to a new one, and forgets that folder */
bool CMruPidlList::TakeOldestSlot(DWORD &Slot)
{
    MruFolder *Last = &m_Desktop;
    DWORD Number, Ignored;
    bool Taken;

    while (Last->Store.Count() && Last->Store.NumberAt(Last->Store.Count() - 1, Number))
    {
        MruFolder *Next = new MruFolder;
        if (!Next)
            break;
        Next->Up = Last;
        if (FAILED(Last->Store.OpenChild(Number, Next->Store)))
        {
            delete Next;
            break;
        }
        Last = Next;
    }

    Taken = !Last->Store.Count() && Last->GetNodeSlot(Slot) && Slot;

    /* The folders above it go too when they were there only to lead to it */
    while (Last != &m_Desktop && !Last->Store.Count())
    {
        MruFolder *Up = Last->Up;
        delete Last;
        Last = Up;
        Last->Store.Remove(Last->Store.Count() - 1);
        if (Last->GetNodeSlot(Ignored))
            break;
    }

    EndWalk(Last);
    return Taken;
}

bool CMruPidlList::TakeSlot(DWORD &Slot)
{
    if (!ReadSlots())
        return false;

    if (m_SlotCount < m_Desktop.Store.Capacity())
    {
        Slot = m_SlotCount++;
    }
    else
    {
        for (Slot = 0; Slot < m_SlotCount && (m_Slots[Slot] & NODE_SLOT_TAKEN); Slot++)
            ;
        if (Slot == m_SlotCount)
            return TakeOldestSlot(Slot);
    }

    m_Slots[Slot++] = NODE_SLOT_TAKEN;
    SaveSlots();
    return true;
}

STDMETHODIMP CMruPidlList::UsePidl(LPCITEMIDLIST Pidl, UINT *Slot, INT *Used)
{
    Lock Locked(m_Mutex);
    MruFolder *Last;
    DWORD Number;
    HRESULT hr;

    if (Used)
        *Used = 0;
    if (!Locked)
        return E_FAIL;

    *Slot = 0;
    hr = Walk(Pidl, true, Last);
    if (FAILED(hr))
        return hr;

    if (Last->GetNodeSlot(Number))
    {
        *Slot = Number;
    }
    else if (TakeSlot(Number))
    {
        *Slot = Number;
        if (!Last->SetNodeSlot(Number))
            hr = E_FAIL;
    }
    else
    {
        hr = E_FAIL;
    }

    EndWalk(Last);
    return hr;
}

STDMETHODIMP CMruPidlList::QueryPidl(LPCITEMIDLIST Pidl, UINT Room, UINT *Slots, UINT *Count)
{
    Lock Locked(m_Mutex);
    MruFolder *Last;
    DWORD Number;
    HRESULT hr;

    if (!Locked)
        return E_FAIL;

    *Count = 0;
    hr = Walk(Pidl, false, Last);
    if (FAILED(hr))
        return hr;

    /* The numbers go from the folder up to the desktop. S_OK promises that the first one is of the folder itself. */
    for (MruFolder *Folder = Last; Folder && *Count < Room; Folder = Folder->Up)
    {
        if (Folder->GetNodeSlot(Number))
            Slots[(*Count)++] = Number;
        else if (Folder == Last)
            hr = S_FALSE;
    }

    EndWalk(Last);
    return *Count ? hr : E_FAIL;
}

void CMruPidlList::ForgetChildren(MruStore &Store)
{
    DWORD Number, Slot;

    while (Store.NumberAt(0, Number))
    {
        {
            MruFolder Child;
            if (SUCCEEDED(Store.OpenChild(Number, Child.Store)))
            {
                if (Child.GetNodeSlot(Slot) && Slot && Slot <= m_SlotCount)
                    m_Slots[Slot - 1] = 0;
                ForgetChildren(Child.Store);
            }
        }
        Store.Remove(0);
    }
}

STDMETHODIMP CMruPidlList::PruneKids(LPCITEMIDLIST Pidl)
{
    Lock Locked(m_Mutex);
    MruFolder *Last;
    HRESULT hr;

    if (!Locked)
        return E_FAIL;
    if (!ReadSlots())
        return S_OK;

    hr = Walk(Pidl, false, Last);
    if (FAILED(hr))
        return hr;

    if (hr == S_OK)
        ForgetChildren(Last->Store);
    else
        hr = E_FAIL;

    EndWalk(Last);
    SaveSlots();
    return hr;
}

template <class T>
static HRESULT CreateList(REFIID riid, void **Object)
{
    CComObject<T> *List;
    HRESULT hr = CComObject<T>::CreateInstance(&List);

    if (FAILED(hr))
        return hr;

    List->AddRef();
    hr = List->QueryInterface(riid, Object);
    List->Release();
    return hr;
}

HRESULT CreateMruDataList(IUnknown *Outer, REFIID riid, void **Object)
{
    return Outer ? CLASS_E_NOAGGREGATION : CreateList<CMruDataList>(riid, Object);
}

HRESULT CreateMruPidlList(IUnknown *Outer, REFIID riid, void **Object)
{
    return Outer ? CLASS_E_NOAGGREGATION : CreateList<CMruPidlList>(riid, Object);
}

EXTERN_C HRESULT
CMruLongList_CreateInstance(DWORD_PTR Unused1, void **Object, DWORD_PTR Unused2)
{
    return Object ? CreateList<CMruDataList>(IID_IMruDataList, Object) : E_POINTER;
}
