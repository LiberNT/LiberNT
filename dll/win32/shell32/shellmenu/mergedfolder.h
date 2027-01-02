/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Several folders shown as one
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

struct MERGED_ITEM;

/* What a source is asked about the items that others have as well. Without such a source it is the first one with the item */
enum MERGED_ROLE
{
    ROLE_ANY = 0,
    ROLE_OPEN = 0x0100,
    ROLE_VIEW = 0x0400,
    ROLE_NAME = 0x1000,
    ROLE_ATTRIBUTES = ROLE_NAME | 0x0800,
    ROLE_OBJECT = 0x2000,
};

/* What QueryNameSpace2 tells about a source. The caller says with Mask what it wants, and with Size that it means this structure */
struct QUERYNAMESPACEINFO
{
    DWORD Size;
    DWORD Mask;
    DWORD Flags;
    IShellFolder *Folder;
    GUID Id;
    PIDLIST_ABSOLUTE Location;
    UINT Group;
};

struct MERGED_SOURCE
{
    CComPtr<IShellFolder> Folder;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> Location;
    GUID Id;
    ULONG Flags;
    UINT Group;
};

/*
 * An item of this folder holds the items of all sources that have one of its name, in the order of the sources. The flags of a source
 * tell what it answers for all of them. A folder in it opens as a merged folder again.
 */
