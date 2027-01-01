/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and write the file format of a shell link, as [MS-SHLLINK] describes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* The flags that say which parts follow the header. They are worked out again whenever a link is written */
#define LINK_PART_FLAGS (SLDF_HAS_ID_LIST | SLDF_HAS_LINK_INFO | SLDF_HAS_NAME | SLDF_HAS_RELPATH | \
                         SLDF_HAS_WORKINGDIR | SLDF_HAS_ARGS | SLDF_HAS_ICONLOCATION)
#define LINK_KEPT_FLAGS (0x0ffff7ff & ~LINK_PART_FLAGS)

/* A volume label at this offset is a UTF-16 one, the offset of which follows */
#define WIDE_LABEL_MARK sizeof(SHELL_LINK_INFO_VOLUME_IDW)

HRESULT LinkReadExact(IStream *Stream, void *Buffer, ULONG Size)
{
    ULONG Read = 0;
    HRESULT hr = Stream->Read(Buffer, Size, &Read);

    if (FAILED(hr))
        return hr;
    return Read == Size ? S_OK : E_FAIL;
}

/* A string is a 16-bit count and that many characters. Without a limit all of them are kept */
HRESULT LinkReadString(IStream *Stream, BOOL Unicode, UINT Limit, PWSTR *String)
{
    const ULONG CharacterSize = Unicode ? sizeof(WCHAR) : sizeof(CHAR);
    CComHeapPtr<BYTE> Text;
    BYTE Skipped[256];
    USHORT Count = 0;
    ULONG Kept, Rest, Read;
    HRESULT hr;

    *String = NULL;
    hr = Stream->Read(&Count, sizeof(Count), NULL);
    if (FAILED(hr))
        return hr;

    Kept = (Limit && Count > Limit) ? Limit : Count;
    if (!Text.AllocateBytes((Kept + 1) * sizeof(WCHAR)))
        return E_OUTOFMEMORY;
    ZeroMemory(Text, (Kept + 1) * sizeof(WCHAR));
    hr = Stream->Read(Text, Kept * CharacterSize, NULL);
    if (FAILED(hr))
        return hr;

    /* The next part starts behind the whole string */
    for (Rest = (Count - Kept) * CharacterSize; Rest; Rest -= Read)
    {
        Read = 0;
        hr = Stream->Read(Skipped, min(Rest, (ULONG)sizeof(Skipped)), &Read);
        if (FAILED(hr))
            return hr;
        if (!Read)
            break;
    }

    if (!Unicode)
        return SHStrDupA((PCSTR)(BYTE *)Text, String);
    *String = (PWSTR)Text.Detach();
    return S_OK;
}

/* Of a length that does not fit into the count only the low 16 bits remain, and as many characters */
HRESULT LinkWriteString(IStream *Stream, PCWSTR String)
{
    const USHORT Count = (USHORT)wcslen(String);
    HRESULT hr;

    hr = Stream->Write(&Count, sizeof(Count), NULL);
    if (FAILED(hr))
        return hr;
    return Stream->Write(String, Count * sizeof(WCHAR), NULL);
}

/* Finds a part that starts with its own size. One that claims more than there is ends with what holds it */
static const BYTE *FindPart(const BYTE *Data, ULONG Size, ULONG Offset, ULONG Minimum, ULONG *PartSize)
{
    DWORD Claimed;

    if (!Offset || Offset >= Size || Size - Offset < Minimum)
        return NULL;
    CopyMemory(&Claimed, Data + Offset, sizeof(Claimed));
    if (Claimed < Minimum)
        return NULL;
    *PartSize = min(Claimed, Size - Offset);
    return Data + Offset;
}

