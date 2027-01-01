/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Class and assembly names of a registered .NET class are taken in every valid form, and never past a buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

static int FailedAllocation, Allocations;

static void *TestMalloc(size_t Size) { return ++Allocations == FailedAllocation ? NULL : malloc(Size); }

#define malloc TestMalloc
#include "dll/win32/monohost/corruntimehost.c"
#undef malloc
#include "monohostenv.h"

#define CLASS_KEY  ((HKEY)(ULONG_PTR)0x40)
#define CONTEXT    ((HANDLE)(ULONG_PTR)0x44)
#define DOMAIN     ((MonoDomain *)(ULONG_PTR)0x50)
#define IMAGE      ((MonoImage *)(ULONG_PTR)0x54)
#define CORLIB     ((MonoImage *)(ULONG_PTR)0x58)
#define MARSHAL    ((MonoClass *)(ULONG_PTR)0x5C)
#define CREATED    ((MonoObject *)(ULONG_PTR)0x60)
#define BOXED      ((MonoObject *)(ULONG_PTR)0x64)
#define APPDOMAIN  ((MonoClass *)(ULONG_PTR)0x68)
#define UNKNOWN_OF ((MonoMethod *)(ULONG_PTR)0x6C)
#define MANAGER_OF ((MonoMethod *)(ULONG_PTR)0x70)
#define CONFIG_OF  ((MonoMethod *)(ULONG_PTR)0x74)
#define FOLDER     L"C:\\Program\\"

static const WCHAR *Class, *CodeBase, *Assembly, *Global, *Identity, *Program, *Private;
static LONG OpenStatus;
static DWORD LastError;
static BOOL QueryFails;
static BOOL Native;
static HRESULT ParseResult;
static int Keys, Contexts, Infos, Objects, Locks, Attached, Texts, FailedText, Configured, Replaced, ExitCode;
static char Config[600], DomainConfig[600];
static WCHAR Parsed[600];
static jmp_buf Exit;
static char Space[400], Name[400];
static WCHAR Opened[600];
static DWORD Raised;

/* Separators side by side count as one, and those at either end are skipped */
wchar_t *wcstok_s(wchar_t *Text, const wchar_t *Separators, wchar_t **Rest)
{
    wchar_t *Start = Text ? Text : *Rest, *End;

    while (*Start && wcschr(Separators, *Start))
        Start++;
    for (End = Start; *End && !wcschr(Separators, *End); End++) ;
    *Rest = *End ? End + 1 : End;
    *End = 0;
    return End == Start ? NULL : Start;
}

DWORD WINAPI GetLastError(void) { return LastError; }
void WINAPI EnterCriticalSection(CRITICAL_SECTION *Lock) { Locks++; }
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *Lock) { Locks--; }
BOOL WINAPI InitializeCriticalSectionEx(CRITICAL_SECTION *Lock, DWORD Spin, DWORD Flags)
{
    static CRITICAL_SECTION_DEBUG Debug;

    Lock->DebugInfo = &Debug;
    return TRUE;
}
INT WINAPI StringFromGUID2(REFGUID g, LPOLESTR s, INT n) { lstrcpyW(s, L"{0}"); return 4; }

LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    if (Key == CLASS_KEY)
        return ERROR_FILE_NOT_FOUND;
    HOST_CHECK(Key == HKEY_CLASSES_ROOT);
    if (OpenStatus == ERROR_SUCCESS)
    {
        Keys++;
        *Result = CLASS_KEY;
    }
    return OpenStatus;
}

LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK_MSG(Key == CLASS_KEY && Keys == 1, "a key that is not open is closed");
    Keys--;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    const WCHAR *Text = !wcscmp(Value, L"Class") ? Class : !wcscmp(Value, L"CodeBase") ? CodeBase : Assembly;
    DWORD Needed;

    HOST_CHECK_MSG(Key == CLASS_KEY && Keys == 1, "a key that is not open is read");
    if (Key != CLASS_KEY || Text == NULL)
        return ERROR_FILE_NOT_FOUND;
    Needed = (lstrlenW(Text) + 1) * sizeof(WCHAR);
    if (Needed > *Size)
        return ERROR_MORE_DATA;
    memcpy(Data, Text, Needed);
    *Size = Needed;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegQueryInfoKeyW(HKEY k, LPWSTR c, LPDWORD cc, LPDWORD r, LPDWORD SubKeys, LPDWORD a, LPDWORD b, LPDWORD d,
                                LPDWORD e, LPDWORD f, LPDWORD g, PFILETIME t)
{
    *SubKeys = 0;
    return ERROR_SUCCESS;
}

HANDLE WINAPI CreateFileW(LPCWSTR File, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD d, DWORD f, HANDLE t)
{
    return (HANDLE)(ULONG_PTR)0x48;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
DWORD WINAPI GetFileAttributesW(LPCWSTR File) { return FILE_ATTRIBUTE_NORMAL; }

DWORD WINAPI GetModuleFileNameW(HMODULE Module, LPWSTR File, DWORD Size)
{
    DWORD Length = lstrlenW(Program), Copied = min(Length, Size - 1);

    memcpy(File, Program, Copied * sizeof(WCHAR));
    File[Copied] = 0;
    return Length < Size ? Length : Size;
}

BOOL WINAPI PathRemoveFileSpecW(LPWSTR Path)
{
    WCHAR *End = wcsrchr(Path, '\\');

    if (End)
        *End = 0;
    return End != NULL;
}

BOOL WINAPI PathAppendW(LPWSTR Path, LPCWSTR More)
{
    lstrcatW(Path, L"\\");
    lstrcatW(Path, More);
    return TRUE;
}

BOOL WINAPI FindActCtxSectionGuid(DWORD Flags, const GUID *Extension, ULONG Section, const GUID *Guid,
                                  PACTCTX_SECTION_KEYED_DATA Data);
BOOL WINAPI QueryActCtxW(DWORD Flags, HANDLE Context, PVOID Instance, ULONG Kind, PVOID Buffer, SIZE_T Size, SIZE_T *Needed)
{
    ACTIVATION_CONTEXT_ASSEMBLY_DETAILED_INFORMATION *Info = Buffer;
    SIZE_T Length = (lstrlenW(Identity) + 1) * sizeof(WCHAR);

    HOST_CHECK(Context == CONTEXT && Contexts == 1);
    if (QueryFails)
    {
        LastError = ERROR_INVALID_PARAMETER;
        return FALSE;
    }
    *Needed = sizeof(*Info) + Length;
    if (Size < *Needed)
    {
        LastError = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    HOST_CHECK_MSG(Buffer != NULL, "the assembly is asked for without a buffer");
    if (Buffer == NULL)
        return FALSE;
    memset(Info, 0, sizeof(*Info));
    memcpy(Info + 1, Identity, Length);
    Info->lpAssemblyEncodedAssemblyIdentity = (WCHAR *)(Info + 1);
    return TRUE;
}

VOID WINAPI ReleaseActCtx(HANDLE Context)
{
    HOST_CHECK(Context == CONTEXT);
    Contexts--;
}

HRESULT get_file_from_strongname(WCHAR *Strong, WCHAR *File, int Size)
{
    File[0] = 0;
    if (Global == NULL)
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    lstrcpyW(File, Global);
    return S_OK;
}

HRESULT WINAPI LoadLibraryShim(LPCWSTR Dll, LPCWSTR Version, LPVOID Reserved, HMODULE *Module) { return E_FAIL; }
FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Procedure) { return NULL; }

static HRESULT WINAPI QueryObject(IUnknown *This, REFIID Iid, void **Object)
{
    Objects++;
    *Object = This;
    return S_OK;
}
static ULONG WINAPI ReleaseObject(IUnknown *This) { Objects--; return 1; }
static IUnknownVtbl ObjectVtbl = { .QueryInterface = QueryObject, .Release = ReleaseObject };
static IUnknown Object = { &ObjectVtbl };

static ULONG WINAPI ReleaseInfo(ICLRRuntimeInfo *This) { Infos--; return 0; }
static ICLRRuntimeInfoVtbl InfoVtbl = { .Release = ReleaseInfo };
static ICLRRuntimeInfo Info = { &InfoVtbl };

HRESULT get_runtime_info(LPCWSTR File, LPCWSTR Version, LPCWSTR Config, IStream *Stream, DWORD Startup, DWORD Flags,
                         BOOL Legacy, ICLRRuntimeInfo **Result)
{
    lstrcpyW(Opened, File);
    Infos++;
    *Result = &Info;
    return S_OK;
}

HRESULT ICLRRuntimeInfo_GetRuntimeHost(ICLRRuntimeInfo *This, RuntimeHost **Host) { return RuntimeHost_Construct(NULL, Host); }
MonoDomain *get_root_domain(void) { return DOMAIN; }
HRESULT parse_config_file(LPCWSTR File, parsed_config_file *Result)
{
    lstrcpyW(Parsed, File);
    memset(Result, 0, sizeof(*Result));
    if (Private != NULL)
    {
        Result->private_path = malloc((lstrlenW(Private) + 1) * sizeof(WCHAR));
        lstrcpyW(Result->private_path, Private);
    }
    return ParseResult;
}
void free_parsed_config_file(parsed_config_file *Result) { free(Result->private_path); }
void set_app_assembly_bindings(struct list *Bindings, const WCHAR *Folder, SIZE_T Size) { }
void replace_app_assembly_bindings(struct list *Bindings) { Replaced++; }

/* The start of a program */
LPWSTR WINAPI GetCommandLineW(void) { return (LPWSTR)L"app"; }
LPWSTR *WINAPI CommandLineToArgvW(LPCWSTR Line, int *Count)
{
    static LPWSTR Arguments[] = { (LPWSTR)L"app", NULL };

    *Count = 1;
    return Arguments;
}
HLOCAL WINAPI LocalFree(HLOCAL Memory) { return NULL; }
HMODULE WINAPI GetModuleHandleW(LPCWSTR Module) { return NULL; }
HRESULT assembly_from_hmodule(ASSEMBLY **Result, HMODULE Module) { return E_FAIL; }
void WINAPI ExitProcess(UINT Code) { ExitCode = Code; longjmp(Exit, 1); }
void WINAPI RaiseException(DWORD Code, DWORD Flags, DWORD Count, const ULONG_PTR *Arguments) { Raised = Code; longjmp(Exit, 1); }
INT WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWCH Wide, INT Length, LPSTR Narrow, INT Size, LPCCH Default, LPBOOL Lost)
{
    int i, Needed = lstrlenW(Wide) + 1;

    for (i = 0; Size && i < Needed; i++)
        Narrow[i] = (char)Wide[i];
    return Needed;
}
INT WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCCH Narrow, INT Length, LPWSTR Wide, INT Size)
{
    int i, Needed = strlen(Narrow) + 1;

    for (i = 0; Size && i < Needed; i++)
        Wide[i] = (unsigned char)Narrow[i];
    return Needed;
}

