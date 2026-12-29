/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the package manifest parser takes from a manifest and which manifests it refuses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#define WIN32_LEAN_AND_MEAN
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define wcsicmp _wcsicmp
#define wcsnicmp _wcsnicmp
#include "dll/win32/xmllite/reader.c"
#include "base/services/appxsvc/manifest.c"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: %s (%#x)\n", Case, __LINE__, #e, (unsigned)Result); } } while (0)

typedef struct _TEXT_STREAM
{
    IStream Stream;
    const char *Text;
    size_t Length, Position;
} TEXT_STREAM;

/* A reader that has seen the end of the stream has no reason to ask this often */
#define MAX_READS_AT_END 64

static const char *Case = "";
static unsigned Checks, Failures;
static HRESULT Result = E_PENDING;
static unsigned ReadsAtEnd;
static jmp_buf Endless;
static APPX_MANIFEST Manifest;
static BOOL RefuseMemory;
static unsigned Allocations;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
const char *wine_dbg_sprintf(const char *Format, ...) { return ""; }
const char *wine_dbgstr_wn(const WCHAR *Text, int Length) { return ""; }

static HRESULT WINAPI Stream_QueryInterface(IStream *iface, REFIID riid, void **Out)
{
    *Out = NULL;
    if (!IsEqualGUID(riid, &IID_IStream) && !IsEqualGUID(riid, &IID_ISequentialStream) && !IsEqualGUID(riid, &IID_IUnknown))
        return E_NOINTERFACE;
    *Out = iface;
    return S_OK;
}

static ULONG WINAPI Stream_AddRef(IStream *iface) { return 2; }
static ULONG WINAPI Stream_Release(IStream *iface) { return 1; }

static HRESULT WINAPI Stream_Read(IStream *iface, void *Buffer, ULONG Size, ULONG *Read)
{
    TEXT_STREAM *Stream = (TEXT_STREAM *)iface;
    size_t Length = min(Size, Stream->Length - Stream->Position);

    memcpy(Buffer, Stream->Text + Stream->Position, Length);
    Stream->Position += Length;
    if (!Length && ++ReadsAtEnd > MAX_READS_AT_END)
        longjmp(Endless, 1);
    if (Read)
        *Read = Length;
    return Length == Size ? S_OK : S_FALSE;
}

static IStreamVtbl StreamVtbl = { Stream_QueryInterface, Stream_AddRef, Stream_Release, Stream_Read };

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    Allocations++;
    return RefuseMemory ? NULL : calloc(1, Size);
}

VOID AppxIndexFree(PVOID Memory) { free(Memory); }

/* The one of the host has characters of 32 bits */
size_t wcscspn(const WCHAR *Text, const WCHAR *Set)
{
    size_t Length;

    for (Length = 0; Text[Length] && !wcschr(Set, Text[Length]); Length++)
        ;
    return Length;
}

int WINAPI lstrlenW(LPCWSTR Text) { return Text ? wcslen(Text) : 0; }

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCCH Source, int Length, LPWSTR Buffer, int Size)
{
    int i, Count = 0;

    if (Length < 0)
        Length = strlen(Source) + 1;
    for (i = 0; i < Length; Count++)
    {
        BYTE Lead = Source[i];
        unsigned Char = Lead, More = Lead < 0x80 ? 0 : Lead < 0xE0 ? 1 : 2;

        if (More)
            Char &= More == 1 ? 0x1F : 0x0F;
        for (i++; More; More--, i++)
            Char = (Char << 6) | (Source[i] & 0x3F);
        if (Size && Count < Size)
            Buffer[Count] = Char;
    }
    return Count;
}

static BOOL ParseBytes(const char *Text, size_t Length)
{
    TEXT_STREAM Stream = { { &StreamVtbl }, Text, Length, 0 };

    ReadsAtEnd = 0;
    if (SUCCEEDED(Result))
        AppxFreeManifest(&Manifest);
    Result = E_PENDING;
    memset(&Manifest, 0xCC, sizeof(Manifest));
    if (setjmp(Endless))
        return FALSE;
    Result = AppxParseManifest(&Stream.Stream, &Manifest);
    return TRUE;
}

static void Parse(const char *Name, const char *Text)
{
    Case = Name;
    CHECK(ParseBytes(Text, strlen(Text)));
}

#define PACKAGE "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\"" \
    " xmlns:uap=\"http://schemas.microsoft.com/appx/manifest/uap/windows10\">"
#define IDENTITY "<Identity Name=\"Test.App\" Publisher=\"CN=Test\" Version=\"1.2.3.4\" ProcessorArchitecture=\"x64\"/>"
#define NAMES "<DisplayName>App</DisplayName><PublisherDisplayName>Test</PublisherDisplayName>"
#define LOGO "<Logo>logo.png</Logo>"
#define PROPERTIES "<Properties>" NAMES LOGO "</Properties>"
#define FAMILY(name, min, max) "<TargetDeviceFamily Name=\"" name "\" MinVersion=\"" min "\" MaxVersionTested=\"" max "\"/>"
#define DESKTOP FAMILY("Windows.Desktop", "10.0.17763.0", "10.0.26100.0")
#define DEPENDENCIES "<Dependencies>" DESKTOP "</Dependencies>"
#define END "</Package>"

