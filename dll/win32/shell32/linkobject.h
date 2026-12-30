/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shell link object and the parts of its file format
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* A link keeps no path that is longer than this, only its arguments may be */
#define LINK_STRING_LIMIT MAX_PATH

/* What a link tells about the place of its target besides the item list */
struct LINK_LOCATION
{
    CComHeapPtr<WCHAR> Path;
    DWORD DriveType;
    DWORD SerialNumber;
    WCHAR Label[MAX_PATH + 1];

    LINK_LOCATION() { Clear(); }
    void Clear()
    {
        Path.Free();
        DriveType = SerialNumber = 0;
        Label[0] = UNICODE_NULL;
    }
};

HRESULT LinkReadExact(IStream *Stream, void *Buffer, ULONG Size);
HRESULT LinkReadString(IStream *Stream, BOOL Unicode, UINT Limit, PWSTR *String);
HRESULT LinkWriteString(IStream *Stream, PCWSTR String);
HRESULT LinkReadLocation(IStream *Stream, LINK_LOCATION *Location);
HRESULT LinkWriteLocation(IStream *Stream, const LINK_LOCATION *Location);

class CShellLink :
    public CComCoClass<CShellLink, &CLSID_ShellLink>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellLinkA,
    public IShellLinkW,
    public IPersistStream,
    public IPersistFile,
    public IShellExtInit,
    public IContextMenu3,
    public IDropTarget,
    public IQueryInfo,
    public IShellLinkDataList,
    public IExtractIconA,
    public IExtractIconW,
    public IExtractImage2,
    public IPersistPropertyBag,
    public IServiceProvider,
    public IObjectWithSite,
    public ICustomizeInfoTip,
    public IMarshal,
    public IPropertyStore,
    public ISLTracker
{
    enum
    {
        CommandOpen,
        CommandOpenFileLocation,
        CommandRunAs,
        CommandCount
    };

    SHELL_LINK_HEADER m_Header;
    CComHeapPtr<ITEMIDLIST> m_Target;
    LINK_LOCATION m_Location;
    CComHeapPtr<WCHAR> m_Description;
    CComHeapPtr<WCHAR> m_RelativePath;
    CComHeapPtr<WCHAR> m_WorkingDirectory;
    CComHeapPtr<WCHAR> m_Arguments;
    CComHeapPtr<WCHAR> m_IconPath;
    LPDBLIST m_Blocks;
    DWORD m_Mode;
    BOOL m_Dirty;
    BOOL m_IconExpanded;

    /* Where the link itself is, and the file its relative path starts from when that is another one */
    CComHeapPtr<WCHAR> m_FileName;
    CComHeapPtr<WCHAR> m_RelativeSource;

    CComPtr<IPropertyStore> m_Properties;
    CComHeapPtr<BYTE> m_HiddenStorages;
    ULONG m_HiddenSize;
    BOOL m_PropertiesChanged;

    /* The icon is chosen once, a later change of the link does not move it */
    CComPtr<IExtractIconW> m_TargetIcon;
    CComHeapPtr<WCHAR> m_ChosenIconPath;
    INT m_ChosenIconIndex;
    BOOL m_IconChosen;

    CComPtr<IUnknown> m_Site;
    CComPtr<IDropTarget> m_DropTarget;
    CComPtr<IExtractImage> m_TargetImage;
    CComHeapPtr<WCHAR> m_TipPrefix;

    void Reset();
    HRESULT ReadContents(IStream *Stream);
    HRESULT WriteContents(IStream *Stream);
    HRESULT WriteFileContents(PCWSTR Name);
    HRESULT CopyOtherLink(PCWSTR Other, CComHeapPtr<WCHAR> &Name);
    void RebaseSpecialFolder();
    HRESULT SetField(CComHeapPtr<WCHAR> &Field, PCSTR Value);
    HRESULT SetField(CComHeapPtr<WCHAR> &Field, PCWSTR Value);

    HRESULT SetTarget(PIDLIST_ABSOLUTE List);
    HRESULT SetTargetPath(PCWSTR Path);
    HRESULT SetMissingTarget(PCWSTR Name);
    void ResetTargetObjects();
    void UpdateLocation();
    void UpdateRelativePath(PCWSTR Source);
    BOOL GetTargetPath(PWSTR Path);
    BOOL GetRelativeTarget(PWSTR Path);
    BOOL RefuseOtherLink();
    HRESULT SetFoundTarget(PCWSTR Path);
    BOOL GetOtherLink(PWSTR Path);
    HRESULT SetInstallerTarget(PCWSTR Path);
    HRESULT ResolveInstallerTarget();
    HRESULT ResolveTarget(PWSTR Path);

    HRESULT SetPathBlock(DWORD Signature, DWORD Flag, PCWSTR Path);
    BOOL GetPathBlock(DWORD Signature, DWORD Flag, BOOL Expand, PWSTR Path);
    HRESULT LoadProperties();
    HRESULT StoreProperties();
    HRESULT ChooseIcon();

    HRESULT Open(LPCMINVOKECOMMANDINFO Info, PCWSTR Verb);
    HRESULT OpenFileLocation();

public:
    CShellLink();
    ~CShellLink();

    /* IPersist, IPersistFile and IPersistStream */
    STDMETHOD(GetClassID)(CLSID *ClassId) override;
    STDMETHOD(IsDirty)() override;
    STDMETHOD(Load)(LPCOLESTR FileName, DWORD Mode) override;
    STDMETHOD(Save)(LPCOLESTR FileName, BOOL Remember) override;
    STDMETHOD(SaveCompleted)(LPCOLESTR FileName) override;
    STDMETHOD(GetCurFile)(LPOLESTR *FileName) override;
    STDMETHOD(Load)(IStream *Stream) override;
    STDMETHOD(Save)(IStream *Stream, BOOL ClearDirty) override;
    STDMETHOD(GetSizeMax)(ULARGE_INTEGER *Size) override;

    /* IShellLinkA and IShellLinkW */
    STDMETHOD(GetPath)(LPSTR Path, INT Count, WIN32_FIND_DATAA *FindData, DWORD Flags) override;
    STDMETHOD(GetPath)(LPWSTR Path, INT Count, WIN32_FIND_DATAW *FindData, DWORD Flags) override;
    STDMETHOD(SetPath)(LPCSTR Path) override;
    STDMETHOD(SetPath)(LPCWSTR Path) override;
    STDMETHOD(GetIDList)(PIDLIST_ABSOLUTE *List) override;
    STDMETHOD(SetIDList)(PCIDLIST_ABSOLUTE List) override;
    STDMETHOD(GetDescription)(LPSTR Buffer, INT Count) override;
    STDMETHOD(GetDescription)(LPWSTR Buffer, INT Count) override;
    STDMETHOD(SetDescription)(LPCSTR Description) override;
    STDMETHOD(SetDescription)(LPCWSTR Description) override;
    STDMETHOD(GetWorkingDirectory)(LPSTR Buffer, INT Count) override;
    STDMETHOD(GetWorkingDirectory)(LPWSTR Buffer, INT Count) override;
    STDMETHOD(SetWorkingDirectory)(LPCSTR Directory) override;
    STDMETHOD(SetWorkingDirectory)(LPCWSTR Directory) override;
    STDMETHOD(GetArguments)(LPSTR Buffer, INT Count) override;
    STDMETHOD(GetArguments)(LPWSTR Buffer, INT Count) override;
    STDMETHOD(SetArguments)(LPCSTR Arguments) override;
    STDMETHOD(SetArguments)(LPCWSTR Arguments) override;
    STDMETHOD(GetHotkey)(WORD *Hotkey) override;
    STDMETHOD(SetHotkey)(WORD Hotkey) override;
    STDMETHOD(GetShowCmd)(INT *ShowCommand) override;
    STDMETHOD(SetShowCmd)(INT ShowCommand) override;
    STDMETHOD(GetIconLocation)(LPSTR Path, INT Count, INT *Index) override;
    STDMETHOD(GetIconLocation)(LPWSTR Path, INT Count, INT *Index) override;
    STDMETHOD(SetIconLocation)(LPCSTR Path, INT Index) override;
    STDMETHOD(SetIconLocation)(LPCWSTR Path, INT Index) override;
    STDMETHOD(SetRelativePath)(LPCSTR Path, DWORD Reserved) override;
    STDMETHOD(SetRelativePath)(LPCWSTR Path, DWORD Reserved) override;
    STDMETHOD(Resolve)(HWND Window, DWORD Flags) override;

    /* IShellLinkDataList */
    STDMETHOD(AddDataBlock)(void *Block) override;
    STDMETHOD(CopyDataBlock)(DWORD Signature, void **Block) override;
    STDMETHOD(RemoveDataBlock)(DWORD Signature) override;
    STDMETHOD(GetFlags)(DWORD *Flags) override;
    STDMETHOD(SetFlags)(DWORD Flags) override;

    /* IExtractIconA and IExtractIconW */
    STDMETHOD(GetIconLocation)(UINT Flags, PSTR File, UINT Count, int *Index, UINT *Result) override;
    STDMETHOD(GetIconLocation)(UINT Flags, PWSTR File, UINT Count, int *Index, UINT *Result) override;
    STDMETHOD(Extract)(PCSTR File, UINT Index, HICON *Large, HICON *Small, UINT Sizes) override;
    STDMETHOD(Extract)(PCWSTR File, UINT Index, HICON *Large, HICON *Small, UINT Sizes) override;

    /* IExtractImage2 */
    STDMETHOD(GetLocation)(LPWSTR Path, DWORD Count, DWORD *Priority, const SIZE *Size, DWORD ColorDepth, DWORD *Flags) override;
    STDMETHOD(Extract)(HBITMAP *Bitmap) override;
    STDMETHOD(GetDateStamp)(FILETIME *DateStamp) override;

    /* IShellExtInit */
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE Folder, IDataObject *Object, HKEY ProgId) override;

    /* IContextMenu3 */
    STDMETHOD(QueryContextMenu)(HMENU Menu, UINT Position, UINT First, UINT Last, UINT Flags) override;
    STDMETHOD(InvokeCommand)(LPCMINVOKECOMMANDINFO Info) override;
    STDMETHOD(GetCommandString)(UINT_PTR Command, UINT Type, UINT *Reserved, LPSTR Name, UINT Count) override;
    STDMETHOD(HandleMenuMsg)(UINT Message, WPARAM wParam, LPARAM lParam) override;
    STDMETHOD(HandleMenuMsg2)(UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result) override;

    /* IQueryInfo and ICustomizeInfoTip */
    STDMETHOD(GetInfoTip)(DWORD Flags, WCHAR **Tip) override;
    STDMETHOD(GetInfoFlags)(DWORD *Flags) override;
    STDMETHOD(SetPrefixText)(LPCWSTR Prefix) override;
    STDMETHOD(SetExtraProperties)(const PROPERTYKEY *Keys, UINT Count) override;

    /* IPersistPropertyBag */
    STDMETHOD(InitNew)() override;
    STDMETHOD(Load)(IPropertyBag *Bag, IErrorLog *ErrorLog) override;
    STDMETHOD(Save)(IPropertyBag *Bag, BOOL ClearDirty, BOOL SaveAll) override;

    /* IServiceProvider and IObjectWithSite */
    STDMETHOD(QueryService)(REFGUID Service, REFIID Interface, void **Object) override;
    STDMETHOD(SetSite)(IUnknown *Site) override;
    STDMETHOD(GetSite)(REFIID Interface, void **Site) override;

    /* IMarshal */
    STDMETHOD(GetUnmarshalClass)(REFIID Interface, void *Object, DWORD Context, void *Reserved, DWORD Flags, CLSID *ClassId) override;
    STDMETHOD(GetMarshalSizeMax)(REFIID Interface, void *Object, DWORD Context, void *Reserved, DWORD Flags, DWORD *Size) override;
    STDMETHOD(MarshalInterface)(IStream *Stream, REFIID Interface, void *Object, DWORD Context, void *Reserved, DWORD Flags) override;
    STDMETHOD(UnmarshalInterface)(IStream *Stream, REFIID Interface, void **Object) override;
    STDMETHOD(ReleaseMarshalData)(IStream *Stream) override;
    STDMETHOD(DisconnectObject)(DWORD Reserved) override;

    /* IPropertyStore */
    STDMETHOD(GetCount)(DWORD *Count) override;
    STDMETHOD(GetAt)(DWORD Index, PROPERTYKEY *Key) override;
    STDMETHOD(GetValue)(REFPROPERTYKEY Key, PROPVARIANT *Value) override;
    STDMETHOD(SetValue)(REFPROPERTYKEY Key, REFPROPVARIANT Value) override;
    STDMETHOD(Commit)() override;

    /* ISLTracker */
    STDMETHOD(Resolve)(HWND Window, ULONG Flags, ULONG Restrictions) override;
    STDMETHOD(GetIDs)(DOMAIN_RELATIVE_OBJECTID *Current, DOMAIN_RELATIVE_OBJECTID *Birth, MACHINE_ID *Machine) override;
    STDMETHOD(CancelSearch)() override;

    /* IDropTarget */
    STDMETHOD(DragEnter)(IDataObject *Object, DWORD KeyState, POINTL Point, DWORD *Effect) override;
    STDMETHOD(DragOver)(DWORD KeyState, POINTL Point, DWORD *Effect) override;
    STDMETHOD(DragLeave)() override;
    STDMETHOD(Drop)(IDataObject *Object, DWORD KeyState, POINTL Point, DWORD *Effect) override;