char *WtoA(const WCHAR *Wide)
{
    int i, Length = lstrlenW(Wide) + 1;
    char *Text = ++Texts == FailedText ? NULL : malloc(Length);

    if (Text == NULL)
        return NULL;
    for (i = 0; i < Length; i++)
        Text[i] = (char)Wide[i];
    return Text;
}

static void SetConfig(MonoDomain *Domain, const char *Folder, const char *File)
{
    HOST_CHECK(Domain == DOMAIN);
    strcpy(Config, File);
    Configured++;
}
static MonoAssembly *OpenAssembly(const char *File, MonoImageOpenStatus *Status)
{
    HOST_CHECK_MSG(File != NULL, "an assembly without a name is opened");
    return (MonoAssembly *)1;
}
static MonoImage *GetImage(MonoAssembly *From) { return IMAGE; }
static MonoImage *GetCorlib(void) { return CORLIB; }
static MonoClass *FindClass(MonoImage *Image, const char *InSpace, const char *Called)
{
    if (Image == CORLIB)
    {
        if (!strcmp(InSpace, "System") && !strcmp(Called, "AppDomain"))
            return APPDOMAIN;
        HOST_CHECK(!strcmp(InSpace, "System.Runtime.InteropServices") && !strcmp(Called, "Marshal"));
        return MARSHAL;
    }
    HOST_CHECK(Image == IMAGE);
    strcpy(Space, InSpace);
    strcpy(Name, Called);
    return (MonoClass *)1;
}
static MonoMethod *FindMethod(MonoClass *Of, const char *Called, int Count)
{
    if (Of == APPDOMAIN && !strcmp(Called, "InitializeDomainManager") && Count == 2)
        return MANAGER_OF;
    if (Of == APPDOMAIN && !strcmp(Called, "GetConfigurationFileInternal") && Count == 0)
        return CONFIG_OF;
    HOST_CHECK(Of == MARSHAL && !strcmp(Called, "GetIUnknownForObject") && Count == 1);
    return UNKNOWN_OF;
}
static MonoObject *NewObject(MonoDomain *Domain, MonoClass *Of) { return CREATED; }
static void InitObject(MonoObject *Created) { HOST_CHECK(Created == CREATED); }
static MonoObject *Invoke(MonoMethod *Method, void *This, void **Arguments, MonoObject **Thrown)
{
    *Thrown = NULL;
    if (Method == MANAGER_OF)
        return CREATED;
    if (Method == CONFIG_OF)
        return (MonoObject *)DomainConfig;
    HOST_CHECK(Method == UNKNOWN_OF && Arguments[0] == CREATED);
    Objects++;
    return BOXED;
}
static void *Unbox(MonoObject *Boxed)
{
    static IUnknown *Unknown = &Object;

    HOST_CHECK(Boxed == BOXED);
    return &Unknown;
}
static MonoString *NewString(MonoDomain *Domain, const char *From) { return (MonoString *)From; }
static char *StringText(MonoString *From) { return strdup((const char *)From); }
static void FreeText(void *From) { free(From); }
static MonoImage *OpenProgram(HMODULE Module, char *File, UINT Entry, MonoImageOpenStatus *Status) { return NULL; }
static void EndThreads(void) { }
static MonoDomain *Attach(MonoDomain *Domain, void *Cookie) { Attached++; return NULL; }
static void Detach(MonoDomain *Domain, void *Cookie) { Attached--; }