static void Refused(const char *Name, const char *Text, HRESULT Expected)
{
    Parse(Name, Text);
    CHECK(Result == Expected);
}

static void Unsupported(const char *Name, const char *Text, PCWSTR Feature)
{
    Parse(Name, Text);
    CHECK(Result == S_OK);
    CHECK(!wcscmp(Manifest.Unsupported, Feature));
}

/* The reader takes the stream in parts of 8188 bytes, so everything it looks for has to be found across their ends too */
static void TestLargeManifest(const char *Name, const char *Unit, WCHAR Char)
{
    static const char Head[] = PACKAGE IDENTITY "<Properties>" LOGO "<PublisherDisplayName>Test</PublisherDisplayName><DisplayName>";
    static char Text[16384];
    unsigned Shift, Length, Count, Index;

    Case = Name;
    for (Shift = 0; Shift < 24; Shift++)
    {
        Length = sprintf(Text, "%s<!--%*s-->", Head, 8040 - (int)sizeof(Head) + (int)Shift, "");
        for (Count = 0; Length < 8300; Count++)
            Length += sprintf(Text + Length, "%s", Unit);
        Length += sprintf(Text + Length, "</DisplayName></Properties>" DEPENDENCIES END);
        CHECK(ParseBytes(Text, Length));
        CHECK(Result == S_OK);
        CHECK(wcslen(Manifest.DisplayName) == Count);
        for (Index = 0; Index < Count && Manifest.DisplayName[Index] == Char; Index++)
            ;
        CHECK(Index == Count);
    }
}

static void TestVersions(void)
{
    static const struct { PCWSTR Text; BOOL Valid; ULONGLONG Version; } Versions[] =
    {
        { L"1.2.3.4", TRUE, 0x0001000200030004ULL },
        { L"0.0.0.0", TRUE, 0 },
        { L"65535.65535.65535.65535", TRUE, ~0ULL },
        { L"65536.0.0.0", FALSE }, { L"1.2.3", FALSE }, { L"1.2.3.4.5", FALSE }, { L"1.2.3.", FALSE }, { L"", FALSE },
        { L"01.0.0.0", FALSE }, { L"1.2.3.4 ", FALSE }, { L"-1.0.0.0", FALSE }, { L"100000.0.0.0", FALSE },
    };
    ULONGLONG Version;
    unsigned i;

    Case = "versions";
    for (i = 0; i < ARRAYSIZE(Versions); i++)
    {
        CHECK(AppxParseVersion(Versions[i].Text, &Version) == Versions[i].Valid);
        CHECK(!Versions[i].Valid || Version == Versions[i].Version);
    }
}

#define CAPABILITY(space, name) "<Capabilities><r:Capability xmlns:r=\"" space "\" Name=\"" name "\"/></Capabilities>"
#define RESTRICTED "http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
#define CAPABLE(list, capabilities) \
    PACKAGE IDENTITY PROPERTIES DEPENDENCIES "<Applications>" list "</Applications>" capabilities END
#define APPLICATIONS(list) CAPABLE(list, CAPABILITY(RESTRICTED, "runFullTrust"))
#define FULL_TRUST "EntryPoint=\"Windows.FullTrustApplication\""

static void TestProgram(const char *Path, HRESULT Expected)
{
    static char Text[2048];
    unsigned Index;

    sprintf(Text, APPLICATIONS("<Application Id=\"App\" Executable=\"%s\" " FULL_TRUST "/>"), Path);
    Parse(Path, Text);
    CHECK(Result == Expected);
    if (FAILED(Result))
    {
        CHECK(!Manifest.ApplicationCount && !Manifest.Applications);
        return;
    }
    CHECK(Manifest.ApplicationCount == 1 && wcslen(Manifest.Applications[0].Executable) == strlen(Path));
    for (Index = 0; Index < strlen(Path) && Manifest.Applications[0].Executable[Index] == Path[Index]; Index++)
        ;
    CHECK(!Path[Index]);
}

static void TestApplicationId(const char *Id, HRESULT Expected)
{
    static char Text[2048];

    sprintf(Text, APPLICATIONS("<Application Id=\"%s\" Executable=\"a.exe\" " FULL_TRUST "/>"), Id);
    Refused(Id, Text, Expected);
}

