/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Several folders shown as one
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include <new>
#include "mergedfolder.h"

#define MERGED_SIGNATURE MAKELONG(MAKEWORD('M', 'g'), MAKEWORD('d', 'I'))
#define NAME_IN_FOLDER (SHGDN_INFOLDER | SHGDN_FORPARSING)

/* The bits of QUERYNAMESPACEINFO.Mask */
#define WANT_FLAGS 0x01
#define WANT_FOLDER 0x02
#define WANT_ID 0x04
#define WANT_LOCATION 0x08
#define WANT_GROUP 0x10
#define WANT_ALL 0x1F

/* What a folder without a selection can do */
#define ATTRIBUTES_OF_NOTHING (SFGAO_CANCOPY | SFGAO_CANMOVE | SFGAO_CANLINK | SFGAO_CANRENAME | SFGAO_CANDELETE | SFGAO_DROPTARGET | \
                               SFGAO_LINK | SFGAO_FOLDER | SFGAO_FILESYSTEM | SFGAO_HASSUBFOLDER)

#pragma pack(push, 1)
/* The parts follow, one for every source that has the item */
struct MERGED_ITEM
{
    USHORT Size;
    USHORT Count;
    ULONG Signature;
};

/* The number of the source and the item there, with the end of a list behind it */
struct MERGED_PART
{
    USHORT Source;
    ITEMIDLIST List;
};
#pragma pack(pop)

struct FOUND_ITEM
{
    PITEMID_CHILD Item;
    PWSTR Name;
    INT Source;
    BOOL IsFolder;
    BOOL IsHidden;
};

static const UINT FirstPart = sizeof(MERGED_ITEM), PartExtra = FIELD_OFFSET(MERGED_PART, List) + sizeof(USHORT);

static UINT GetPartSize(const MERGED_PART *Part)
{
    return PartExtra + Part->List.mkid.cb;
}

static BOOL HasEnd(const MERGED_PART *Part)
{
    return ILIsEmpty(ILGetNext(&Part->List));
}

/* NULL for an item that is not from here */
static const MERGED_ITEM *CheckItem(PCUIDLIST_RELATIVE List)
{
    const MERGED_ITEM *Item = reinterpret_cast<const MERGED_ITEM *>(List);
    const BYTE *Start = reinterpret_cast<const BYTE *>(List);
    UINT Offset = FirstPart;

    if (!Item || Item->Size < FirstPart + PartExtra || Item->Signature != MERGED_SIGNATURE || !Item->Count)
        return NULL;
    for (UINT i = 0; i < Item->Count; i++)
    {
        const MERGED_PART *Part = reinterpret_cast<const MERGED_PART *>(Start + Offset);

        if (Offset + PartExtra > Item->Size || Part->List.mkid.cb < sizeof(USHORT) || Offset + GetPartSize(Part) > Item->Size || !HasEnd(Part))
            return NULL;
        Offset += GetPartSize(Part);
    }
    return Item;
}

static const MERGED_PART *FindPart(const MERGED_ITEM *Item, UINT Index)
{
    const BYTE *Part = reinterpret_cast<const BYTE *>(Item) + FirstPart;

    while (Index--)
        Part += GetPartSize(reinterpret_cast<const MERGED_PART *>(Part));
    return reinterpret_cast<const MERGED_PART *>(Part);
}

static PITEMID_CHILD JoinItems(const FOUND_ITEM *Found, UINT Count)
{
    UINT Size = FirstPart;
    MERGED_ITEM *Item;
    BYTE *Place;

    for (UINT i = 0; i < Count; i++)
        Size += PartExtra + Found[i].Item->mkid.cb;
    if (Size > MAXWORD)
        return NULL;
    Place = static_cast<BYTE *>(CoTaskMemAlloc(Size + sizeof(USHORT)));
    if (!Place)
        return NULL;
    Item = reinterpret_cast<MERGED_ITEM *>(Place);
    Item->Size = static_cast<USHORT>(Size);
    Item->Count = static_cast<USHORT>(Count);
    Item->Signature = MERGED_SIGNATURE;
    Place += FirstPart;
    for (UINT i = 0; i < Count; i++)
    {
        MERGED_PART *Part = reinterpret_cast<MERGED_PART *>(Place);

        Part->Source = static_cast<USHORT>(Found[i].Source);
        CopyMemory(&Part->List, Found[i].Item, Found[i].Item->mkid.cb);
        Place += GetPartSize(Part);
        ZeroMemory(Place - sizeof(USHORT), sizeof(USHORT));
    }
    ZeroMemory(Place, sizeof(USHORT));
    return reinterpret_cast<PITEMID_CHILD>(Item);
}

static HRESULT GetItemName(IShellFolder *Folder, PCUITEMID_CHILD Item, SHGDNF Kind, PWSTR *Name)
{
    STRRET Text;
    HRESULT hr = Folder->GetDisplayNameOf(Item, Kind, &Text);

    return SUCCEEDED(hr) ? StrRetToStrW(&Text, Item, Name) : hr;
}

static BOOL HasAttribute(IShellFolder *Folder, PCUITEMID_CHILD Item, SFGAOF Attribute)
{
    SFGAOF Attributes = Attribute;

    return SUCCEEDED(Folder->GetAttributesOf(1, &Item, &Attributes)) && (Attributes & Attribute);
}

/* An archive is a folder and a file at once, and opens as what it is to its source */
static BOOL IsPlainFolder(IShellFolder *Folder, PCUITEMID_CHILD Item)
{
    return HasAttribute(Folder, Item, SFGAO_FOLDER) && !HasAttribute(Folder, Item, SFGAO_STREAM);
}

static BOOL HasSameName(const FOUND_ITEM *First, const FOUND_ITEM *Second)
{
    return First->IsFolder == Second->IsFolder && CompareStringOrdinal(First->Name, -1, Second->Name, -1, TRUE) == CSTR_EQUAL;
}