/* Copies the string at an offset, at most up to the end of the part it is in */
static HRESULT CopyPartString(const BYTE *Data, ULONG Size, ULONG Offset, BOOL Unicode, CComHeapPtr<WCHAR> &String)
{
    const ULONG CharacterSize = Unicode ? sizeof(WCHAR) : sizeof(CHAR);
    CComHeapPtr<BYTE> Text;
    ULONG Length;

    String.Free();
    if (!Offset || Offset >= Size)
        return S_FALSE;
    Length = (Size - Offset) / CharacterSize * CharacterSize;
    if (!Text.AllocateBytes(Length + sizeof(WCHAR)))
        return E_OUTOFMEMORY;
    ZeroMemory(Text, Length + sizeof(WCHAR));
    CopyMemory(Text, Data + Offset, Length);
    if (Unicode)
        return SHStrDupW((PCWSTR)(BYTE *)Text, &String);
    return SHStrDupA((PCSTR)(BYTE *)Text, &String);
}

/* The UTF-16 string is the exact one, a link need not have it */
static HRESULT CopyPartText(const BYTE *Data, ULONG Size, ULONG AnsiOffset, ULONG WideOffset, CComHeapPtr<WCHAR> &String)
{
    HRESULT hr = CopyPartString(Data, Size, WideOffset, TRUE, String);

    if (hr == S_FALSE)
        hr = CopyPartString(Data, Size, AnsiOffset, FALSE, String);
    return hr;
}

static HRESULT JoinLocation(PCWSTR Base, PCWSTR Suffix, CComHeapPtr<WCHAR> &Path)
{
    const SIZE_T BaseLength = wcslen(Base);
    const BOOL Separate = Suffix && *Suffix && *Suffix != L'\\' && BaseLength && Base[BaseLength - 1] != L'\\';
    const SIZE_T Count = BaseLength + (Suffix ? wcslen(Suffix) : 0) + Separate + 1;

    if (!Path.Allocate(Count))
        return E_OUTOFMEMORY;
    return StringCchPrintfW(Path, Count, L"%s%s%s", Base, Separate ? L"\\" : L"", Suffix ? Suffix : L"");
}

static HRESULT ParseLocation(const BYTE *Data, ULONG Size, LINK_LOCATION *Location)
{
    SHELL_LINK_INFOW Info = {};
    CComHeapPtr<WCHAR> Base, Suffix, Label;
    const BYTE *Part;
    ULONG PartSize;
    HRESULT hr;

    if (Size < sizeof(SHELL_LINK_INFOA))
        return S_FALSE;
    CopyMemory(&Info, Data, sizeof(SHELL_LINK_INFOA));
    if (Info.cbHeaderSize < sizeof(SHELL_LINK_INFOA) || Info.cbHeaderSize > Size)
        return S_FALSE;
    if (Info.cbHeaderSize >= sizeof(SHELL_LINK_INFOW))
        CopyMemory(&Info, Data, sizeof(SHELL_LINK_INFOW));

    hr = CopyPartText(Data, Size, Info.cbCommonPathSuffixOffset, Info.cbCommonPathSuffixUnicodeOffset, Suffix);
    if (FAILED(hr))
        return hr;

    if (Info.dwFlags & SLI_VALID_LOCAL)
    {
        Part = FindPart(Data, Size, Info.cbVolumeIDOffset, sizeof(SHELL_LINK_INFO_VOLUME_IDA), &PartSize);
        if (Part)
        {
            SHELL_LINK_INFO_VOLUME_IDW Volume = {};

            CopyMemory(&Volume, Part, min(PartSize, (ULONG)sizeof(Volume)));
            Location->DriveType = Volume.dwDriveType;
            Location->SerialNumber = Volume.nDriveSerialNumber;
            if (Volume.cbVolumeLabelOffset == WIDE_LABEL_MARK)
                hr = CopyPartString(Part, PartSize, Volume.cbVolumeLabelUnicodeOffset, TRUE, Label);
            else
                hr = CopyPartString(Part, PartSize, Volume.cbVolumeLabelOffset, FALSE, Label);
            if (FAILED(hr))
                return hr;
            if (Label && FAILED(StringCchCopyW(Location->Label, _countof(Location->Label), Label)))
                Location->Label[0] = UNICODE_NULL;
        }
        hr = CopyPartText(Data, Size, Info.cbLocalBasePathOffset, Info.cbLocalBasePathUnicodeOffset, Base);
    }
    else if (Info.dwFlags & SLI_VALID_NETWORK)
    {
        Part = FindPart(Data, Size, Info.cbCommonNetworkRelativeLinkOffset, sizeof(SHELL_LINK_INFO_CNR_LINKA), &PartSize);
        if (Part)
        {
            SHELL_LINK_INFO_CNR_LINKW Network = {};

            CopyMemory(&Network, Part, min(PartSize, (ULONG)sizeof(Network)));
            if (Network.cbNetNameOffset <= sizeof(SHELL_LINK_INFO_CNR_LINKA))
                Network.cbNetNameUnicodeOffset = 0;
            hr = CopyPartText(Part, PartSize, Network.cbNetNameOffset, Network.cbNetNameUnicodeOffset, Base);
        }
    }
    if (FAILED(hr) || !Base || !*Base)
        return hr;
    return JoinLocation(Base, Suffix, Location->Path);
}