static void TestApplications(void)
{
    static const char *const Programs[] = { "a.exe", "A.EXE", "b\\a.exe", "b/c/a.exe", "a b.exe", "..a.exe", "b.c\\a.exe" };
    static const char *const NoPrograms[] =
    {
        "", ".exe", "a.dll", "a", "a.exe ", "..\\a.exe", "../a.exe", "b\\..\\a.exe", "b\\.. \\a.exe", ".\\a.exe", "\\a.exe",
        "/a.exe", "\\\\server\\share\\a.exe", "C:\\a.exe", "C:a.exe", "b\\\\a.exe", "b\\c/a.exe", "b.\\a.exe", "%TEMP%\\a.exe",
        "a.exe:b.exe", "a?.exe", "*.exe", "a|.exe", "a&lt;.exe", "a&quot;.exe",
    };
    static const char *const Ids[] = { "A", "App", "App1", "First.App2", "Com0", "Com10", "Lpt0", "Conin", "Config.A", "a234567890123456789012345678901234567890123456789012345678901234" };
    static const char *const NoIds[] =
    {
        "", "1App", "App-1", "App_1", "App.", ".App", "App..B", "App.1", "A\\B", "A!B", "A b",
        "a2345678901234567890123456789012345678901234567890123456789012345",
    };
    static const char *const ReservedIds[] =
    {
        "Con", "con", "CON", "Prn", "Aux", "Nul", "Com1", "Com9", "Lpt1", "Lpt9", "a.con", "con.a", "a.Con.b", "a.b.nul", "com1.a", "a.com1",
    };
    static char Text[16384];
    unsigned i, Length;

    for (i = 0; i < ARRAYSIZE(Programs); i++)
        TestProgram(Programs[i], S_OK);
    for (i = 0; i < ARRAYSIZE(NoPrograms); i++)
        TestProgram(NoPrograms[i], SCHEMA_E_VALUE);
    for (i = 0; i < ARRAYSIZE(Ids); i++)
        TestApplicationId(Ids[i], S_OK);
    for (i = 0; i < ARRAYSIZE(ReservedIds); i++)
        TestApplicationId(ReservedIds[i], APPX_E_INVALID_MANIFEST);
    for (i = 0; i < ARRAYSIZE(NoIds); i++)
        TestApplicationId(NoIds[i], SCHEMA_E_VALUE);

    Parse("two applications", APPLICATIONS("<Application Id=\"App\" Executable=\"a.exe\" " FULL_TRUST "/>"
                                           "<Application Id=\"Other\" Executable=\"b.exe\" EntryPoint=\"Other.App\"/>"));
    CHECK(Result == S_OK && Manifest.ApplicationCount == 2);
    if (Result == S_OK && Manifest.ApplicationCount == 2)
    {
        CHECK(!wcscmp(Manifest.Applications[0].Id, L"App") && !wcscmp(Manifest.Applications[1].Id, L"Other"));
        CHECK(!wcscmp(Manifest.Applications[0].EntryPoint, L"Windows.FullTrustApplication"));
        CHECK(!wcscmp(Manifest.Applications[1].EntryPoint, L"Other.App"));
        CHECK(!wcscmp(Manifest.Applications[1].Executable, L"b.exe"));
    }
    Refused("same id", APPLICATIONS("<Application Id=\"App\" Executable=\"a.exe\" " FULL_TRUST "/>"
                                    "<Application Id=\"App\" Executable=\"b.exe\" " FULL_TRUST "/>"), SCHEMA_E_DUPLICATE);
    Refused("no id", APPLICATIONS("<Application Executable=\"a.exe\" " FULL_TRUST "/>"), SCHEMA_E_MISSING_ATTRIBUTE);
    Refused("no program", APPLICATIONS("<Application Id=\"App\" " FULL_TRUST "/>"), APPX_E_INVALID_MANIFEST);
    Refused("no entry point", APPLICATIONS("<Application Id=\"App\" Executable=\"a.exe\"/>"), APPX_E_INVALID_MANIFEST);
    Refused("not an application", APPLICATIONS("<Program Id=\"App\"/>"), SCHEMA_E_UNEXPECTED_ELEMENT);
    Refused("no capability", CAPABLE("<Application Id=\"App\" Executable=\"a.exe\" " FULL_TRUST "/>", ""), APPX_E_INVALID_MANIFEST);
    Refused("another capability", CAPABLE("<Application Id=\"App\" Executable=\"a.exe\" " FULL_TRUST "/>",
                                          CAPABILITY(RESTRICTED, "allowElevation")), APPX_E_INVALID_MANIFEST);
    Refused("unnamed capability", CAPABLE("<Application Id=\"App\" Executable=\"a.exe\" " FULL_TRUST "/>",
                                          "<Capabilities><Capability xmlns=\"" RESTRICTED "\"/></Capabilities>"), SCHEMA_E_MISSING_ATTRIBUTE);
    Refused("no capability needed", CAPABLE("<Application Id=\"App\" Executable=\"a.exe\" EntryPoint=\"Other.App\"/>", ""), S_OK);
    Refused("start page", APPLICATIONS("<Application Id=\"App\" StartPage=\"a.html\"/>"), S_OK);

    RefuseMemory = TRUE;
    Allocations = 0;
    Refused("no memory", APPLICATIONS("<Application Id=\"App\" Executable=\"a.exe\" " FULL_TRUST "/>"), E_OUTOFMEMORY);
    CHECK(Allocations == 1 && !Manifest.ApplicationCount);
    RefuseMemory = FALSE;

    Case = "many applications";
    Length = sprintf(Text, "%s", PACKAGE IDENTITY PROPERTIES DEPENDENCIES "<Applications>");
    for (i = 0; i <= APPX_MAX_APPLICATIONS; i++)
        Length += sprintf(Text + Length, "<Application Id=\"A%u\" Executable=\"a.exe\" " FULL_TRUST "/>", i);
    sprintf(Text + Length, "</Applications>" CAPABILITY(RESTRICTED, "runFullTrust") END);
    CHECK(ParseBytes(Text, strlen(Text)));
    CHECK(Result == SCHEMA_E_UNEXPECTED_ELEMENT && !Manifest.Applications);
}