/* Files stand in front of folders. Of one name, the first source comes first */
static int __cdecl CompareFound(const void *FirstItem, const void *SecondItem)
{
    const FOUND_ITEM *First = static_cast<const FOUND_ITEM *>(FirstItem), *Second = static_cast<const FOUND_ITEM *>(SecondItem);
    INT Order = First->IsFolder - Second->IsFolder;

    if (!Order)
        Order = CompareStringOrdinal(First->Name, -1, Second->Name, -1, TRUE) - CSTR_EQUAL;
    return Order ? Order : First->Source - Second->Source;
}

/* Reads the sources with the first item that is asked for. A source that cannot be read adds nothing */
class CMergedItems :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IEnumIDList
{
public:
    CMergedItems() : m_Position(0), m_Loaded(FALSE), m_Wanted(0), m_Window(NULL) {}

    ~CMergedItems()
    {
        for (INT i = 0; i < m_Items.GetSize(); i++)
            CoTaskMemFree(m_Items[i].Item);
    }

    DECLARE_NOT_AGGREGATABLE(CMergedItems)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CMergedItems)
        COM_INTERFACE_ENTRY_IID(IID_IEnumIDList, IEnumIDList)
    END_COM_MAP()

    VOID Start(CMergedShellFolder *Folder, HWND Window, SHCONTF Flags)
    {
        m_Folder = Folder;
        m_Window = Window;
        m_Wanted = Flags;
    }

    /* Entries that the flags leave out count as well, so there can be fewer than asked for in the middle of the list */
    STDMETHODIMP Next(ULONG Count, PITEMID_CHILD *Items, ULONG *Fetched) override
    {
        ULONG Done = 0;
        INT End;

        if (Fetched)
            *Fetched = 0;
        if (!Items || !Count || (Count > 1 && !Fetched))
            return E_INVALIDARG;
        Load();
        End = GetPositionAfter(Count);
        while (m_Position < End)
        {
            while (m_Position < m_Items.GetSize() && !IsWanted(&m_Items[m_Position]))
                m_Position++;
            if (m_Position == m_Items.GetSize())
                break;
            Items[Done] = ILClone(m_Items[m_Position].Item);
            if (!Items[Done])
                break;
            m_Position++;
            Done++;
        }
        if (Fetched)
            *Fetched = Done;
        return Done == Count ? S_OK : S_FALSE;
    }

    /* Counts what the flags leave out as well */
    STDMETHODIMP Skip(ULONG Count) override
    {
        Load();
        m_Position = GetPositionAfter(Count);
        return S_OK;
    }

    STDMETHODIMP Reset() override
    {
        m_Position = 0;
        return S_OK;
    }

    STDMETHODIMP Clone(IEnumIDList **Items) override
    {
        CComObject<CMergedItems> *Copy;
        HRESULT hr;

        *Items = NULL;
        Load();
        hr = CComObject<CMergedItems>::CreateInstance(&Copy);
        if (FAILED(hr))
            return hr;
        Copy->AddRef();
        Copy->Start(m_Folder, m_Window, m_Wanted);
        Copy->m_Position = m_Position;
        Copy->m_Loaded = TRUE;
        for (INT i = 0; i < m_Items.GetSize(); i++)
            Copy->AddEntry(ILClone(m_Items[i].Item), m_Items[i].IsFolder, m_Items[i].IsHidden);
        *Items = Copy;
        return S_OK;
    }

private:
    struct MERGED_ENTRY
    {
        PITEMID_CHILD Item;
        BOOL IsFolder;
        BOOL IsHidden;
    };

    INT GetPositionAfter(ULONG Count)
    {
        return m_Position + static_cast<INT>(Smaller(Count, static_cast<ULONG>(m_Items.GetSize() - m_Position)));
    }

    BOOL IsWanted(const MERGED_ENTRY *Entry) const
    {
        return (m_Wanted & (Entry->IsFolder ? SHCONTF_FOLDERS : SHCONTF_NONFOLDERS)) && (!Entry->IsHidden || (m_Wanted & SHCONTF_INCLUDEHIDDEN));
    }

    VOID AddEntry(PITEMID_CHILD Item, BOOL IsFolder, BOOL IsHidden)
    {
        const MERGED_ENTRY Entry = { Item, IsFolder, IsHidden };

        if (Item && !m_Items.Add(Entry))
            CoTaskMemFree(Item);
    }

    VOID ReadSource(INT Source, CSimpleArray<FOUND_ITEM> &Found)
    {
        const CComPtr<IShellFolder> Folder = m_Folder->GetSource(Source)->Folder;
        CComPtr<IEnumIDList> Items;
        FOUND_ITEM Entry = { NULL, NULL, Source };

        /* An item is hidden if it is so in its first source, which all of them know only together */
        if (Folder.p->EnumObjects(m_Window, m_Wanted | SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN, &Items) != S_OK)
            return;
        while (Items->Next(1, &Entry.Item, NULL) == S_OK)
        {
            Entry.IsFolder = HasAttribute(Folder.p, Entry.Item, SFGAO_FOLDER);
            Entry.IsHidden = HasAttribute(Folder.p, Entry.Item, SFGAO_HIDDEN);
            if (SUCCEEDED(GetItemName(Folder.p, Entry.Item, NAME_IN_FOLDER, &Entry.Name)))
            {
                if (Found.Add(Entry))
                    continue;
                CoTaskMemFree(Entry.Name);
            }
            CoTaskMemFree(Entry.Item);
        }
    }

    VOID Load()
    {
        CSimpleArray<FOUND_ITEM> Found;
        INT End;

        if (m_Loaded)
            return;
        m_Loaded = TRUE;
        for (INT i = 0; i < m_Folder->GetSourceCount(); i++)
            ReadSource(i, Found);
        qsort(Found.GetData(), Found.GetSize(), sizeof(FOUND_ITEM), CompareFound);
        for (INT i = 0; i < Found.GetSize(); i = End)
        {
            /* Two items of one source are two items, whatever their names are */
            for (End = i + 1; End < Found.GetSize(); End++)
            {
                if (Found[End].Source == Found[End - 1].Source || !HasSameName(&Found[i], &Found[End]))
                    break;
            }
            AddEntry(JoinItems(&Found[i], End - i), Found[i].IsFolder, Found[i].IsHidden);
        }
        for (INT i = 0; i < Found.GetSize(); i++)
        {
            CoTaskMemFree(Found[i].Item);
            CoTaskMemFree(Found[i].Name);
        }
    }

    CComPtr<CMergedShellFolder> m_Folder;
    CSimpleArray<MERGED_ENTRY> m_Items;
    INT m_Position;
    BOOL m_Loaded;
    SHCONTF m_Wanted;
    HWND m_Window;
};