DECLARE_REGISTRY_RESOURCEID(IDR_SHELLLINK)
DECLARE_NOT_AGGREGATABLE(CShellLink)

DECLARE_PROTECT_FINAL_CONSTRUCT()

BEGIN_COM_MAP(CShellLink)
    COM_INTERFACE_ENTRY_IID(IID_IShellLinkA, IShellLinkA)
    COM_INTERFACE_ENTRY_IID(IID_IShellLinkW, IShellLinkW)
    COM_INTERFACE_ENTRY2_IID(IID_IPersist, IPersist, IPersistFile)
    COM_INTERFACE_ENTRY_IID(IID_IPersistFile, IPersistFile)
    COM_INTERFACE_ENTRY_IID(IID_IPersistStream, IPersistStream)
    COM_INTERFACE_ENTRY_IID(IID_IPersistPropertyBag, IPersistPropertyBag)
    COM_INTERFACE_ENTRY_IID(IID_IShellLinkDataList, IShellLinkDataList)
    COM_INTERFACE_ENTRY_IID(IID_IPropertyStore, IPropertyStore)
    COM_INTERFACE_ENTRY_IID(IID_ISLTracker, ISLTracker)
    COM_INTERFACE_ENTRY_IID(IID_IShellExtInit, IShellExtInit)
    COM_INTERFACE_ENTRY_IID(IID_IContextMenu3, IContextMenu3)
    COM_INTERFACE_ENTRY_IID(IID_IContextMenu2, IContextMenu2)
    COM_INTERFACE_ENTRY_IID(IID_IContextMenu, IContextMenu)
    COM_INTERFACE_ENTRY_IID(IID_IDropTarget, IDropTarget)
    COM_INTERFACE_ENTRY_IID(IID_IQueryInfo, IQueryInfo)
    COM_INTERFACE_ENTRY_IID(IID_ICustomizeInfoTip, ICustomizeInfoTip)
    COM_INTERFACE_ENTRY_IID(IID_IExtractIconA, IExtractIconA)
    COM_INTERFACE_ENTRY_IID(IID_IExtractIconW, IExtractIconW)
    COM_INTERFACE_ENTRY_IID(IID_IExtractImage2, IExtractImage2)
    COM_INTERFACE_ENTRY_IID(IID_IExtractImage, IExtractImage)
    COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
    COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
    COM_INTERFACE_ENTRY_IID(IID_IMarshal, IMarshal)
END_COM_MAP()
};