void (CDECL *mono_domain_set_config)(MonoDomain *, const char *, const char *) = SetConfig;
MonoAssembly *(CDECL *mono_assembly_open)(const char *, MonoImageOpenStatus *) = OpenAssembly;
MonoImage *(CDECL *mono_assembly_get_image)(MonoAssembly *) = GetImage;
MonoImage *(CDECL *mono_get_corlib)(void) = GetCorlib;
MonoClass *(CDECL *mono_class_from_name)(MonoImage *, const char *, const char *) = FindClass;
MonoMethod *(CDECL *mono_class_get_method_from_name)(MonoClass *, const char *, int) = FindMethod;
MonoObject *(CDECL *mono_object_new)(MonoDomain *, MonoClass *) = NewObject;
void (CDECL *mono_runtime_object_init)(MonoObject *) = InitObject;
MonoObject *(CDECL *mono_runtime_invoke)(MonoMethod *, void *, void **, MonoObject **) = Invoke;
void *(CDECL *mono_object_unbox)(MonoObject *) = Unbox;
MonoString *(CDECL *mono_string_new)(MonoDomain *, const char *) = NewString;
char *(CDECL *mono_string_to_utf8)(MonoString *) = StringText;
void (CDECL *mono_free)(void *) = FreeText;
MonoImage *(CDECL *mono_image_open_from_module_handle)(HMODULE, char *, UINT, MonoImageOpenStatus *) = OpenProgram;
void (CDECL *mono_thread_manage)(void) = EndThreads;
void (CDECL *mono_runtime_quit)(void) = EndThreads;
MonoDomain *(CDECL *mono_threads_attach_coop)(MonoDomain *, void *) = Attach;
void (CDECL *mono_threads_detach_coop)(MonoDomain *, void *) = Detach;