/* The same items for somebody who sees the folder as a storage */
class CMergedElements :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IEnumSTATSTG
{
public:
    DECLARE_NOT_AGGREGATABLE(CMergedElements)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CMergedElements)
        COM_INTERFACE_ENTRY_IID(IID_IEnumSTATSTG, IEnumSTATSTG)
    END_COM_MAP()

    VOID Start(IShellFolder *Folder, IEnumIDList *Items)
    {
        m_Folder = Folder;
        m_Items = Items;
    }

    STDMETHODIMP Next(ULONG Count, STATSTG *Elements, ULONG *Fetched) override
    {
        ULONG Done = 0;
        HRESULT hr = S_OK;

        for (; Done < Count; Done++)
        {
            CComHeapPtr<ITEMID_CHILD> Item;

            hr = m_Items->Next(1, &Item, NULL);
            if (hr != S_OK)
                break;
            /* TODO: the size and the times */
            ZeroMemory(&Elements[Done], sizeof(*Elements));
            hr = GetItemName(m_Folder, Item, NAME_IN_FOLDER, &Elements[Done].pwcsName);
            if (FAILED(hr))
                break;
            Elements[Done].type = HasAttribute(m_Folder, Item, SFGAO_FOLDER) ? STGTY_STORAGE : STGTY_STREAM;
        }
        if (Fetched)
            *Fetched = Done;
        return hr;
    }

    STDMETHODIMP Skip(ULONG Count) override { return m_Items->Skip(Count); }
    STDMETHODIMP Reset() override { return m_Items->Reset(); }

    STDMETHODIMP Clone(IEnumSTATSTG **Elements) override
    {
        CComPtr<IEnumIDList> Items;
        HRESULT hr = m_Items->Clone(&Items);

        *Elements = NULL;
        return SUCCEEDED(hr) ? Create(m_Folder, Items, Elements) : hr;
    }

    static HRESULT Create(IShellFolder *Folder, IEnumIDList *Items, IEnumSTATSTG **Elements)
    {
        CComObject<CMergedElements> *Object;
        HRESULT hr = CComObject<CMergedElements>::CreateInstance(&Object);

        if (FAILED(hr))
            return hr;
        Object->AddRef();
        Object->Start(Folder, Items);
        *Elements = Object;
        return S_OK;
    }

private:
    CComPtr<IShellFolder> m_Folder;
    CComPtr<IEnumIDList> m_Items;
};

CMergedShellFolder::~CMergedShellFolder()
{
    for (INT i = 0; i < m_Sources.GetSize(); i++)
        delete m_Sources[i];
}

MERGED_SOURCE *CMergedShellFolder::FindSource(MERGED_ROLE Role) const
{
    for (INT i = 0; i < m_Sources.GetSize(); i++)
    {
        if ((m_Sources[i]->Flags & Role) == static_cast<ULONG>(Role))
            return m_Sources[i];
    }
    return NULL;
}

/* The item of the source that answers. NULL for an item that is not from here */
PCUITEMID_CHILD CMergedShellFolder::FindAnswer(PCUIDLIST_RELATIVE List, MERGED_ROLE Role, MERGED_SOURCE **Source) const
{
    const MERGED_ITEM *Item = CheckItem(List);
    const MERGED_PART *Answer = NULL;

    for (UINT i = 0; Item && i < Item->Count; i++)
    {
        const MERGED_PART *Part = FindPart(Item, i);

        if (Part->Source >= m_Sources.GetSize())
            return NULL;
        if (!Answer || (m_Sources[Part->Source]->Flags & Role) == static_cast<ULONG>(Role))
        {
            Answer = Part;
            *Source = m_Sources[Part->Source];
            if (((*Source)->Flags & Role) == static_cast<ULONG>(Role))
                break;
        }
    }
    return Answer ? reinterpret_cast<PCUITEMID_CHILD>(&Answer->List) : NULL;
}

/* The columns without an item are those of the source that has the names */
HRESULT CMergedShellFolder::GetDetailsSource(PCUITEMID_CHILD *Item, IShellFolder2 **Folder)
{
    MERGED_SOURCE *Source = FindSource(ROLE_NAME);

    if (!Source && m_Sources.GetSize())
        Source = m_Sources[0];
    if (*Item)
    {
        *Item = FindAnswer(*Item, ROLE_NAME, &Source);
        if (!*Item)
            return E_INVALIDARG;
    }
    return Source ? Source->Folder->QueryInterface(IID_PPV_ARGS(Folder)) : E_FAIL;
}

/* A text that lies in the item of the source is none in the item of this folder */
static HRESULT TakeText(STRRET *Text, PCUITEMID_CHILD Item)
{
    PWSTR Copy;
    HRESULT hr;

    if (Text->uType != STRRET_OFFSET)
        return S_OK;
    hr = StrRetToStrW(Text, Item, &Copy);
    if (FAILED(hr))
        return hr;
    Text->uType = STRRET_WSTR;
    Text->pOleStr = Copy;
    return S_OK;
}