HRESULT LinkReadLocation(IStream *Stream, LINK_LOCATION *Location)
{
    CComHeapPtr<BYTE> Data;
    LARGE_INTEGER Nowhere = {};
    ULARGE_INTEGER Position;
    STATSTG Stat;
    DWORD Size;
    HRESULT hr;

    Location->Clear();
    hr = LinkReadExact(Stream, &Size, sizeof(Size));
    if (FAILED(hr))
        return hr;
    /* A size that does not even hold itself stands for no information */
    if (Size <= sizeof(Size))
        return S_OK;
    if (SUCCEEDED(Stream->Stat(&Stat, STATFLAG_NONAME)) && SUCCEEDED(Stream->Seek(Nowhere, STREAM_SEEK_CUR, &Position)) &&
        (Position.QuadPart > Stat.cbSize.QuadPart || Size - sizeof(Size) > Stat.cbSize.QuadPart - Position.QuadPart))
    {
        return E_FAIL;
    }

    if (!Data.AllocateBytes(Size))
        return E_OUTOFMEMORY;
    CopyMemory(Data, &Size, sizeof(Size));
    hr = LinkReadExact(Stream, Data + sizeof(Size), Size - sizeof(Size));
    if (FAILED(hr))
        return hr;

    hr = ParseLocation(Data, Size, Location);
    return FAILED(hr) ? hr : S_OK;
}

/* Whether the code page has every character of a string */
static BOOL IsAnsiString(PCWSTR String)
{
    BOOL Replaced = FALSE;

    return WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, String, -1, NULL, 0, NULL, &Replaced) && !Replaced;
}

static ULONG AnsiSize(PCWSTR String)
{
    const int Size = WideCharToMultiByte(CP_ACP, 0, String, -1, NULL, 0, NULL, NULL);

    return Size > 0 ? Size : 1;
}

/* Appends a string to a part and returns where it is. A UTF-16 one starts on an even place */
static ULONG AppendText(BYTE *Data, ULONG *Used, PCWSTR String, BOOL Unicode)
{
    const ULONG Offset = *Used + (Unicode ? *Used % sizeof(WCHAR) : 0);
    const ULONG Size = Unicode ? (ULONG)(wcslen(String) + 1) * sizeof(WCHAR) : AnsiSize(String);

    if (Unicode)
        CopyMemory(Data + Offset, String, Size);
    else
        WideCharToMultiByte(CP_ACP, 0, String, -1, (PSTR)Data + Offset, Size, NULL, NULL);
    *Used = Offset + Size;
    return Offset;
}