static struct { struct comclassredirect_data Redirect; struct clrclass_data Clr; WCHAR Class[400]; } Section;

BOOL WINAPI
FindActCtxSectionGuid(DWORD Flags, const GUID *Extension, ULONG Kind, const GUID *Guid, PACTCTX_SECTION_KEYED_DATA Data)
{
    if (Identity == NULL)
    {
        LastError = ERROR_SXS_KEY_NOT_FOUND;
        return FALSE;
    }
    memset(&Section.Redirect.clsid, 0x7E, sizeof(Section.Redirect.clsid));
    Section.Redirect.clrdata_offset = Native ? 0 : FIELD_OFFSET(__typeof__(Section), Clr);
    Section.Clr.name_offset = FIELD_OFFSET(__typeof__(Section), Class) - FIELD_OFFSET(__typeof__(Section), Clr);
    lstrcpyW(Section.Class, Class);
    Data->lpData = &Section;
    Data->hActCtx = CONTEXT;
    Contexts++;
    return TRUE;
}

static void
Reset(void)
{
    Class = L"Company.Tools.Widget";
    CodeBase = Assembly = Global = Identity = Private = NULL;
    Program = FOLDER L"app.exe";
    OpenStatus = ERROR_SUCCESS;
    LastError = 0;
    QueryFails = FALSE;
    Native = FALSE;
    ParseResult = E_FAIL;
    Keys = Contexts = Infos = Objects = Locks = Attached = FailedAllocation = Allocations = 0;
    Texts = FailedText = Configured = Replaced = ExitCode = 0;
    Config[0] = DomainConfig[0] = 0;
    Parsed[0] = 0;
    Space[0] = Name[0] = 0;
    Opened[0] = 0;
    Raised = 0;
}

static void
Create(HRESULT Expected, const WCHAR *File)
{
    GUID Clsid = {0};
    void *Result = NULL;
    HRESULT hr = create_monodata(&Clsid, &Result);

    HOST_CHECK_MSG(hr == Expected, "%#x, not %#x", (unsigned)hr, (unsigned)Expected);
    HOST_CHECK_MSG(!wcscmp(Opened, File ? File : L""), "another file is opened, %d characters", (int)lstrlenW(Opened));
    HOST_CHECK((Result != NULL) == SUCCEEDED(hr) && Objects == SUCCEEDED(hr));
    HOST_CHECK(Keys == 0 && Contexts == 0 && Infos == 0 && Locks == 0 && Attached == 0);
}

/* A class in a namespace, in a nested one, and in none */
static void ClassNames(int Which)
{
    static const struct { const WCHAR *Class; const char *Space, *Name; } Names[] =
    {
        { L"Company.Widget", "Company", "Widget" },
        { L"Company.Tools.Widget", "Company.Tools", "Widget" },
        { L"Widget", "", "Widget" },
    };

    Class = Names[Which % 3].Class;
    if (Which < 3)
        CodeBase = L"file:///C:\\Lib\\Widget.dll";
    else
    {
        OpenStatus = ERROR_FILE_NOT_FOUND;
        Identity = L"Widget,version=\"1.0.0.0\"";
    }
    Create(S_OK, Which < 3 ? L"C:\\Lib\\Widget.dll" : FOLDER L"Widget.dll");
    HOST_CHECK_MSG(!strcmp(Space, Names[Which % 3].Space) && !strcmp(Name, Names[Which % 3].Name), "\"%s\" in \"%s\"", Name,
                   Space);
}

static void AssemblyNames(int Which)
{
    static const WCHAR *const Names[] = { L"Widget", L"Widget, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null" };

    Assembly = Names[Which % 2];
    Global = Which < 2 ? NULL : L"C:\\Gac\\Widget.dll";
    Create(S_OK, Global ? Global : FOLDER L"Widget.dll");
}