/* The same place again takes the number of the source that was there */
STDMETHODIMP CMergedShellFolder::AddNameSpace(const GUID *Id, IShellFolder *Folder, PCIDLIST_ABSOLUTE Location, ULONG Flags, UINT Group)
{
    MERGED_SOURCE *Source;
    INT Index = 0;

    if (!Folder || !Location)
        return E_INVALIDARG;
    while (Index < m_Sources.GetSize() && !ILIsEqual(m_Sources[Index]->Location, Location))
        Index++;
    if (Index == m_Sources.GetSize())
    {
        Source = Index <= MAXWORD ? new (std::nothrow) MERGED_SOURCE : NULL;
        if (!Source)
            return E_OUTOFMEMORY;
        Source->Location.Attach(ILClone(Location));
        if (!Source->Location || !m_Sources.Add(Source))
        {
            delete Source;
            return E_OUTOFMEMORY;
        }
    }
    Source = m_Sources[Index];
    Source->Folder = Folder;
    Source->Id = Id ? *Id : GUID_NULL;
    Source->Flags = Flags;
    Source->Group = Group;
    return S_OK;
}

STDMETHODIMP CMergedShellFolder::GetNameSpaceID(PCUITEMID_CHILD Item, GUID *Id)
{
    MERGED_SOURCE *Source;

    if (!FindAnswer(Item, ROLE_ANY, &Source))
        return E_INVALIDARG;
    *Id = Source->Id;
    return S_OK;
}

STDMETHODIMP CMergedShellFolder::QueryNameSpace(ULONG Number, GUID *Id, IShellFolder **Folder)
{
    if (Number >= static_cast<ULONG>(m_Sources.GetSize()))
        return E_INVALIDARG;
    if (Id)
        *Id = m_Sources[Number]->Id;
    return Folder ? m_Sources[Number]->Folder->QueryInterface(IID_PPV_ARGS(Folder)) : S_OK;
}

STDMETHODIMP CMergedShellFolder::EnumNameSpace(ULONG Index, ULONG *Number)
{
    if (Index >= static_cast<ULONG>(m_Sources.GetSize()))
        return HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS);
    *Number = Index;
    return S_OK;
}

/* S_FALSE says that there are less than asked for */
STDMETHODIMP CMergedShellFolder::UnWrapIDList(PCUITEMID_CHILD Item, LONG Count, IShellFolder **Folders, PIDLIST_ABSOLUTE *Locations,
                                              PIDLIST_ABSOLUTE *Items, LONG *Found)
{
    const MERGED_ITEM *Merged = CheckItem(Item);
    LONG Done = 0;

    if (Count <= 0)
        return E_INVALIDARG;
    for (; Merged && Done < Count && Done < Merged->Count; Done++)
    {
        const MERGED_PART *Part = FindPart(Merged, Done);
        const MERGED_SOURCE *Source;

        if (Part->Source >= m_Sources.GetSize())
            break;
        Source = m_Sources[Part->Source];
        if (Folders)
        {
            Folders[Done] = Source->Folder.p;
            Folders[Done]->AddRef();
        }
        if (Locations)
            Locations[Done] = ILClone(Source->Location);
        if (Items)
            Items[Done] = ILClone(&Part->List);
    }
    if (Found)
        *Found = Done;
    return Done == Count ? S_OK : S_FALSE;
}

STDMETHODIMP CMergedShellFolder::QueryNameSpace2(ULONG Number, QUERYNAMESPACEINFO *Info)
{
    const MERGED_SOURCE *Source;

    if (Number >= static_cast<ULONG>(m_Sources.GetSize()) || Info->Size != sizeof(*Info) || (Info->Mask & ~WANT_ALL))
        return E_INVALIDARG;
    Source = m_Sources[Number];
    if (Info->Mask & WANT_LOCATION)
    {
        Info->Location = ILClone(Source->Location);
        if (!Info->Location)
            return E_OUTOFMEMORY;
    }
    if (Info->Mask & WANT_FLAGS)
        Info->Flags = Source->Flags;
    if (Info->Mask & WANT_ID)
        Info->Id = Source->Id;
    if (Info->Mask & WANT_GROUP)
        Info->Group = Source->Group;
    if (Info->Mask & WANT_FOLDER)
    {
        Info->Folder = Source->Folder.p;
        Info->Folder->AddRef();
    }
    return S_OK;
}

STDMETHODIMP CMergedShellFolder::GetNameSpaceGroupID(PCUITEMID_CHILD Item, UINT *Group)
{
    MERGED_SOURCE *Source;

    if (!FindAnswer(Item, ROLE_ANY, &Source))
        return E_INVALIDARG;
    *Group = Source->Group;
    return S_OK;
}

STDMETHODIMP CMergedShellFolder::GetFlagsForChild(PCUITEMID_CHILD Item, REFGUID Id, DWORD *Flags)
{
    const MERGED_ITEM *Merged = CheckItem(Item);

    *Flags = 0;
    for (UINT i = 0; Merged && i < Merged->Count; i++)
    {
        const MERGED_PART *Part = FindPart(Merged, i);

        if (Part->Source < m_Sources.GetSize() && IsEqualGUID(m_Sources[Part->Source]->Id, Id))
            return S_OK;
    }
    return E_INVALIDARG;
}