class CMergedShellFolder :
    public CComCoClass<CMergedShellFolder, &CLSID_MergedFolder>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IAugmentedShellFolder,
    public IShellFolder2,
    public IPersistFolder2,
    public IStorage,
    public IFolderType,
    public IShellService,
    public IObjectWithBackReferences
{
public:
    virtual ~CMergedShellFolder();

    DECLARE_REGISTRY_RESOURCEID(IDR_SHELL_MERGED_FOLDER)
    DECLARE_NOT_AGGREGATABLE(CMergedShellFolder)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CMergedShellFolder)
        COM_INTERFACE_ENTRY_IID(IID_IAugmentedShellFolder, IAugmentedShellFolder)
        COM_INTERFACE_ENTRY_IID(IID_IShellFolder2, IShellFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IShellFolder, IShellFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder2, IPersistFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder, IPersistFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersistFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IStorage, IStorage)
        COM_INTERFACE_ENTRY_IID(IID_IFolderType, IFolderType)
        COM_INTERFACE_ENTRY_IID(IID_IShellService, IShellService)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithBackReferences, IObjectWithBackReferences)
    END_COM_MAP()

    /* IAugmentedShellFolder */
    STDMETHODIMP AddNameSpace(const GUID *Id, IShellFolder *Folder, PCIDLIST_ABSOLUTE Location, ULONG Flags, UINT Group) override;
    STDMETHODIMP GetNameSpaceID(PCUITEMID_CHILD Item, GUID *Id) override;
    STDMETHODIMP QueryNameSpace(ULONG Number, GUID *Id, IShellFolder **Folder) override;
    STDMETHODIMP EnumNameSpace(ULONG Index, ULONG *Number) override;
    STDMETHODIMP UnWrapIDList(PCUITEMID_CHILD Item, LONG Count, IShellFolder **Folders, PIDLIST_ABSOLUTE *Locations,
                              PIDLIST_ABSOLUTE *Items, LONG *Found) override;
    STDMETHODIMP QueryNameSpace2(ULONG Number, QUERYNAMESPACEINFO *Info) override;
    STDMETHODIMP GetNameSpaceGroupID(PCUITEMID_CHILD Item, UINT *Group) override;
    STDMETHODIMP GetFlagsForChild(PCUITEMID_CHILD Item, REFGUID Id, DWORD *Flags) override;

    /* IShellFolder */
    STDMETHODIMP ParseDisplayName(HWND Owner, IBindCtx *Context, LPWSTR Name, ULONG *Eaten, PIDLIST_RELATIVE *Item, ULONG *Attributes) override;
    STDMETHODIMP EnumObjects(HWND Owner, SHCONTF Flags, IEnumIDList **Items) override;
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE Item, IBindCtx *Context, REFIID Interface, void **Object) override;
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE Item, IBindCtx *Context, REFIID Interface, void **Object) override;
    STDMETHODIMP CompareIDs(LPARAM Column, PCUIDLIST_RELATIVE First, PCUIDLIST_RELATIVE Second) override;
    STDMETHODIMP CreateViewObject(HWND Owner, REFIID Interface, void **Object) override;
    STDMETHODIMP GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes) override;
    STDMETHODIMP GetUIObjectOf(HWND Owner, UINT Count, PCUITEMID_CHILD_ARRAY Items, REFIID Interface, UINT *Reserved, void **Object) override;
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD Item, SHGDNF Kind, STRRET *Name) override;
    STDMETHODIMP SetNameOf(HWND Owner, PCUITEMID_CHILD Item, LPCWSTR Name, SHGDNF Kind, PITEMID_CHILD *NewItem) override;

    /* IShellFolder2 */
    STDMETHODIMP GetDefaultSearchGUID(GUID *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumSearches(IEnumExtraSearch **Searches) override { *Searches = NULL; return E_NOTIMPL; }
    STDMETHODIMP GetDefaultColumn(DWORD, ULONG *, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP GetDefaultColumnState(UINT Column, SHCOLSTATEF *State) override;
    STDMETHODIMP GetDetailsEx(PCUITEMID_CHILD Item, const SHCOLUMNID *Column, VARIANT *Value) override;
    STDMETHODIMP GetDetailsOf(PCUITEMID_CHILD Item, UINT Column, SHELLDETAILS *Details) override;
    STDMETHODIMP MapColumnToSCID(UINT Column, SHCOLUMNID *Id) override;

    /* IPersistFolder2 */
    STDMETHODIMP GetClassID(CLSID *Class) override;
    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE Location) override;
    STDMETHODIMP GetCurFolder(PIDLIST_ABSOLUTE *Location) override;

    /* IStorage */
    STDMETHODIMP CreateStream(LPCWSTR Name, DWORD Mode, DWORD, DWORD, IStream **Stream) override;
    STDMETHODIMP OpenStream(LPCWSTR Name, void *, DWORD Mode, DWORD, IStream **Stream) override;
    STDMETHODIMP CreateStorage(LPCWSTR Name, DWORD Mode, DWORD, DWORD, IStorage **Storage) override;
    STDMETHODIMP OpenStorage(LPCWSTR Name, IStorage *Priority, DWORD Mode, SNB Excluded, DWORD, IStorage **Storage) override;
    STDMETHODIMP CopyTo(DWORD, const IID *, SNB, IStorage *) override { return E_NOTIMPL; }
    STDMETHODIMP MoveElementTo(LPCWSTR Name, IStorage *Target, LPCWSTR NewName, DWORD Flags) override;
    STDMETHODIMP Commit(DWORD) override { return S_OK; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP EnumElements(DWORD, void *, DWORD, IEnumSTATSTG **Elements) override;
    STDMETHODIMP DestroyElement(LPCWSTR Name) override;
    STDMETHODIMP RenameElement(LPCWSTR Name, LPCWSTR NewName) override;
    STDMETHODIMP SetElementTimes(LPCWSTR, const FILETIME *, const FILETIME *, const FILETIME *) override { return E_NOTIMPL; }
    STDMETHODIMP SetClass(REFCLSID) override { return E_NOTIMPL; }
    STDMETHODIMP SetStateBits(DWORD, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) override { return E_NOINTERFACE; }

    /* IFolderType */
    STDMETHODIMP GetFolderType(FOLDERTYPEID *Type) override;

    /* IShellService */
    STDMETHODIMP SetOwner(IUnknown *Owner) override;

    /* IObjectWithBackReferences */
    STDMETHODIMP RemoveBackReferences() override;

    INT GetSourceCount() const { return m_Sources.GetSize(); }
    const MERGED_SOURCE *GetSource(INT Index) { return m_Sources[Index]; }

private:
    MERGED_SOURCE *FindSource(MERGED_ROLE Role) const;
    PCUITEMID_CHILD FindAnswer(PCUIDLIST_RELATIVE List, MERGED_ROLE Role, MERGED_SOURCE **Source) const;
    HRESULT GetDetailsSource(PCUITEMID_CHILD *Item, IShellFolder2 **Folder);
    HRESULT BindSource(INT Index, const MERGED_ITEM *Item, PCWSTR Name, IBindCtx *Context, IShellFolder **Folder);
    HRESULT BindMerged(PCUIDLIST_RELATIVE Item, IBindCtx *Context, REFIID Interface, void **Object);
    HRESULT GetNewStorage(IStorage **Storage);
    template <typename ACTION> HRESULT DoWithElement(ACTION Action);

    /* Their number is their place here */
    CSimpleArray<MERGED_SOURCE *> m_Sources;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> m_Location;
    CComPtr<IUnknown> m_Owner;
};