#define EXTENSIONS(Text) APPLICATIONS("<Application Id=\"App\" Executable=\"b\\a.exe\" " FULL_TRUST "><uap:VisualElements DisplayName=\"Shown\"/>" \
                                      "<Extensions>" Text "</Extensions></Application>")
#define TYPES(Attributes, Types) "<uap:Extension Category=\"windows.fileTypeAssociation\"><uap:FileTypeAssociation " Attributes ">" \
    "<uap:DisplayName>Not a type</uap:DisplayName><uap:SupportedFileTypes>" Types "</uap:SupportedFileTypes></uap:FileTypeAssociation></uap:Extension>"
#define TYPE(Type) "<uap:FileType ContentType=\"a/b\">" Type "</uap:FileType>"
#define PROTOCOL(Attributes) "<uap:Extension Category=\"windows.protocol\"><uap:Protocol " Attributes "><uap:Logo>a.png</uap:Logo></uap:Protocol></uap:Extension>"
#define ALIASES(Names) "<Extension Category=\"windows.appExecutionAlias\"><AppExecutionAlias>" Names "</AppExecutionAlias></Extension>"
#define ALIAS(Name) "<ExecutionAlias Alias=\"" Name "\"/>"
#define STARTUP(Attributes) "<Extension Category=\"windows.startupTask\"><StartupTask " Attributes "/></Extension>"

static void TestAssociation(const APPX_ASSOCIATION *Association, BOOL IsProtocol, PCWSTR Group, PCWSTR Name, PCWSTR Parameters)
{
    CHECK(Association != NULL);
    if (!Association)
        return;
    CHECK(Association->Application == 0 && Association->IsProtocol == IsProtocol);
    CHECK(!wcscmp(Association->Group, Group) && !wcscmp(Association->Name, Name));
    CHECK(!wcscmp(Association->Parameters, Parameters));
}

static void TestReserved(const char *Name, const char *Text, PCWSTR Expected)
{
    PCWSTR Reserved;

    Parse(Name, Text);
    CHECK(Result == S_OK);
    Reserved = Result == S_OK ? AppxFindReserved(&Manifest) : NULL;
    CHECK(Expected ? Reserved && !wcscmp(Reserved, Expected) : !Reserved);
}

static void TestNames(const char *Format, const char *const *Names, unsigned Count, HRESULT Expected)
{
    static char Text[4096];
    unsigned Index;

    for (Index = 0; Index < Count; Index++)
    {
        snprintf(Text, sizeof(Text), Format, Names[Index]);
        Refused(Names[Index], Text, Expected);
    }
}