/* Every source that knows the name adds its item. What follows a backslash is a matter of the folder below */
STDMETHODIMP CMergedShellFolder::ParseDisplayName(HWND Owner, IBindCtx *Context, LPWSTR Name, ULONG *Eaten, PIDLIST_RELATIVE *Item,
                                                  ULONG *Attributes)
{
    CSimpleArray<FOUND_ITEM> Found;
    CComHeapPtr<WCHAR> First;
    CComHeapPtr<ITEMID_CHILD> Joined;
    HRESULT hr = E_INVALIDARG;
    PWSTR Rest;

    *Item = NULL;
    if (!Name || FAILED(SHStrDupW(Name, &First)))
        return Name ? E_OUTOFMEMORY : E_INVALIDARG;
    Rest = StrChrW(First, L'\\');
    if (Rest)
        *Rest++ = UNICODE_NULL;

    for (INT i = 0; i < m_Sources.GetSize(); i++)
    {
        IShellFolder *Folder = m_Sources[i]->Folder;
        PIDLIST_RELATIVE List = NULL;
        FOUND_ITEM Entry = { NULL, NULL, i };
        const HRESULT Answer = Folder->ParseDisplayName(Owner, Context, First, NULL, &List, NULL);

        if (FAILED(Answer) || !List)
        {
            hr = Found.GetSize() ? hr : Answer;
            continue;
        }
        Entry.Item = reinterpret_cast<PITEMID_CHILD>(List);
        if (!Found.Add(Entry))
            CoTaskMemFree(List);
        hr = S_OK;
    }
    if (Found.GetSize())
    {
        Joined.Attach(JoinItems(Found.GetData(), Found.GetSize()));
        hr = Joined ? S_OK : E_OUTOFMEMORY;
    }
    for (INT i = 0; i < Found.GetSize(); i++)
        CoTaskMemFree(Found[i].Item);
    if (FAILED(hr))
        return hr;

    if (Rest && *Rest)
    {
        CComHeapPtr<ITEMIDLIST_RELATIVE> Below;
        CComPtr<IShellFolder> Folder;

        hr = BindToObject(Joined, Context, IID_PPV_ARGS(&Folder));
        if (SUCCEEDED(hr))
            hr = Folder->ParseDisplayName(Owner, Context, Rest, NULL, &Below, Attributes);
        if (FAILED(hr))
            return hr;
        *Item = reinterpret_cast<PIDLIST_RELATIVE>(ILCombine(reinterpret_cast<PCIDLIST_ABSOLUTE>(static_cast<ITEMID_CHILD *>(Joined)), Below));
        return *Item ? S_OK : E_OUTOFMEMORY;
    }
    if (Attributes && *Attributes)
    {
        PCUITEMID_CHILD Child = Joined;

        hr = GetAttributesOf(1, &Child, Attributes);
    }
    if (SUCCEEDED(hr))
        *Item = reinterpret_cast<PIDLIST_RELATIVE>(Joined.Detach());
    return hr;
}

STDMETHODIMP CMergedShellFolder::EnumObjects(HWND Owner, SHCONTF Flags, IEnumIDList **Items)
{
    CComObject<CMergedItems> *Object;
    HRESULT hr;

    *Items = NULL;
    if (!m_Sources.GetSize())
        return E_FAIL;
    hr = CComObject<CMergedItems>::CreateInstance(&Object);
    if (FAILED(hr))
        return hr;
    Object->AddRef();
    Object->Start(this, Owner, Flags);
    *Items = Object;
    return S_OK;
}

/* Tells the parser of a file system folder that a name belongs to a folder, also when there is none with it yet */
class CFolderDescription :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IFileSystemBindData
{
    WIN32_FIND_DATAW m_Data = { FILE_ATTRIBUTE_DIRECTORY };

public:
    STDMETHODIMP SetFindData(const WIN32_FIND_DATAW *Data) override
    {
        m_Data = *Data;
        return S_OK;
    }
    STDMETHODIMP GetFindData(WIN32_FIND_DATAW *Data) override
    {
        *Data = m_Data;
        return S_OK;
    }

    DECLARE_NOT_AGGREGATABLE(CFolderDescription)

    BEGIN_COM_MAP(CFolderDescription)
        COM_INTERFACE_ENTRY_IID(IID_IFileSystemBindData, IFileSystemBindData)
    END_COM_MAP()
};

static HRESULT CreateFolderContext(IBindCtx **Context)
{
    CComObject<CFolderDescription> *Description;
    CComPtr<IFileSystemBindData> Hold;
    HRESULT hr = CComObject<CFolderDescription>::CreateInstance(&Description);

    if (FAILED(hr))
        return hr;
    Hold = Description;
    hr = CreateBindCtx(0, Context);
    return SUCCEEDED(hr) ? (*Context)->RegisterObjectParam(const_cast<PWSTR>(STR_FILE_SYS_BIND_DATA), Hold) : hr;
}

/* A source on a disk that does not have the folder yet takes part in it as well, and shows what comes into it later */
HRESULT CMergedShellFolder::BindSource(INT Index, const MERGED_ITEM *Item, PCWSTR Name, IBindCtx *Context, IShellFolder **Folder)
{
    const MERGED_SOURCE *Source = m_Sources[Index];
    CComHeapPtr<ITEMIDLIST_RELATIVE> List;
    CComPtr<IBindCtx> Future;
    WCHAR Path[MAX_PATH];
    HRESULT hr;

    for (UINT i = 0; i < Item->Count; i++)
    {
        const MERGED_PART *Part = FindPart(Item, i);

        if (Part->Source == Index)
            return Source->Folder.p->BindToObject(&Part->List, Context, IID_PPV_ARGS(Folder));
    }
    if (!Name || !SHGetPathFromIDListW(Source->Location, Path) || !PathAppendW(Path, Name))
        return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    if (PathFileExistsW(Path) && !PathIsDirectoryW(Path))
        return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
    hr = CreateFolderContext(&Future);
    if (SUCCEEDED(hr))
        hr = Source->Folder.p->ParseDisplayName(NULL, Future, PathFindFileNameW(Path), NULL, &List, NULL);
    return SUCCEEDED(hr) ? Source->Folder.p->BindToObject(List, Context, IID_PPV_ARGS(Folder)) : hr;
}