HRESULT LinkWriteLocation(IStream *Stream, const LINK_LOCATION *Location)
{
    const PCWSTR Path = Location->Path;
    const BOOL Network = PathIsUNCW(Path);
    const BOOL WidePath = !IsAnsiString(Path), WideLabel = !IsAnsiString(Location->Label);
    const BOOL Wide = WidePath || (!Network && WideLabel);
    CComHeapPtr<WCHAR> Share;
    CComHeapPtr<BYTE> Data;
    SHELL_LINK_INFOW Info = {};
    PCWSTR Suffix = L"";
    ULONG Used, Longest;
    HRESULT hr;

    Info.cbHeaderSize = Wide ? sizeof(SHELL_LINK_INFOW) : sizeof(SHELL_LINK_INFOA);
    /* Each string is there twice at most, in UTF-16 or in up to three bytes for a character */
    Longest = (ULONG)(wcslen(Path) + 2 + wcslen(Location->Label) + 1) * 5;
    Longest += sizeof(Info) + sizeof(SHELL_LINK_INFO_VOLUME_IDW) + sizeof(SHELL_LINK_INFO_CNR_LINKW) + 4 * sizeof(WCHAR);
    if (!Data.AllocateBytes(Longest))
        return E_OUTOFMEMORY;
    ZeroMemory(Data, Longest);
    Used = Info.cbHeaderSize;

    if (Network)
    {
        SHELL_LINK_INFO_CNR_LINKW Link = {};
        BYTE *Part = Data + Used;
        ULONG PartSize = WidePath ? sizeof(SHELL_LINK_INFO_CNR_LINKW) : sizeof(SHELL_LINK_INFO_CNR_LINKA);

        hr = SHStrDupW(Path, &Share);
        if (FAILED(hr))
            return hr;
        Suffix = PathSkipRootW(Path);
        if (!Suffix)
            Suffix = L"";
        Share[wcslen(Path) - wcslen(Suffix)] = UNICODE_NULL;
        PathRemoveBackslashW(Share);

        Info.dwFlags = SLI_VALID_NETWORK;
        Info.cbCommonNetworkRelativeLinkOffset = Used;
        Link.cbNetNameOffset = AppendText(Part, &PartSize, Share, FALSE);
        if (WidePath)
            Link.cbNetNameUnicodeOffset = AppendText(Part, &PartSize, Share, TRUE);
        Link.cbSize = PartSize;
        CopyMemory(Part, &Link, WidePath ? sizeof(SHELL_LINK_INFO_CNR_LINKW) : sizeof(SHELL_LINK_INFO_CNR_LINKA));
        Used += PartSize;
    }
    else
    {
        SHELL_LINK_INFO_VOLUME_IDW Volume = {};
        BYTE *Part = Data + Used;
        ULONG PartSize = WideLabel ? sizeof(SHELL_LINK_INFO_VOLUME_IDW) : sizeof(SHELL_LINK_INFO_VOLUME_IDA);
        const ULONG HeaderSize = PartSize;

        Info.dwFlags = SLI_VALID_LOCAL;
        Info.cbVolumeIDOffset = Used;
        Volume.dwDriveType = Location->DriveType;
        Volume.nDriveSerialNumber = Location->SerialNumber;
        Volume.cbVolumeLabelOffset = WideLabel ? WIDE_LABEL_MARK : HeaderSize;
        Volume.cbVolumeLabelUnicodeOffset = AppendText(Part, &PartSize, Location->Label, WideLabel);
        Volume.cbSize = PartSize;
        CopyMemory(Part, &Volume, HeaderSize);
        Used += PartSize;
        Info.cbLocalBasePathOffset = AppendText(Data, &Used, Path, FALSE);
    }
    Info.cbCommonPathSuffixOffset = AppendText(Data, &Used, Suffix, FALSE);
    if (Wide)
    {
        if (!Network)
            Info.cbLocalBasePathUnicodeOffset = AppendText(Data, &Used, Path, TRUE);
        Info.cbCommonPathSuffixUnicodeOffset = AppendText(Data, &Used, Suffix, TRUE);
    }
    Info.cbSize = Used;
    CopyMemory(Data, &Info, Info.cbHeaderSize);
    return Stream->Write(Data, Used, NULL);
}