/* A longer path than a file name can have is no code base, and the assembly name is used instead */
static void CodeBases(int Length)
{
    CodeBase = Text(L"C:\\", Length, L"");
    Assembly = L"Widget, Version=1.0.0.0";
    Create(S_OK, Length < MAX_PATH ? CodeBase : FOLDER L"Widget.dll");
}

static void CodeBaseUrls(int Length)
{
    CodeBase = Text(L"file:///C:\\", Length + 8, L"");
    Assembly = L"Widget, Version=1.0.0.0";
    Create(S_OK, Length < MAX_PATH ? CodeBase + 8 : FOLDER L"Widget.dll");
}

static void CodeBaseAlone(int Length)
{
    CodeBase = Text(L"C:\\", Length, L"");
    Create(CLASS_E_CLASSNOTAVAILABLE, NULL);
}

/* The file name with its folder and extension is Length characters long */
static void AssemblyLengths(int Length)
{
    const WCHAR *File = Text(FOLDER, Length - 4, L".dll");

    Assembly = Text(L"", Length - 4 - lstrlenW(FOLDER), L",a");
    Create(Length < MAX_PATH ? S_OK : CLASS_E_CLASSNOTAVAILABLE, Length < MAX_PATH ? File : NULL);
}

static void SimpleLengths(int Length)
{
    const WCHAR *File = Text(FOLDER, Length - 4, L".dll");

    Assembly = Text(L"", Length - 4 - lstrlenW(FOLDER), L"");
    Create(Length < MAX_PATH ? S_OK : CLASS_E_CLASSNOTAVAILABLE, Length < MAX_PATH ? File : NULL);
}

static void ContextLengths(int Length)
{
    const WCHAR *File = Text(FOLDER, Length - 4, L".dll");

    OpenStatus = ERROR_FILE_NOT_FOUND;
    Identity = Text(L"", Length - 4 - lstrlenW(FOLDER), L",version=\"1.0.0.0\"");
    Create(Length < MAX_PATH ? S_OK : CLASS_E_CLASSNOTAVAILABLE, Length < MAX_PATH ? File : NULL);
}

static void ContextSimple(int Unused)
{
    OpenStatus = ERROR_FILE_NOT_FOUND;
    Identity = L"Widget";
    Create(S_OK, FOLDER L"Widget.dll");
}

static void ContextFails(int Which)
{
    OpenStatus = ERROR_FILE_NOT_FOUND;
    Identity = Which < 2 ? L"Widget,version=\"1.0.0.0\"" : NULL;
    QueryFails = Which == 0;
    FailedAllocation = Which == 1;
    Create(CLASS_E_CLASSNOTAVAILABLE, NULL);
}

/* A program in a folder whose own path is cut off */
static void LongProgram(int Which)
{
    Program = Text(FOLDER, 400, L"\\app.exe");
    if (Which == 0)
        Assembly = L"Widget, Version=1.0.0.0";
    else
    {
        OpenStatus = ERROR_FILE_NOT_FOUND;
        Identity = L"Widget,version=\"1.0.0.0\"";
    }
    Create(CLASS_E_CLASSNOTAVAILABLE, NULL);
}

static void KeyRefused(int Which)
{
    GUID Clsid = {0};

    OpenStatus = ERROR_ACCESS_DENIED;
    if (Which == 0)
        Create(CLASS_E_CLASSNOTAVAILABLE, NULL);
    else
        HOST_CHECK(check_monodata_assembly(&Clsid) == S_OK);
    HOST_CHECK(Keys == 0);
}

static void KeyChecked(int Which)
{
    GUID Clsid = {0};

    OpenStatus = Which == 0 ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    HOST_CHECK(check_monodata_assembly(&Clsid) == S_OK);
    HOST_CHECK(Keys == 0 && Contexts == 0);
}