/* One more merged folder, from the folders that the item stands for. A folder that cannot say where it is cannot be in one */
HRESULT CMergedShellFolder::BindMerged(PCUIDLIST_RELATIVE Item, IBindCtx *Context, REFIID Interface, void **Object)
{
    CComObject<CMergedShellFolder> *Folder;
    CComPtr<IShellFolder2> Hold;
    CComHeapPtr<WCHAR> Name;
    MERGED_SOURCE *Source;
    const PCUITEMID_CHILD Own = FindAnswer(Item, ROLE_NAME, &Source);
    HRESULT hr = CComObject<CMergedShellFolder>::CreateInstance(&Folder);

    if (FAILED(hr))
        return hr;
    Hold = Folder;
    GetItemName(Source->Folder, Own, NAME_IN_FOLDER, &Name);
    for (INT i = 0; i < m_Sources.GetSize(); i++)
    {
        CComHeapPtr<ITEMIDLIST_ABSOLUTE> Location;
        CComPtr<IShellFolder> Child;

        Source = m_Sources[i];
        hr = BindSource(i, CheckItem(Item), Name, Context, &Child);
        if (SUCCEEDED(hr))
            hr = SHGetIDListFromObject(Child, &Location);
        if (SUCCEEDED(hr))
            Folder->AddNameSpace(&Source->Id, Child, Location, Source->Flags, Source->Group);
    }
    if (!Folder->GetSourceCount())
        return E_FAIL;
    if (m_Location)
    {
        CComHeapPtr<ITEMID_CHILD> Own;
        CComHeapPtr<ITEMIDLIST_ABSOLUTE> Location;

        Own.Attach(ILCloneFirst(Item));
        Location.Attach(ILCombine(m_Location, Own));
        if (!Location)
            return E_OUTOFMEMORY;
        hr = Folder->Initialize(Location);
        if (FAILED(hr))
            return hr;
    }
    return Folder->QueryInterface(Interface, Object);
}

STDMETHODIMP CMergedShellFolder::BindToObject(PCUIDLIST_RELATIVE Item, IBindCtx *Context, REFIID Interface, void **Object)
{
    MERGED_SOURCE *Source;
    PCUITEMID_CHILD Answer = FindAnswer(Item, ROLE_ATTRIBUTES, &Source);
    PCUIDLIST_RELATIVE Rest;

    *Object = NULL;
    if (!Answer)
        return E_INVALIDARG;
    Rest = ILGetNext(Item);
    if (!ILIsEmpty(Rest))
    {
        CComHeapPtr<ITEMID_CHILD> Own;
        CComPtr<IShellFolder> Folder;
        HRESULT hr;

        Own.Attach(ILCloneFirst(Item));
        hr = Own ? BindToObject(Own, Context, IID_PPV_ARGS(&Folder)) : E_OUTOFMEMORY;
        return SUCCEEDED(hr) ? Folder->BindToObject(Rest, Context, Interface, Object) : hr;
    }
    if (IsPlainFolder(Source->Folder, Answer) && SUCCEEDED(BindMerged(Item, Context, Interface, Object)))
        return S_OK;
    Answer = FindAnswer(Item, ROLE_OPEN, &Source);
    return Source->Folder->BindToObject(Answer, Context, Interface, Object);
}

STDMETHODIMP CMergedShellFolder::BindToStorage(PCUIDLIST_RELATIVE Item, IBindCtx *Context, REFIID Interface, void **Object)
{
    return BindToObject(Item, Context, Interface, Object);
}

static HRESULT MakeOrder(INT Order)
{
    return MAKE_HRESULT(SEVERITY_SUCCESS, 0, static_cast<USHORT>(Order < 0 ? -1 : Order > 0));
}

/* Folders stand in front of files. Items of one source are ordered by it, and others by their names */
STDMETHODIMP CMergedShellFolder::CompareIDs(LPARAM Column, PCUIDLIST_RELATIVE First, PCUIDLIST_RELATIVE Second)
{
    MERGED_SOURCE *FirstSource, *SecondSource;
    const PCUITEMID_CHILD FirstItem = FindAnswer(First, ROLE_NAME, &FirstSource), SecondItem = FindAnswer(Second, ROLE_NAME, &SecondSource);
    PCUIDLIST_RELATIVE FirstRest, SecondRest;
    CComHeapPtr<ITEMID_CHILD> Own;
    CComPtr<IShellFolder> Folder;
    HRESULT hr;
    INT Order;

    if (!FirstItem || !SecondItem)
        return E_INVALIDARG;
    Order = HasAttribute(SecondSource->Folder, SecondItem, SFGAO_FOLDER) - HasAttribute(FirstSource->Folder, FirstItem, SFGAO_FOLDER);
    if (Order)
        return MakeOrder(Order);
    if (FirstSource == SecondSource)
    {
        hr = FirstSource->Folder->CompareIDs(Column, FirstItem, SecondItem);
        if (FAILED(hr) || HRESULT_CODE(hr))
            return hr;
    }
    else
    {
        CComHeapPtr<WCHAR> FirstName, SecondName;

        /* TODO: the other columns */
        hr = GetItemName(FirstSource->Folder, FirstItem, SHGDN_INFOLDER, &FirstName);
        if (SUCCEEDED(hr))
            hr = GetItemName(SecondSource->Folder, SecondItem, SHGDN_INFOLDER, &SecondName);
        if (FAILED(hr))
            return hr;
        Order = lstrcmpiW(FirstName, SecondName);
        if (Order)
            return MakeOrder(Order);
    }

    FirstRest = ILGetNext(First);
    SecondRest = ILGetNext(Second);
    if (ILIsEmpty(FirstRest) || ILIsEmpty(SecondRest))
        return MakeOrder(ILIsEmpty(SecondRest) - ILIsEmpty(FirstRest));
    Own.Attach(ILCloneFirst(First));
    hr = Own ? BindToObject(Own, NULL, IID_PPV_ARGS(&Folder)) : E_OUTOFMEMORY;
    return SUCCEEDED(hr) ? Folder->CompareIDs(Column, FirstRest, SecondRest) : hr;
}