/* Moves a target below a special folder to where that folder is now */
void CShellLink::RebaseSpecialFolder()
{
    const EXP_SPECIAL_FOLDER *Block = (const EXP_SPECIAL_FOLDER *)SHFindDataBlock(m_Blocks, EXP_SPECIAL_FOLDER_SIG);
    CComHeapPtr<ITEMIDLIST> Folder;
    PCUIDLIST_RELATIVE Child = m_Target;
    PIDLIST_ABSOLUTE Moved;

    /* TODO: EXP_KNOWN_FOLDER_SIG is not applied, and neither block is written for a new target */
    if (!m_Target || !Block || Block->cbSize < sizeof(*Block))
        return;
    while (!ILIsEmpty(Child) && (ULONG_PTR)Child - (ULONG_PTR)(PCUIDLIST_RELATIVE)m_Target < Block->cbOffset)
        Child = ILGetNext(Child);
    if ((ULONG_PTR)Child - (ULONG_PTR)(PCUIDLIST_RELATIVE)m_Target != Block->cbOffset)
        return;

    Folder.Attach(SHCloneSpecialIDList(NULL, Block->idSpecialFolder, FALSE));
    if (!Folder)
        return;
    Moved = ILCombine(Folder, Child);
    if (!Moved)
        return;
    if (ILIsEqual(Moved, m_Target))
    {
        ILFree(Moved);
        return;
    }
    m_Target.Free();
    m_Target.Attach(Moved);
    /* The offset belongs to the list that was read */
    SHRemoveDataBlock(&m_Blocks, EXP_SPECIAL_FOLDER_SIG);
    SHRemoveDataBlock(&m_Blocks, EXP_KNOWN_FOLDER_SIG);
}

HRESULT CShellLink::ReadContents(IStream *Stream)
{
    struct
    {
        DWORD Part;
        UINT Limit;
        PWSTR *Field;
    } const Strings[] =
    {
        { SLDF_HAS_NAME, LINK_STRING_LIMIT, &m_Description },
        { SLDF_HAS_RELPATH, LINK_STRING_LIMIT, &m_RelativePath },
        { SLDF_HAS_WORKINGDIR, LINK_STRING_LIMIT, &m_WorkingDirectory },
        { SLDF_HAS_ARGS, 0, &m_Arguments },
        { SLDF_HAS_ICONLOCATION, LINK_STRING_LIMIT, &m_IconPath },
    };
    SHELL_LINK_HEADER Header;
    WCHAR Path[MAX_PATH];
    ULONG Read = 0;
    HRESULT hr;

    hr = Stream->Read(&Header, sizeof(Header.dwSize), &Read);
    if (FAILED(hr))
        return hr;
    /* A file without contents is an empty link, and the result is that of the stream */
    if (!Read)
        return hr;
    if (Read != sizeof(Header.dwSize) || Header.dwSize != sizeof(Header))
        return E_FAIL;
    hr = LinkReadExact(Stream, (BYTE *)&Header + sizeof(Header.dwSize), sizeof(Header) - sizeof(Header.dwSize));
    if (FAILED(hr))
        return hr;
    if (!IsEqualCLSID(Header.clsid, CLSID_ShellLink))
        return E_FAIL;
    m_Header = Header;
    if (Header.nShowCommand != SW_SHOWMAXIMIZED && Header.nShowCommand != SW_SHOWMINNOACTIVE)
        m_Header.nShowCommand = SW_SHOWNORMAL;

    if (Header.dwFlags & SLDF_HAS_ID_LIST)
    {
        hr = ILLoadFromStream(Stream, &m_Target);
        if (SUCCEEDED(hr) && RefuseOtherLink())
            hr = E_FAIL;
        if (FAILED(hr))
            return hr;
    }
    if (Header.dwFlags & SLDF_HAS_LINK_INFO)
    {
        hr = LinkReadLocation(Stream, &m_Location);
        if (FAILED(hr))
            return hr;
        if (Header.dwFlags & SLDF_FORCE_NO_LINKINFO)
            m_Location.Clear();
    }
    for (UINT i = 0; i < _countof(Strings); i++)
    {
        if (!(Header.dwFlags & Strings[i].Part))
            continue;
        hr = LinkReadString(Stream, Header.dwFlags & SLDF_UNICODE, Strings[i].Limit, Strings[i].Field);
        if (FAILED(hr))
            return hr;
    }
    hr = SHReadDataBlockList(Stream, &m_Blocks);
    if (FAILED(hr))
        return hr;

    if (!SHFindDataBlock(m_Blocks, EXP_DARWIN_ID_SIG))
        m_Header.dwFlags &= ~SLDF_HAS_DARWINID;
    /* TODO: a list in EXP_VISTA_ID_LIST_SIG is not used */
    if (m_Target)
        RebaseSpecialFolder();
    else if ((Header.dwFlags & SLDF_PREFER_ENVIRONMENT_PATH) && GetPathBlock(EXP_SZ_LINK_SIG, SLDF_HAS_EXP_SZ, TRUE, Path))
        SetMissingTarget(Path);
    else if (GetRelativeTarget(Path))
        SetTargetPath(Path);
    m_Dirty = FALSE;
    return S_OK;
}