/* A class that the manifest gives to another library than this one */
static void NativeClass(int Which)
{
    GUID Clsid = {0};

    OpenStatus = ERROR_FILE_NOT_FOUND;
    Identity = L"Widget,version=\"1.0.0.0\"";
    Native = TRUE;
    if (Which == 0)
        Create(CLASS_E_CLASSNOTAVAILABLE, NULL);
    else
        HOST_CHECK(check_monodata_assembly(&Clsid) == S_OK);
    HOST_CHECK(Contexts == 0);
}

/* The path of the configuration, of the program, of the assembly and the class name, in this order */
static void NoMemoryForText(int Which)
{
    CodeBase = L"C:\\Lib\\Widget.dll";
    FailedText = Which;
    Create(Which <= 2 ? CLASS_E_CLASSNOTAVAILABLE : E_OUTOFMEMORY, CodeBase);
    FailedText = 0;
    Create(S_OK, CodeBase);
    HOST_CHECK_MSG(Configured == 1, "the default domain is configured %d times", Configured);
}

static const WCHAR *ProgramOfLength(int Length)
{
    Program = Text(FOLDER, Length - 8, L"\\app.exe");
    HOST_CHECK(lstrlenW(Program) == Length);
    return Text(Program, Length, L".config");
}

static BOOL IsConfig(const WCHAR *Path)
{
    int i;

    for (i = 0; Config[i] && Config[i] == (char)Path[i]; i++) ;
    return !Config[i] && !Path[i];
}

/* The default domain takes the configuration beside the program */
static void DomainProgram(int Length)
{
    const WCHAR *Path = ProgramOfLength(Length);

    CodeBase = L"C:\\Lib\\Widget.dll";
    Create(Length < MAX_PATH ? S_OK : CLASS_E_CLASSNOTAVAILABLE, CodeBase);
    if (Length < MAX_PATH)
        HOST_CHECK(Configured == 1 && IsConfig(Path) && !wcscmp(Parsed, Path));
    else
    {
        Create(CLASS_E_CLASSNOTAVAILABLE, CodeBase);
        HOST_CHECK_MSG(Configured == 0, "a cut path is used");
    }
}

/* The configuration a domain manager chose replaces that of the program, and only if it is another one */
static void ManagerProgram(int Length)
{
    static const WCHAR Given[] = L"C:\\Given.config", Other[] = L"C:\\Other\\manager.config";
    const WCHAR *Path = ProgramOfLength(Length % 1000), *Chosen = Length < 1000 ? Other : Path;
    MonoDomain *Domain;
    RuntimeHost *Host;

    WideCharToMultiByte(CP_UTF8, 0, Chosen, -1, DomainConfig, sizeof(DomainConfig), NULL, NULL);
    ParseResult = S_OK;
    HOST_CHECK(RuntimeHost_Construct(NULL, &Host) == S_OK);
    Host->domain_manager_assembly = (WCHAR *)L"Manager";
    Host->domain_manager_type = (WCHAR *)L"Company.Manager";
    HOST_CHECK(RuntimeHost_GetDefaultDomain(Host, Given, &Domain) == S_OK && Domain == DOMAIN);
    HOST_CHECK(Configured == 1 && IsConfig(Given));
    HOST_CHECK(Replaced == (Chosen == Other) && !wcscmp(Parsed, Chosen == Other ? Other : Given));
    HOST_CHECK(Locks == 0 && Attached == 0);
}

/* The start of a .NET program, up to the point where Mono opens it */
static void StartProgram(int Length)
{
    const WCHAR *Path = ProgramOfLength(Length);
    int Returned = 0;

    if (setjmp(Exit) == 0)
        Returned = _CorExeMain();
    if (Length < MAX_PATH)
        HOST_CHECK(ExitCode == -1 && !wcscmp(Opened, Program) && Configured == 1 && IsConfig(Path) && !wcscmp(Parsed, Path));
    else
        HOST_CHECK(Returned == -1 && ExitCode == 0 && !Opened[0] && !Parsed[0] && Configured == 0);
    HOST_CHECK(Locks == 0 && Attached == 0 && Infos == 0);
}