static void TestExtensions(void)
{
    static const char *const Types[] = { ".a", ".A-b_c", ".7z", ".\xC3\xA9", ".a23456789012345678901234567890123456789012345678901234567890123" };
    static const char *const NoTypes[] = { "", ".", "a", "a.b", ".a.b", ".a\\b", "*",
                                           ".a234567890123456789012345678901234567890123456789012345678901234" };
    static const char *const Protocols[] = { "ab", "a-b.c+d", "a1", "a23456789012345678901234567890123456789" };
    static const char *const NoProtocols[] = { "", "a", "Ab", "1a", "a_b", "a b", "a\\b", "a:", "a234567890123456789012345678901234567890" };
    static const char *const Groups[] = { "a", "a-b_c.1", "1" };
    static const char *const NoGroups[] = { "", "A", "a b", "a\\b" };
    static const char *const BadAliases[] = { "", ".exe", "a", "a.com", "a.exe.", "b\\a.exe", "b/a.exe", "..\\a.exe", "a:b.exe", "a*.exe", "a?.exe", "a|.exe" };
    static char Text[1u << 20];
    const APPX_ASSOCIATION *Association;
    unsigned Index, Length;

    Parse("associations", EXTENSIONS(TYPES("Name=\"mail\" Parameters=\"/open &quot;%1&quot;\"", TYPE(".eml") "<!-- x -->" TYPE(".m<![CDATA[s]]>g"))
                                     PROTOCOL("Name=\"mailto\" Parameters=\"/url &quot;%1&quot;\"") PROTOCOL("Name=\"webcal\"")));
    CHECK(Result == S_OK && !Manifest.Unsupported[0] && Manifest.AssociationCount == 4);
    if (Result == S_OK && Manifest.AssociationCount == 4)
    {
        CHECK(!wcscmp(Manifest.Applications[0].DisplayName, L"Shown"));
        Association = Manifest.Associations;
        TestAssociation(Association, FALSE, L"mail", L".eml", L"/open \"%1\"");
        TestAssociation(Association = Association->Next, FALSE, L"mail", L".msg", L"/open \"%1\"");
        TestAssociation(Association = Association->Next, TRUE, L"", L"mailto", L"/url \"%1\"");
        TestAssociation(Association = Association->Next, TRUE, L"", L"webcal", L"");
        CHECK(!Association->Next);
    }
    TestNames(EXTENSIONS(TYPES("Name=\"a\"", TYPE("%s"))), Types, ARRAYSIZE(Types), S_OK);
    TestNames(EXTENSIONS(TYPES("Name=\"a\"", TYPE("%s"))), NoTypes, ARRAYSIZE(NoTypes), SCHEMA_E_VALUE);
    TestNames(EXTENSIONS(PROTOCOL("Name=\"%s\"")), Protocols, ARRAYSIZE(Protocols), S_OK);
    TestNames(EXTENSIONS(PROTOCOL("Name=\"%s\"")), NoProtocols, ARRAYSIZE(NoProtocols), SCHEMA_E_VALUE);
    TestNames(EXTENSIONS(TYPES("Name=\"%s\"", TYPE(".a"))), Groups, ARRAYSIZE(Groups), S_OK);
    TestNames(EXTENSIONS(TYPES("Name=\"%s\"", TYPE(".a"))), NoGroups, ARRAYSIZE(NoGroups), SCHEMA_E_VALUE);
    Refused("empty type", EXTENSIONS(TYPES("Name=\"a\"", "<uap:FileType/>")), SCHEMA_E_VALUE);
    Refused("no types", EXTENSIONS(TYPES("Name=\"a\"", "")), SCHEMA_E_INCOMPLETE);
    Refused("no group name", EXTENSIONS(TYPES("", TYPE(".a"))), SCHEMA_E_MISSING_ATTRIBUTE);
    Refused("no protocol name", EXTENSIONS(PROTOCOL("")), SCHEMA_E_MISSING_ATTRIBUTE);
    Refused("empty parameters", EXTENSIONS(PROTOCOL("Name=\"ab\" Parameters=\"\"")), SCHEMA_E_VALUE);
    Refused("same type", EXTENSIONS(TYPES("Name=\"a\"", TYPE(".a")) TYPES("Name=\"b\"", TYPE(".A"))), APPX_E_INVALID_MANIFEST);
    Refused("same type in another application", APPLICATIONS(
            "<Application Id=\"A\" Executable=\"a.exe\" " FULL_TRUST "><Extensions>" TYPES("Name=\"a\"", TYPE(".a")) "</Extensions></Application>"
            "<Application Id=\"B\" Executable=\"b.exe\" " FULL_TRUST "><Extensions>" TYPES("Name=\"a\"", TYPE(".a")) "</Extensions></Application>"),
            APPX_E_INVALID_MANIFEST);
    Refused("same protocol", EXTENSIONS(PROTOCOL("Name=\"ab\"") PROTOCOL("Name=\"ab\"")), S_OK);

    TestReserved("open names", EXTENSIONS(TYPES("Name=\"a\"", TYPE(".txt") TYPE(".msi")) PROTOCOL("Name=\"http\"")), NULL);
    TestReserved("reserved type", EXTENSIONS(TYPES("Name=\"a\"", TYPE(".txt") TYPE(".EXE"))), L".EXE");
    Refused("type in an unknown element", EXTENSIONS(PROTOCOL("Name=\"ab\"") "<Extension Category=\"windows.fileTypeAssociation\">"
          "<Other><SupportedFileTypes><FileType>.exe</FileType></SupportedFileTypes></Other></Extension>"), APPX_E_INVALID_MANIFEST);
    Parse("type in a second element", EXTENSIONS(PROTOCOL("Name=\"ab\"") "<Extension Category=\"windows.fileTypeAssociation\">"
          "<FileTypeAssociation Name=\"a\"><SupportedFileTypes>" TYPE(".a") "</SupportedFileTypes></FileTypeAssociation>"
          "<Other><SupportedFileTypes><FileType>.exe</FileType></SupportedFileTypes></Other></Extension>"));
    CHECK(Result == S_OK && Manifest.AssociationCount == 2);
    Unsupported("protocol of another model", APPLICATIONS("<Application Id=\"App\" Executable=\"b.exe\" EntryPoint=\"Other.App\">"
                "<Extensions>" PROTOCOL("Name=\"ab\"") "</Extensions></Application>"), L"windows.protocol");
    Unsupported("protocol of a page", APPLICATIONS("<Application Id=\"App\" StartPage=\"a.html\">"
                "<Extensions>" PROTOCOL("Name=\"ab\"") "</Extensions></Application>"), L"windows.protocol");
    TestReserved("reserved protocol", EXTENSIONS(PROTOCOL("Name=\"file\"")), L"file");

    Unsupported("ignored", EXTENSIONS("<Extension Category=\"windows.appUriHandler\"><AppUriHandler><Host Name=\"a.example\"/></AppUriHandler></Extension>"
                                      "<Extension Category=\"windows.mailProvider\"/><Extension Category=\"windows.desktopAppMigration\"/>"), L"");
    Unsupported("ignored outside an application", PACKAGE IDENTITY PROPERTIES DEPENDENCIES
                "<Extensions><Extension Category=\"windows.mailProvider\"/></Extensions>" END, L"windows.mailProvider");
    Refused("empty alias", EXTENSIONS("<Extension Category=\"windows.appExecutionAlias\"/>"), APPX_E_INVALID_MANIFEST);
    Unsupported("no alias", EXTENSIONS(ALIASES("")), L"");
    CHECK(!Manifest.AliasCount && !Manifest.Aliases);
    Unsupported("aliases", EXTENSIONS(ALIASES(ALIAS("a b.EXE") ALIAS("cmd.exe")) ALIASES(ALIAS("..exe"))), L"");
    CHECK(Manifest.AliasCount == 3);
    if (Manifest.AliasCount == 3)
    {
        CHECK(!wcscmp(Manifest.Aliases->Name, L"a b.EXE") && !Manifest.Aliases->Application);
        CHECK(!wcscmp(Manifest.Aliases->Next->Name, L"cmd.exe"));
        CHECK(!wcscmp(Manifest.Aliases->Next->Next->Name, L"..exe") && !Manifest.Aliases->Next->Next->Next);
    }
    Unsupported("alias elsewhere", EXTENSIONS("<Extension Category=\"windows.appExecutionAlias\"><AppExecutionAlias/><Other>"
                ALIAS("a.exe") "</Other></Extension>"), L"");
    CHECK(!Manifest.AliasCount);
    Unsupported("alias of another program", EXTENSIONS("<Extension Category=\"windows.appExecutionAlias\" Executable=\"c.exe\">"
                "<AppExecutionAlias>" ALIAS("a.exe") "</AppExecutionAlias></Extension>"), L"windows.appExecutionAlias");
    for (Index = 0; Index < ARRAYSIZE(BadAliases); Index++)
    {
        sprintf(Text, EXTENSIONS(ALIASES(ALIAS("%s"))), BadAliases[Index]);
        Refused(BadAliases[Index], Text, SCHEMA_E_VALUE);
    }
    Refused("alias without a name", EXTENSIONS(ALIASES("<ExecutionAlias/>")), SCHEMA_E_MISSING_ATTRIBUTE);
    Refused("same alias in two extensions", EXTENSIONS(ALIASES(ALIAS("a.exe")) ALIASES(ALIAS("a.exe"))), SCHEMA_E_DUPLICATE);
    Refused("same alias", EXTENSIONS(ALIASES(ALIAS("a.exe") ALIAS("A.exe"))), SCHEMA_E_DUPLICATE);
    Unsupported("startup off", EXTENSIONS(STARTUP("TaskId=\"T\" Enabled=\"false\"")), L"");
    Unsupported("startup on", EXTENSIONS(STARTUP("TaskId=\"T\" Enabled=\"true\"")), L"windows.startupTask");
    Unsupported("startup by default", EXTENSIONS(STARTUP("TaskId=\"T\"")), L"windows.startupTask");
    Unsupported("startup of another program", EXTENSIONS("<Extension Category=\"windows.startupTask\" Executable=\"c.exe\">"
                "<StartupTask TaskId=\"T\" Enabled=\"false\"/></Extension>"), L"");
    Refused("empty startup", EXTENSIONS("<Extension Category=\"windows.startupTask\"/>"), APPX_E_INVALID_MANIFEST);
    Refused("empty protocol", EXTENSIONS("<Extension Category=\"windows.protocol\"/>"), APPX_E_INVALID_MANIFEST);
    Refused("empty file type", EXTENSIONS("<Extension Category=\"windows.fileTypeAssociation\"></Extension>"), APPX_E_INVALID_MANIFEST);
    Refused("no list of types", EXTENSIONS("<Extension Category=\"windows.fileTypeAssociation\"><FileTypeAssociation Name=\"a\"/></Extension>"),
            SCHEMA_E_MISSING_ELEMENT);
    Refused("startup without id", EXTENSIONS(STARTUP("Enabled=\"false\"")), SCHEMA_E_MISSING_ATTRIBUTE);
    Unsupported("same program", EXTENSIONS("<Extension Category=\"windows.protocol\" Executable=\"B\\A.exe\"><Protocol Name=\"ab\"/></Extension>"), L"");
    Unsupported("other program", EXTENSIONS("<Extension Category=\"windows.protocol\" Executable=\"c.exe\"><Protocol Name=\"ab\"/></Extension>"), L"windows.protocol");
    Refused("outside program", EXTENSIONS("<Extension Category=\"windows.protocol\" Executable=\"..\\c.exe\"/>"), SCHEMA_E_VALUE);

    Case = "many associations";
    Length = sprintf(Text, "%s", PACKAGE IDENTITY PROPERTIES DEPENDENCIES "<Applications><Application Id=\"App\" Executable=\"a.exe\" " FULL_TRUST "><Extensions>");
    for (Index = 0; Index <= APPX_MAX_ASSOCIATIONS; Index++)
        Length += sprintf(Text + Length, "<Extension Category=\"windows.protocol\"><Protocol Name=\"a%u\"/></Extension>", Index);
    sprintf(Text + Length, "</Extensions></Application></Applications>" CAPABILITY(RESTRICTED, "runFullTrust") END);
    CHECK(ParseBytes(Text, strlen(Text)));
    CHECK(Result == SCHEMA_E_UNEXPECTED_ELEMENT && !Manifest.Associations);
}