HRESULT CShellLink::WriteContents(IStream *Stream)
{
    struct
    {
        DWORD Part;
        PCWSTR Text;
    } const Strings[] =
    {
        { SLDF_HAS_NAME, m_Description },
        { SLDF_HAS_RELPATH, m_RelativePath },
        { SLDF_HAS_WORKINGDIR, m_WorkingDirectory },
        { SLDF_HAS_ARGS, m_Arguments },
        { SLDF_HAS_ICONLOCATION, m_IconPath },
    };
    HRESULT hr;

    hr = StoreProperties();
    if (FAILED(hr))
        return hr;

    m_Header.dwSize = sizeof(m_Header);
    m_Header.clsid = CLSID_ShellLink;
    m_Header.wReserved1 = 0;
    m_Header.dwReserved2 = m_Header.dwReserved3 = 0;
    m_Header.dwFlags &= LINK_KEPT_FLAGS;
    m_Header.dwFlags |= SLDF_UNICODE;
    if (m_Target && !(m_Header.dwFlags & SLDF_PREFER_ENVIRONMENT_PATH))
        m_Header.dwFlags |= SLDF_HAS_ID_LIST;
    if (m_Location.Path && !(m_Header.dwFlags & SLDF_FORCE_NO_LINKINFO))
        m_Header.dwFlags |= SLDF_HAS_LINK_INFO;
    for (UINT i = 0; i < _countof(Strings); i++)
    {
        if (!StrIsNullOrEmpty(Strings[i].Text))
            m_Header.dwFlags |= Strings[i].Part;
    }

    hr = Stream->Write(&m_Header, sizeof(m_Header), NULL);
    if (SUCCEEDED(hr) && (m_Header.dwFlags & SLDF_HAS_ID_LIST))
        hr = ILSaveToStream(Stream, m_Target);
    if (SUCCEEDED(hr) && (m_Header.dwFlags & SLDF_HAS_LINK_INFO))
        hr = LinkWriteLocation(Stream, &m_Location);
    for (UINT i = 0; i < _countof(Strings) && SUCCEEDED(hr); i++)
    {
        if (m_Header.dwFlags & Strings[i].Part)
            hr = LinkWriteString(Stream, Strings[i].Text);
    }
    if (SUCCEEDED(hr))
        hr = SHWriteDataBlockList(Stream, m_Blocks);
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Load(IStream *Stream)
{
    HRESULT hr;

    if (!Stream)
        return STG_E_INVALIDPOINTER;
    Reset();
    hr = ReadContents(Stream);
    if (FAILED(hr))
        Reset();
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Save(IStream *Stream, BOOL ClearDirty)
{
    HRESULT hr;

    if (!Stream)
        return STG_E_INVALIDPOINTER;
    if (m_RelativeSource)
        UpdateRelativePath(m_RelativeSource);
    hr = WriteContents(Stream);
    if (SUCCEEDED(hr) && ClearDirty)
        m_Dirty = FALSE;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetSizeMax(ULARGE_INTEGER *Size)
{
    CComPtr<IStream> Stream;
    STATSTG Stat;
    HRESULT hr;

    if (!Size)
        return E_POINTER;
    Stream.Attach(SHCreateMemStream(NULL, 0));
    if (!Stream)
        return E_OUTOFMEMORY;
    if (m_RelativeSource)
        UpdateRelativePath(m_RelativeSource);
    hr = WriteContents(Stream);
    if (FAILED(hr))
        return hr;
    hr = Stream->Stat(&Stat, STATFLAG_NONAME);
    if (SUCCEEDED(hr))
        *Size = Stat.cbSize;
    return hr;
}