static const struct { const WCHAR *Path, *Parts[4]; } PrivatePaths[] =
{
    { L"bin", { FOLDER L"bin" } },
    { L"a;b", { FOLDER L"a", FOLDER L"b" } },
    { L"a;b;", { FOLDER L"a", FOLDER L"b" } },
    { L"a;;b", { FOLDER L"a", FOLDER L"b" } },
    { L";a", { FOLDER L"a" } },
    { L";;a;;;b;;c;;", { FOLDER L"a", FOLDER L"b", FOLDER L"c" } },
    { L"a\\b;c d", { FOLDER L"a\\b", FOLDER L"c d" } },
    { L";", { NULL } },
    { L";;;", { NULL } },
    { L"", { NULL } },
};

static void CheckPrivatePath(int Which)
{
    int i;

    for (i = 0; private_path && private_path[i]; i++)
        HOST_CHECK(i < 4 && PrivatePaths[Which].Parts[i] && !wcscmp(private_path[i], PrivatePaths[Which].Parts[i]));
    HOST_CHECK_MSG(i == 4 || !PrivatePaths[Which].Parts[i], "%d folders", i);
}

/* The folders of the program that its configuration names; an empty name is none */
static void StartPrivatePath(int Which)
{
    Private = PrivatePaths[Which].Path;
    ParseResult = S_OK;
    if (setjmp(Exit) == 0)
        _CorExeMain();
    HOST_CHECK(ExitCode == -1 && Raised == 0 && Configured == 1);
    CheckPrivatePath(Which);
}

static void DomainPrivatePath(int Which)
{
    Private = PrivatePaths[Which].Path;
    ParseResult = S_OK;
    CodeBase = L"C:\\Lib\\Widget.dll";
    Create(S_OK, CodeBase);
    HOST_CHECK(Configured == 1);
    CheckPrivatePath(Which);
}

/* The arguments of the program, the list and its two folders are allocated in this order */
static void NoMemoryForPrivatePath(int Which)
{
    int Returned = 0;

    Private = L"a;b";
    ParseResult = S_OK;
    FailedAllocation = Which;
    if (setjmp(Exit) == 0)
        Returned = _CorExeMain();
    HOST_CHECK(Allocations >= Which && Configured == 0 && private_path == NULL);
    HOST_CHECK(Which == 1 ? Returned == -1 : Raised == STATUS_NO_MEMORY);
}

int
main(void)
{
    Reset();
    Run("class names", ClassNames, 0, 5);
    Run("assembly names", AssemblyNames, 0, 3);
    Run("code base of this length", CodeBases, 258, 269);
    Run("code base URL of this length", CodeBaseUrls, 258, 261);
    Run("code base of this length without an assembly", CodeBaseAlone, 260, 267);
    Run("assembly file of this length", AssemblyLengths, 258, 275);
    Run("simple assembly file of this length", SimpleLengths, 258, 275);
    Run("activation context file of this length", ContextLengths, 258, 300);
    Run("activation context, simple name", ContextSimple, 0, 0);
    Run("activation context, failure", ContextFails, 0, 2);
    Run("long program folder", LongProgram, 0, 1);
    Run("key refused", KeyRefused, 0, 1);
    Run("key checked", KeyChecked, 0, 1);
    Run("native class of the manifest", NativeClass, 0, 1);
    Run("no memory for text", NoMemoryForText, 1, 4);
    Run("default domain, program path of this length", DomainProgram, 248, 264);
    Run("domain manager, program path of this length", ManagerProgram, 248, 264);
    Run("domain manager with the same configuration, 1000 + length", ManagerProgram, 1248, 1259);
    Run("program start, path of this length", StartProgram, 248, 264);
    Run("program start, private path", StartPrivatePath, 0, ARRAY_SIZE(PrivatePaths) - 1);
    Run("default domain, private path", DomainPrivatePath, 0, ARRAY_SIZE(PrivatePaths) - 1);
    Run("no memory for the private path", NoMemoryForPrivatePath, 1, 4);
    return HOST_CHECK_DONE();
}