int main(void)
{
    static const char Full[] = PACKAGE
        "<!-- a comment --><Identity Name=\"Test.App\" Publisher=\"CN=T\xC3\xA9st &amp; Co\" Version=\"1.2.3.4\" ResourceId=\"res\"/>"
        "<Properties><DisplayName>A &lt;B&gt; <![CDATA[<C>]]></DisplayName><PublisherDisplayName>Test</PublisherDisplayName>"
        "<Description>Text</Description><Logo>Assets\\logo.png</Logo><Framework>false</Framework></Properties>"
        "<Dependencies>" FAMILY("Windows.Xbox", "10.0.1.0", "10.0.2.0") DESKTOP FAMILY("Windows.Universal", "10.0.10240.0", "10.0.26100.0")
        "<PackageDependency Name=\"First.Framework\" MinVersion=\"1.0.0.0\"/><PackageDependency Name=\"Second.Framework\" MinVersion=\"1.0.0.0\"/>"
        "</Dependencies><Applications><Application Id=\"App\" Executable=\"a.exe\" EntryPoint=\"Windows.FullTrustApplication\"><uap:VisualElements DisplayName=\"x\"/></Application></Applications>"
        CAPABILITY(RESTRICTED, "runFullTrust") END;
    size_t Cut;

    Parse("full", Full);
    CHECK(Result == S_OK);
    CHECK(!wcscmp(Manifest.Name, L"Test.App"));
    CHECK(!wcscmp(Manifest.Publisher, L"CN=T\x00e9st & Co"));
    CHECK(!wcscmp(Manifest.Version, L"1.2.3.4"));
    CHECK(!wcscmp(Manifest.Architecture, L"neutral"));
    CHECK(!wcscmp(Manifest.ResourceId, L"res"));
    CHECK(!wcscmp(Manifest.DisplayName, L"A <B> <C>"));
    CHECK(!wcscmp(Manifest.PublisherDisplayName, L"Test"));
    CHECK(!wcscmp(Manifest.Description, L"Text"));
    CHECK(!wcscmp(Manifest.Logo, L"Assets\\logo.png"));
    CHECK(Manifest.HasDesktopFamily && Manifest.MinVersion == 0x000A000028000000ULL);
    CHECK(!wcscmp(Manifest.Dependency, L"First.Framework"));
    CHECK(!Manifest.Unsupported[0]);
    CHECK(Manifest.ApplicationCount == 1);

    Case = "cut";
    for (Cut = 0; Cut < sizeof(Full) - 1; Cut++)
    {
        if (!ParseBytes(Full, Cut))
        {
            Failures++;
            printf("cut: the parser never returned for the first %u bytes, ending in \"%.*s\"\n", (unsigned)Cut,
                   (int)min(Cut, 12), Full + Cut - min(Cut, 12));
        }
        else
            CHECK(FAILED(Result));
    }

    Parse("small", PACKAGE IDENTITY PROPERTIES DEPENDENCIES END);
    CHECK(Result == S_OK);
    CHECK(!wcscmp(Manifest.Architecture, L"x64") && !Manifest.ResourceId[0] && !Manifest.Description[0]);
    CHECK(!Manifest.Dependency[0] && !Manifest.Unsupported[0]);

    Parse("other family", PACKAGE IDENTITY PROPERTIES "<Dependencies>" FAMILY("Windows.Xbox", "10.0.1.0", "10.0.2.0") "</Dependencies>" END);
    CHECK(Result == S_OK && !Manifest.HasDesktopFamily);

    Refused("not a package", "<Packages/>", SCHEMA_E_UNEXPECTED_ELEMENT);
    Refused("no namespace", "<Package>" IDENTITY PROPERTIES DEPENDENCIES END, SCHEMA_E_UNEXPECTED_ELEMENT);
    Refused("unknown element", PACKAGE IDENTITY "<Unknown/>" PROPERTIES DEPENDENCIES END, SCHEMA_E_UNEXPECTED_ELEMENT);
    Refused("unknown property", PACKAGE IDENTITY "<Properties>" NAMES LOGO "<Unknown/></Properties>" DEPENDENCIES END, SCHEMA_E_UNEXPECTED_ELEMENT);
    Refused("two identities", PACKAGE IDENTITY IDENTITY PROPERTIES DEPENDENCIES END, SCHEMA_E_UNEXPECTED_ELEMENT);
    Refused("no publisher", PACKAGE "<Identity Name=\"Test.App\" Version=\"1.2.3.4\"/>" PROPERTIES DEPENDENCIES END, SCHEMA_E_MISSING_ATTRIBUTE);
    Refused("bad version", PACKAGE "<Identity Name=\"Test.App\" Publisher=\"CN=T\" Version=\"1.2.3\"/>" PROPERTIES DEPENDENCIES END, SCHEMA_E_VALUE);
    Refused("bad name", PACKAGE "<Identity Name=\"Test_App\" Publisher=\"CN=T\" Version=\"1.2.3.4\"/>" PROPERTIES DEPENDENCIES END, SCHEMA_E_VALUE);
    Refused("long name", PACKAGE "<Identity Name=\"123456789012345678901234567890123456789012345678901\" Publisher=\"CN=T\" Version=\"1.2.3.4\"/>"
            PROPERTIES DEPENDENCIES END, SCHEMA_E_VALUE);
    Refused("bad architecture", PACKAGE "<Identity Name=\"Test.App\" Publisher=\"CN=T\" Version=\"1.2.3.4\" ProcessorArchitecture=\"mips\"/>"
            PROPERTIES DEPENDENCIES END, SCHEMA_E_VALUE);
    Refused("tested below minimum", PACKAGE IDENTITY PROPERTIES "<Dependencies>" FAMILY("Windows.Desktop", "10.0.2.0", "10.0.1.0") "</Dependencies>" END,
            APPX_E_INVALID_MANIFEST);
    Refused("no identity", PACKAGE PROPERTIES DEPENDENCIES END, APPX_E_INVALID_MANIFEST);
    Refused("no logo", PACKAGE IDENTITY "<Properties>" NAMES "</Properties>" DEPENDENCIES END, APPX_E_INVALID_MANIFEST);
    Refused("no family", PACKAGE IDENTITY PROPERTIES "<Dependencies/>" END, APPX_E_INVALID_MANIFEST);
    Refused("framework with capabilities", PACKAGE IDENTITY "<Properties>" NAMES LOGO "<Framework>true</Framework></Properties>" DEPENDENCIES
            "<Capabilities/>" END, APPX_E_INVALID_MANIFEST);

    Case = "malformed";
    Parse(Case, PACKAGE IDENTITY PROPERTIES DEPENDENCIES);
    CHECK(FAILED(Result));
    Parse(Case, PACKAGE IDENTITY PROPERTIES "</Dependencies>" END);
    CHECK(FAILED(Result));
    Parse(Case, "");
    CHECK(FAILED(Result));
    Refused("document type", "<!DOCTYPE Package><Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\">"
            IDENTITY PROPERTIES DEPENDENCIES END, WC_E_DTDPROHIBITED);

    Unsupported("framework", PACKAGE IDENTITY "<Properties>" NAMES LOGO "<Framework>true</Framework></Properties>" DEPENDENCIES END, L"Framework");
    Unsupported("extension", PACKAGE IDENTITY PROPERTIES DEPENDENCIES "<Extensions><Extension Category=\"windows.service\"/>"
                "<Extension Category=\"windows.protocol\"/></Extensions>" END, L"windows.service");
    Unsupported("own class", PACKAGE IDENTITY PROPERTIES DEPENDENCIES
                "<Extensions><Extension Category=\"windows.activatableClass.inProcessServer\"/></Extensions>" END, L"");

    TestLargeManifest("large, two bytes", "\xC3\xA9", 0xE9);
    TestLargeManifest("large, three bytes", "\xE2\x82\xAC", 0x20AC);
    TestLargeManifest("large, comments", "<!--c-->x", 'x');
    TestLargeManifest("large, sections", "<![CDATA[x]]>", 'x');
    TestLargeManifest("large, instructions", "<?p?>x", 'x');
    TestVersions();
    TestApplications();
    TestExtensions();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