/* What is dropped on the folder goes where new items go. Everything else is a matter of the source for the view */
STDMETHODIMP CMergedShellFolder::CreateViewObject(HWND Owner, REFIID Interface, void **Object)
{
    const SFV_CREATE View = { sizeof(View), static_cast<IShellFolder2 *>(this) };
    const BOOL IsDrop = IsEqualIID(Interface, IID_IDropTarget);
    MERGED_SOURCE *Source = FindSource(IsDrop ? ROLE_OPEN : ROLE_VIEW);

    *Object = NULL;
    if (IsEqualIID(Interface, IID_IShellView))
    {
        if (!m_Location)
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        return SHCreateShellFolderView(&View, reinterpret_cast<IShellView **>(Object));
    }
    if (!Source && IsDrop && m_Sources.GetSize())
        Source = m_Sources[0];
    return Source ? Source->Folder->CreateViewObject(Owner, Interface, Object) : E_FAIL;
}

STDMETHODIMP CMergedShellFolder::GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes)
{
    MERGED_SOURCE *Source;

    for (UINT i = 0; i < Count; i++)
    {
        if (!FindAnswer(Items[i], ROLE_ATTRIBUTES, &Source))
            return E_INVALIDARG;
    }
    if (!Count)
        *Attributes &= ATTRIBUTES_OF_NOTHING;
    for (UINT i = 0; i < Count; i++)
    {
        PCUITEMID_CHILD Item = FindAnswer(Items[i], ROLE_ATTRIBUTES, &Source);
        SFGAOF Own = *Attributes;
        const HRESULT hr = Source->Folder->GetAttributesOf(1, &Item, &Own);

        if (FAILED(hr))
            return hr;
        *Attributes &= Own;
    }
    return S_OK;
}

/* The source knows best what can be done with its items. Items of several sources only have this folder in common */
STDMETHODIMP CMergedShellFolder::GetUIObjectOf(HWND Owner, UINT Count, PCUITEMID_CHILD_ARRAY Items, REFIID Interface, UINT *Reserved,
                                               void **Object)
{
    static const ITEMIDLIST Nowhere = {};
    const DEFCONTEXTMENU Menu = { Owner, NULL, m_Location, static_cast<IShellFolder2 *>(this), Count, Items };
    CComHeapPtr<PCUITEMID_CHILD> Own;
    MERGED_SOURCE *First = NULL, *Source;
    BOOL IsMixed = FALSE;

    *Object = NULL;
    if (!Count)
        return E_INVALIDARG;
    if (!Own.Allocate(Count))
        return E_OUTOFMEMORY;
    for (UINT i = 0; i < Count; i++)
    {
        Own[i] = FindAnswer(Items[i], ROLE_OBJECT, &Source);
        if (!Own[i])
            return E_FAIL;
        IsMixed |= i && Source != First;
        First = i ? First : Source;
    }
    if (IsEqualIID(Interface, IID_IDataObject))
        return SHCreateDataObject(m_Location ? static_cast<PCIDLIST_ABSOLUTE>(m_Location) : reinterpret_cast<PCIDLIST_ABSOLUTE>(&Nowhere),
                                  Count, Items, NULL, Interface, Object);
    if (IsMixed && IsEqualIID(Interface, IID_IContextMenu))
        return SHCreateDefaultContextMenu(&Menu, Interface, Object);
    return First->Folder->GetUIObjectOf(Owner, IsMixed ? 1 : Count, Own, Interface, Reserved, Object);
}

STDMETHODIMP CMergedShellFolder::GetDisplayNameOf(PCUITEMID_CHILD Item, SHGDNF Kind, STRRET *Name)
{
    MERGED_SOURCE *Source;
    const PCUITEMID_CHILD Answer = FindAnswer(Item, ROLE_NAME, &Source);
    HRESULT hr;

    if (!Answer)
        return E_INVALIDARG;
    hr = Source->Folder->GetDisplayNameOf(Answer, Kind, Name);
    return SUCCEEDED(hr) ? TakeText(Name, Answer) : hr;
}

/* The others keep their name, and from now on they are items of their own */
STDMETHODIMP CMergedShellFolder::SetNameOf(HWND Owner, PCUITEMID_CHILD Item, LPCWSTR Name, SHGDNF Kind, PITEMID_CHILD *NewItem)
{
    MERGED_SOURCE *Source;
    const PCUITEMID_CHILD Answer = FindAnswer(Item, ROLE_NAME, &Source);

    if (NewItem)
        *NewItem = NULL;
    return Answer ? Source->Folder->SetNameOf(Owner, Answer, Name, Kind, NULL) : E_INVALIDARG;
}

STDMETHODIMP CMergedShellFolder::GetDefaultColumnState(UINT Column, SHCOLSTATEF *State)
{
    CComPtr<IShellFolder2> Folder;
    PCUITEMID_CHILD Item = NULL;
    HRESULT hr = GetDetailsSource(&Item, &Folder);

    return SUCCEEDED(hr) ? Folder->GetDefaultColumnState(Column, State) : hr;
}

STDMETHODIMP CMergedShellFolder::GetDetailsEx(PCUITEMID_CHILD Item, const SHCOLUMNID *Column, VARIANT *Value)
{
    CComPtr<IShellFolder2> Folder;
    HRESULT hr = Item ? GetDetailsSource(&Item, &Folder) : E_INVALIDARG;

    return SUCCEEDED(hr) ? Folder->GetDetailsEx(Item, Column, Value) : hr;
}

/* The heading of a column, if there is no item */
STDMETHODIMP CMergedShellFolder::GetDetailsOf(PCUITEMID_CHILD Item, UINT Column, SHELLDETAILS *Details)
{
    CComPtr<IShellFolder2> Folder;
    HRESULT hr = GetDetailsSource(&Item, &Folder);

    if (SUCCEEDED(hr))
        hr = Folder->GetDetailsOf(Item, Column, Details);
    return SUCCEEDED(hr) && Item ? TakeText(&Details->str, Item) : hr;
}

STDMETHODIMP CMergedShellFolder::MapColumnToSCID(UINT Column, SHCOLUMNID *Id)
{
    CComPtr<IShellFolder2> Folder;
    PCUITEMID_CHILD Item = NULL;
    HRESULT hr = GetDetailsSource(&Item, &Folder);

    return SUCCEEDED(hr) ? Folder->MapColumnToSCID(Column, Id) : hr;
}

STDMETHODIMP CMergedShellFolder::GetClassID(CLSID *Class)
{
    *Class = CLSID_MergedFolder;
    return S_OK;
}

STDMETHODIMP CMergedShellFolder::Initialize(PCIDLIST_ABSOLUTE Location)
{
    m_Location.Free();
    m_Location.Attach(ILClone(Location));
    return m_Location || !Location ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CMergedShellFolder::GetCurFolder(PIDLIST_ABSOLUTE *Location)
{
    *Location = NULL;
    if (!m_Location)
        return S_FALSE;
    *Location = ILClone(m_Location);
    return *Location ? S_OK : E_OUTOFMEMORY;
}

HRESULT CMergedShellFolder::GetNewStorage(IStorage **Storage)
{
    const MERGED_SOURCE *Source = FindSource(ROLE_OPEN);

    *Storage = NULL;
    if (!Source && m_Sources.GetSize())
        Source = m_Sources[0];
    return Source ? Source->Folder.p->QueryInterface(IID_PPV_ARGS(Storage)) : E_FAIL;
}

/* The source for new elements is asked before the others. The first that has the element does it */
template <typename ACTION>
HRESULT CMergedShellFolder::DoWithElement(ACTION Action)
{
    CComPtr<IStorage> Storage;
    HRESULT hr = GetNewStorage(&Storage);

    hr = SUCCEEDED(hr) ? Action(Storage.p) : STG_E_FILENOTFOUND;
    for (INT i = 0; i < m_Sources.GetSize() && (hr == STG_E_FILENOTFOUND || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)); i++)
    {
        CComPtr<IStorage> Other;

        if (SUCCEEDED(m_Sources[i]->Folder->QueryInterface(IID_PPV_ARGS(&Other))))
            hr = Action(Other.p);
    }
    return hr;
}

STDMETHODIMP CMergedShellFolder::CreateStream(LPCWSTR Name, DWORD Mode, DWORD, DWORD, IStream **Stream)
{
    CComPtr<IStorage> Storage;
    HRESULT hr = GetNewStorage(&Storage);

    *Stream = NULL;
    return SUCCEEDED(hr) ? Storage->CreateStream(Name, Mode, 0, 0, Stream) : hr;
}

STDMETHODIMP CMergedShellFolder::CreateStorage(LPCWSTR Name, DWORD Mode, DWORD, DWORD, IStorage **NewStorage)
{
    CComPtr<IStorage> Storage;
    HRESULT hr = GetNewStorage(&Storage);

    *NewStorage = NULL;
    return SUCCEEDED(hr) ? Storage->CreateStorage(Name, Mode, 0, 0, NewStorage) : hr;
}

STDMETHODIMP CMergedShellFolder::OpenStream(LPCWSTR Name, void *, DWORD Mode, DWORD, IStream **Stream)
{
    *Stream = NULL;
    return DoWithElement([=](IStorage *Storage) { return Storage->OpenStream(Name, NULL, Mode, 0, Stream); });
}

STDMETHODIMP CMergedShellFolder::OpenStorage(LPCWSTR Name, IStorage *Priority, DWORD Mode, SNB Excluded, DWORD, IStorage **Opened)
{
    *Opened = NULL;
    return DoWithElement([=](IStorage *Storage) { return Storage->OpenStorage(Name, Priority, Mode, Excluded, 0, Opened); });
}

STDMETHODIMP CMergedShellFolder::MoveElementTo(LPCWSTR Name, IStorage *Target, LPCWSTR NewName, DWORD Flags)
{
    return DoWithElement([=](IStorage *Storage) { return Storage->MoveElementTo(Name, Target, NewName, Flags); });
}

STDMETHODIMP CMergedShellFolder::DestroyElement(LPCWSTR Name)
{
    return DoWithElement([=](IStorage *Storage) { return Storage->DestroyElement(Name); });
}

STDMETHODIMP CMergedShellFolder::RenameElement(LPCWSTR Name, LPCWSTR NewName)
{
    return DoWithElement([=](IStorage *Storage) { return Storage->RenameElement(Name, NewName); });
}

STDMETHODIMP CMergedShellFolder::EnumElements(DWORD, void *, DWORD, IEnumSTATSTG **Elements)
{
    CComPtr<IEnumIDList> Items;
    HRESULT hr = EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN, &Items);

    *Elements = NULL;
    return SUCCEEDED(hr) ? CMergedElements::Create(static_cast<IShellFolder2 *>(this), Items, Elements) : hr;
}

STDMETHODIMP CMergedShellFolder::GetFolderType(FOLDERTYPEID *Type)
{
    *Type = FOLDERTYPEID_Generic;
    return S_OK;
}

STDMETHODIMP CMergedShellFolder::SetOwner(IUnknown *Owner)
{
    m_Owner = Owner;
    return S_OK;
}

STDMETHODIMP CMergedShellFolder::RemoveBackReferences()
{
    m_Owner.Release();
    return S_OK;
}
