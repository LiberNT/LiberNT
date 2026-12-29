/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the validation of the transforms applied by an install
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define PRODUCT L"{7A0C1B52-3D44-4E0B-9A61-5B1F0C7D2E31}"
#define PRODUCT_LOWER L"{7a0c1b52-3d44-4e0b-9a61-5b1f0c7d2e31}"
#define OTHER L"{7A0C1B52-3D44-4E0B-9A61-5B1F0C7D2E32}"
#define UPGRADE L"{1F5E7A90-62B3-4C8D-8E17-A4D90B3C6F21}"
#define LANG L"Intel;1033"
#define VALIDATE(flags) ((flags) << 16)
#define MAJOR MSITRANSFORM_VALIDATE_MAJORVERSION
#define MINOR MSITRANSFORM_VALIDATE_MINORVERSION
#define UPDATE MSITRANSFORM_VALIDATE_UPDATEVERSION
#define LESS MSITRANSFORM_VALIDATE_NEWLESSBASEVERSION
#define LESSEQUAL MSITRANSFORM_VALIDATE_NEWLESSEQUALBASEVERSION
#define EQUAL MSITRANSFORM_VALIDATE_NEWEQUALBASEVERSION
#define GREATEREQUAL MSITRANSFORM_VALIDATE_NEWGREATEREQUALBASEVERSION
#define GREATER MSITRANSFORM_VALIDATE_NEWGREATERBASEVERSION
#define APPLIED ERROR_INSTALL_FAILURE
#define REJECTED ERROR_INSTALL_TRANSFORM_FAILURE

typedef struct TRANSFORM_CASE
{
    INT Flags;
    PCWSTR Template;
    PCWSTR Product;
    PCWSTR Version;
    PCWSTR Upgrade;
    UINT Expected;
} TRANSFORM_CASE;

static const TRANSFORM_CASE Cases[] =
{
    { 0, LANG, PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { 0, L"", L"", L"", L"", APPLIED },
    { 0, LANG, NULL, NULL, NULL, APPLIED },
    { MSITRANSFORM_ERROR_UPDATEMISSINGROW | MSITRANSFORM_ERROR_CHANGECODEPAGE, LANG, PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { 0x3f, L"x64;1036", OTHER, L"9.9.9", OTHER, APPLIED },
    { MSITRANSFORM_ERROR_VIEWTRANSFORM, LANG, PRODUCT, L"2.3.4", UPGRADE, ERROR_SUCCESS },
    { VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE), LANG, OTHER, L"9.9.9", OTHER, APPLIED },
    { VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE), L"1033", PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE), L"Intel;1036", PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE), L"Intel;0", PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE), L"Intel;1033,1036", PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE), L"Intel;", PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE), L"", PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_PRODUCT), LANG, PRODUCT, L"9.9.9", OTHER, APPLIED },
    { VALIDATE(MSITRANSFORM_VALIDATE_PRODUCT), LANG, OTHER, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_PRODUCT), LANG, PRODUCT, L"2.3.4", L"", APPLIED },
    { VALIDATE(MSITRANSFORM_VALIDATE_PRODUCT), LANG, L"", L"", L"", REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_PRODUCT), LANG, NULL, NULL, NULL, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_PRODUCT), LANG, PRODUCT_LOWER, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(MSITRANSFORM_VALIDATE_PLATFORM), L"x64;1033", PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(MSITRANSFORM_VALIDATE_UPGRADECODE), LANG, OTHER, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(MSITRANSFORM_VALIDATE_UPGRADECODE), LANG, PRODUCT, L"2.3.4", OTHER, REJECTED },
    { VALIDATE(MSITRANSFORM_VALIDATE_UPGRADECODE), LANG, PRODUCT, L"2.3.4", L"", APPLIED },
    { VALIDATE(MAJOR), LANG, PRODUCT, L"3.3.4", UPGRADE, APPLIED },
    { VALIDATE(EQUAL), LANG, PRODUCT, L"3.3.4", UPGRADE, APPLIED },
    { VALIDATE(MAJOR | EQUAL), LANG, PRODUCT, L"2.2.4", UPGRADE, APPLIED },
    { VALIDATE(MAJOR | EQUAL), LANG, PRODUCT, L"3.3.4", UPGRADE, REJECTED },
    { VALIDATE(MAJOR | MINOR | EQUAL), LANG, PRODUCT, L"2.2.4", UPGRADE, APPLIED },
    { VALIDATE(MINOR | EQUAL), LANG, PRODUCT, L"2.3.5", UPGRADE, APPLIED },
    { VALIDATE(MINOR | EQUAL), LANG, PRODUCT, L"2.2.4", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | EQUAL), LANG, PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(UPDATE | EQUAL), LANG, PRODUCT, L"2.3.5", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | LESS), LANG, PRODUCT, L"2.3.5", UPGRADE, APPLIED },
    { VALIDATE(UPDATE | LESS), LANG, PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | LESSEQUAL), LANG, PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(UPDATE | LESSEQUAL), LANG, PRODUCT, L"2.3.3", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | GREATEREQUAL), LANG, PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(UPDATE | GREATEREQUAL), LANG, PRODUCT, L"2.3.5", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | GREATER), LANG, PRODUCT, L"2.3.3", UPGRADE, APPLIED },
    { VALIDATE(UPDATE | GREATER), LANG, PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | LESS | LESSEQUAL), LANG, PRODUCT, L"2.3.4", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | LESS | GREATER), LANG, PRODUCT, L"2.3.5", UPGRADE, REJECTED },
    { VALIDATE(UPDATE | LESSEQUAL | GREATEREQUAL), LANG, PRODUCT, L"2.3.4", UPGRADE, APPLIED },
    { VALIDATE(UPDATE | LESSEQUAL | GREATEREQUAL), LANG, PRODUCT, L"2.3.5", UPGRADE, REJECTED },
    { VALIDATE(MAJOR | GREATER), LANG, PRODUCT, L"2.2.4", UPGRADE, REJECTED },
};

static const struct
{
    PCWSTR List;
    UINT Expected;
} Lists[] =
{
    { L";", ERROR_SUCCESS },
    { L"%ls;", APPLIED },
    { L";%ls", APPLIED },
    { L" %ls ", APPLIED },
    { L"msi_apitest.mst", APPLIED },
    { L"@msi_apitest.mst", APPLIED },
    { L"@%ls", REJECTED },
    { L"@missing.mst", REJECTED },
    { L"|%ls", APPLIED },
    { L"|msi_apitest.mst", REJECTED },
    { L"|%ls;msi_apitest.mst", REJECTED },
};

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), `Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest transform')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '2.3.4')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '" PRODUCT L"')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('UpgradeCode', '" UPGRADE L"')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('T', '0')",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES ('Fail', 19, '', 'applied')",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('Fail', 'T=\"1\"', 200)",
};

static const PCWSTR InstalledTables[] =
{
    L"DELETE FROM `InstallExecuteSequence` WHERE `Action`='Fail'",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ALLUSERS', '1')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Level`, `Attributes`) VALUES ('feature', 1, 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`) VALUES ('component', '{0D3F6A28-51BE-4C97-A6D4-E2790B8C15F3}', 'TARGETDIR', 0)",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('feature', 'component')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 510)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('UnpublishFeatures', 520)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 620)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 630)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 640)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 700)",
};

static UINT
RunQuery(MSIHANDLE Database, PCWSTR Query, MSIHANDLE Record)
{
    MSIHANDLE View;
    UINT Result = MsiDatabaseOpenViewW(Database, Query, &View);

    if (Result != ERROR_SUCCESS)
        return Result;
    Result = MsiViewExecute(View, Record);
    MsiViewClose(View);
    MsiCloseHandle(View);
    return Result;
}

static BOOL
SetSummary(PCWSTR Path, PCWSTR Template, PCWSTR Revision, INT Flags, BOOL Transform)
{
    MSIHANDLE Summary;
    BOOL Result;

    if (MsiGetSummaryInformationW(0, Path, 8, &Summary) != ERROR_SUCCESS)
        return FALSE;
    Result = MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, Template) == ERROR_SUCCESS &&
             (!Revision || MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL, Revision) == ERROR_SUCCESS) &&
             MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) == ERROR_SUCCESS &&
             MsiSummaryInfoSetPropertyW(Summary, Transform ? PID_CHARCOUNT : PID_WORDCOUNT, VT_I4,
                                        Transform ? Flags : 2, NULL, NULL) == ERROR_SUCCESS &&
             MsiSummaryInfoPersist(Summary) == ERROR_SUCCESS;
    MsiCloseHandle(Summary);
    return Result;
}

static BOOL
CreatePackage(PCWSTR Path, PCWSTR Template, BOOL Installed)
{
    MSIHANDLE Database;
    BOOL Result = TRUE;
    ULONG Index;

    DeleteFileW(Path);
    if (MsiOpenDatabaseW(Path, (LPCWSTR)MSIDBOPEN_CREATE, &Database) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Tables) && Result; Index++)
        Result = RunQuery(Database, Tables[Index], 0) == ERROR_SUCCESS;
    for (Index = 0; Installed && Index < ARRAYSIZE(InstalledTables) && Result; Index++)
        Result = RunQuery(Database, InstalledTables[Index], 0) == ERROR_SUCCESS;
    Result = Result && MsiDatabaseCommit(Database) == ERROR_SUCCESS;
    MsiCloseHandle(Database);
    return Result && SetSummary(Path, Template, L"{3B8E2F61-74C9-4A0D-8E15-9C6D2A7F4E05}", 0, FALSE);
}

static ULONG
EncodeCharacter(char Character)
{
    static const char Alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._";

    return (ULONG)(strchr(Alphabet, Character) - Alphabet);
}

static void
EncodeName(const char *Name, PWSTR Encoded)
{
    *Encoded++ = 0x4840;
    for (; *Name; Name++)
    {
        ULONG Value = EncodeCharacter(*Name);

        if (Name[1])
            *Encoded++ = (WCHAR)(0x3800 + Value + (EncodeCharacter(*++Name) << 6));
        else
            *Encoded++ = (WCHAR)(0x4800 + Value);
    }
    *Encoded = 0;
}

static BOOL
WriteTable(IStorage *Storage, const char *Name, const void *Data, ULONG Size)
{
    WCHAR Encoded[32];
    IStream *Stream;
    HRESULT hr;

    EncodeName(Name, Encoded);
    hr = IStorage_CreateStream(Storage, Encoded, STGM_WRITE | STGM_SHARE_EXCLUSIVE, 0, 0, &Stream);
    if (FAILED(hr))
        return FALSE;
    hr = IStream_Write(Stream, Data, Size, NULL);
    IStream_Release(Stream);
    return SUCCEEDED(hr);
}

static BOOL
CreateTransform(PCWSTR Path, const char *Name, const char *Value)
{
    static const CLSID TransformClass = { 0xc1082, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
    USHORT Pool[] = { 1252, 0, (USHORT)strlen(Name), 2, (USHORT)strlen(Value), 1 };
    static const USHORT Property[] = { 2, 1, 2 };
    IStorage *Storage;
    char Data[64];
    BOOL Result;

    StringCchPrintfA(Data, ARRAYSIZE(Data), "%s%s", Name, Value);
    if (FAILED(StgCreateDocfile(Path, STGM_CREATE | STGM_READWRITE | STGM_DIRECT | STGM_SHARE_EXCLUSIVE, 0, &Storage)))
        return FALSE;
    Result = SUCCEEDED(IStorage_SetClass(Storage, &TransformClass)) &&
             WriteTable(Storage, "_StringPool", Pool, sizeof(Pool)) &&
             WriteTable(Storage, "_StringData", Data, (ULONG)strlen(Data)) &&
             WriteTable(Storage, "Property", Property, sizeof(Property));
    IStorage_Release(Storage);
    return Result;
}

static BOOL
DamageTransform(PCWSTR Path, BOOL Class)
{
    static const CLSID NoClass;
    WCHAR Encoded[32];
    IStorage *Storage;
    BOOL Result;

    if (FAILED(StgOpenStorage(Path, NULL, STGM_READWRITE | STGM_DIRECT | STGM_SHARE_EXCLUSIVE, NULL, 0, &Storage)))
        return FALSE;
    EncodeName("_StringPool", Encoded);
    Result = SUCCEEDED(Class ? IStorage_SetClass(Storage, &NoClass) : IStorage_DestroyElement(Storage, Encoded));
    IStorage_Release(Storage);
    return Result;
}

static BOOL
EmbedTransform(PCWSTR Package, PCWSTR Transform)
{
    MSIHANDLE Database, Record;
    BOOL Result;

    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_TRANSACT, &Database) != ERROR_SUCCESS)
        return FALSE;
    Record = MsiCreateRecord(1);
    Result = MsiRecordSetStreamW(Record, 1, Transform) == ERROR_SUCCESS &&
             RunQuery(Database, L"INSERT INTO `_Storages` (`Name`, `Data`) VALUES ('t.mst', ?)", Record) == ERROR_SUCCESS &&
             MsiDatabaseCommit(Database) == ERROR_SUCCESS;
    MsiCloseHandle(Record);
    MsiCloseHandle(Database);
    return Result;
}

static BOOL
CheckTransform_(int Line, PCWSTR Base, PCWSTR Package, PCWSTR Transform, UINT Expected)
{
    WCHAR Text[2 * MAX_PATH];
    UINT Result;

    if (!CopyFileW(Base, Package, FALSE) || !EmbedTransform(Package, Transform))
    {
        ok_(__FILE__, Line)(FALSE, "Cannot embed the transform\n");
        return FALSE;
    }
    Result = MsiInstallProductW(Package, L"TRANSFORMS=:t.mst");
    ok_(__FILE__, Line)(Result == Expected, "embedded: %u, expected %u\n", Result, Expected);
    StringCchPrintfW(Text, ARRAYSIZE(Text), L"TRANSFORMS=\"%ls\"", Transform);
    Result = MsiInstallProductW(Base, Text);
    ok_(__FILE__, Line)(Result == Expected, "external: %u, expected %u\n", Result, Expected);
    return TRUE;
}
#define CheckTransform(Expected) CheckTransform_(__LINE__, Base, Package, Transform, Expected)

static BOOL
CreateSignedTransform(PCWSTR Path, const char *Name, const char *Value, PCWSTR Template, PCWSTR Revision, INT Flags)
{
    BOOL Result = CreateTransform(Path, Name, Value) && SetSummary(Path, Template, Revision, Flags, TRUE);

    if (!Result)
        ok(FALSE, "Cannot create the transform\n");
    return Result;
}

static BOOL
TestValidation(PCWSTR Base, PCWSTR Package, PCWSTR Transform)
{
    WCHAR Text[2 * MAX_PATH];
    BOOL Result = TRUE;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Cases) && Result; Index++)
    {
        const TRANSFORM_CASE *Case = &Cases[Index];

        winetest_push_context("case %lu", Index);
        if (Case->Product)
            StringCchPrintfW(Text, ARRAYSIZE(Text), *Case->Product ? L"%ls%ls;%ls%ls;%ls" : L"", Case->Product, Case->Version,
                             Case->Product, Case->Version, Case->Upgrade);
        Result = CreateSignedTransform(Transform, "T", "1", Case->Template, Case->Product ? Text : NULL, Case->Flags) &&
                 CheckTransform(Case->Expected);
        winetest_pop_context();
    }
    return Result;
}

static BOOL
TestInvalidTransforms(PCWSTR Base, PCWSTR Package, PCWSTR Transform)
{
    static const WCHAR Revision[] = PRODUCT L"2.3.4;" PRODUCT L"2.3.4;" UPGRADE;
    BOOL Prepared;
    ULONG Index;
    UINT Result;

    Result = MsiInstallProductW(Package, L"TRANSFORMS=:missing.mst");
    ok(Result == REJECTED, "missing storage: %u\n", Result);
    Result = MsiInstallProductW(Package, L"TRANSFORMS=msi_apitest_missing.mst");
    ok(Result == REJECTED, "missing file: %u\n", Result);

    for (Index = 0; Index < 4; Index++)
    {
        winetest_push_context("invalid %lu", Index);
        if (Index < 2)
            Prepared = CreateTransform(Transform, "T", "1") && SetSummary(Transform, LANG, Revision, 0, TRUE) &&
                       DamageTransform(Transform, !Index);
        else
            Prepared = Index == 2 ? CreateTransform(Transform, "T", "1") : CopyFileW(Base, Transform, FALSE);
        if (!Prepared)
            ok(FALSE, "Cannot create the invalid transform\n");
        Prepared = Prepared && CheckTransform(REJECTED);
        winetest_pop_context();
        if (!Prepared)
            return FALSE;
    }
    return TRUE;
}

static BOOL
TestLists(PCWSTR Base, PCWSTR Transform, PCWSTR Second)
{
    static const PCWSTR Versions[] = { L"2.3.4", L"3.0.0" };
    WCHAR List[2 * MAX_PATH], Text[3 * MAX_PATH];
    ULONG Index;
    UINT Result;

    if (!CreateSignedTransform(Transform, "T", "1", LANG, L"", 0) ||
        !CreateSignedTransform(Second, "ProductVersion", "3.0.0", LANG, L"", 0))
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Lists); Index++)
    {
        StringCchPrintfW(List, ARRAYSIZE(List), Lists[Index].List, Transform);
        StringCchPrintfW(Text, ARRAYSIZE(Text), L"TRANSFORMS=\"%ls\"", List);
        Result = MsiInstallProductW(Base, Text);
        ok(Result == Lists[Index].Expected, "'%ls': %u, expected %u\n", List, Result, Lists[Index].Expected);
    }

    StringCchPrintfW(Text, ARRAYSIZE(Text), L"TRANSFORMS=\"%ls;%ls\"", Second, Transform);
    for (Index = 0; Index < ARRAYSIZE(Versions); Index++)
    {
        StringCchPrintfW(List, ARRAYSIZE(List), PRODUCT L"%ls;" PRODUCT L"%ls;" UPGRADE, Versions[Index], Versions[Index]);
        if (!CreateSignedTransform(Transform, "T", "1", LANG, List, VALIDATE(UPDATE | EQUAL)))
            return FALSE;
        Result = MsiInstallProductW(Base, Text);
        ok(Result == (Index ? REJECTED : APPLIED), "second transform for %ls: %u\n", Versions[Index], Result);
    }
    return TRUE;
}

static BOOL
TestLanguages(PCWSTR Base, PCWSTR Package, PCWSTR Transform)
{
    static const struct { PCWSTR Package, Transform; UINT Expected; } Languages[] =
    {
        { L"Intel;0", L"Intel;0", APPLIED },
        { L"Intel;0", LANG, REJECTED },
        { L"Intel;1033,1036", LANG, APPLIED },
        { L"Intel;1033,1036", L"Intel;1036", REJECTED },
        { L"Intel;", L"Intel;0", APPLIED },
    };
    BOOL Result = TRUE;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Languages) && Result; Index++)
    {
        winetest_push_context("language %lu", Index);
        Result = CreatePackage(Base, Languages[Index].Package, FALSE);
        if (!Result)
            ok(FALSE, "Cannot create the package\n");
        else
            ok(MsiInstallProductW(Base, NULL) == ERROR_SUCCESS, "no transform\n");
        Result = Result && CreateSignedTransform(Transform, "T", "1", Languages[Index].Transform, L"",
                                                 VALIDATE(MSITRANSFORM_VALIDATE_LANGUAGE)) &&
                 CheckTransform(Languages[Index].Expected);
        winetest_pop_context();
    }
    return Result;
}

static void
TestInstalledProduct(PCWSTR Base, PCWSTR Transform)
{
    static const PCWSTR Transforms[] = { L":missing.mst", L"missing.mst", L"msi_apitest.mst" };
    static const PCWSTR Commands[] = { L"", L"REINSTALL=ALL ", L"REMOVE=ALL " };
    WCHAR Text[MAX_PATH];
    ULONG Index, Command;
    UINT Result;

    if (!CreatePackage(Base, LANG, TRUE) ||
        !CreateTransform(Transform, "T", "1") ||
        !SetSummary(Transform, LANG, OTHER L"2.3.4;" OTHER L"2.3.4;", VALIDATE(MSITRANSFORM_VALIDATE_PRODUCT), TRUE))
    {
        ok(FALSE, "Cannot create the package and its transform\n");
        return;
    }
    Result = MsiInstallProductW(Base, L"TRANSFORMS=msi_apitest.mst");
    ok(Result == REJECTED, "rejected transform: %u\n", Result);
    ok(MsiQueryProductStateW(PRODUCT) == INSTALLSTATE_UNKNOWN, "the product is installed\n");

    for (Index = 0; Index < ARRAYSIZE(Transforms); Index++)
    {
        winetest_push_context("%ls", Transforms[Index]);
        for (Command = 0; Command <= ARRAYSIZE(Commands); Command++)
        {
            if (MsiQueryProductStateW(PRODUCT) != INSTALLSTATE_DEFAULT)
            {
                Result = MsiInstallProductW(Base, NULL);
                if (Result != ERROR_SUCCESS || MsiQueryProductStateW(PRODUCT) != INSTALLSTATE_DEFAULT)
                {
                    ok(FALSE, "Cannot install the product, error %u\n", Result);
                    winetest_pop_context();
                    return;
                }
            }
            StringCchPrintfW(Text, ARRAYSIZE(Text), L"%lsTRANSFORMS=%ls",
                             Command < ARRAYSIZE(Commands) ? Commands[Command] : L"", Transforms[Index]);
            if (Command < ARRAYSIZE(Commands))
                Result = MsiInstallProductW(Base, Text);
            else
                Result = MsiConfigureProductExW(PRODUCT, 0, INSTALLSTATE_ABSENT, Text);
            ok(Result == ERROR_SUCCESS, "installed product, command %lu: %u\n", Command, Result);
            ok(MsiQueryProductStateW(PRODUCT) == (Command < 2 ? INSTALLSTATE_DEFAULT : INSTALLSTATE_UNKNOWN),
               "installed product, command %lu: state %d\n", Command, MsiQueryProductStateW(PRODUCT));
        }
        winetest_pop_context();
    }
}

static void
RemoveFiles(PCWSTR Directory)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls*", Directory);
    Find = FindFirstFileW(Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (SUCCEEDED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls%ls", Directory, Data.cFileName)))
            DeleteFileW(Path);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

START_TEST(transform)
{
    WCHAR Directory[MAX_PATH], Base[MAX_PATH], Package[MAX_PATH], Transform[MAX_PATH], Second[MAX_PATH];
    INSTALLUILEVEL Level;
    DWORD Length;
    UINT Result;

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    if (!Length || Length >= ARRAYSIZE(Directory) ||
        FAILED(StringCchPrintfW(Directory + Length, ARRAYSIZE(Directory) - Length, L"msi_transform%lu\\", GetCurrentProcessId())) ||
        FAILED(StringCchPrintfW(Base, ARRAYSIZE(Base), L"%lsbase.msi", Directory)) ||
        FAILED(StringCchPrintfW(Package, ARRAYSIZE(Package), L"%lsembedded.msi", Directory)) ||
        FAILED(StringCchPrintfW(Transform, ARRAYSIZE(Transform), L"%lsmsi_apitest.mst", Directory)) ||
        FAILED(StringCchPrintfW(Second, ARRAYSIZE(Second), L"%lssecond.mst", Directory)) ||
        !CreateDirectoryW(Directory, NULL) || !SetEnvironmentVariableW(L"TMP", Directory))
    {
        ok(FALSE, "Cannot create the directory, error %lu\n", GetLastError());
        return;
    }
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    MsiConfigureProductW(PRODUCT, 0, INSTALLSTATE_ABSENT);
    if (!CreatePackage(Base, LANG, FALSE))
    {
        ok(FALSE, "Cannot create the package\n");
        goto Cleanup;
    }
    Result = MsiInstallProductW(Base, NULL);
    ok(Result == ERROR_SUCCESS, "Cannot install without a transform, error %u\n", Result);
    if (Result == ERROR_SUCCESS && TestValidation(Base, Package, Transform) &&
        TestInvalidTransforms(Base, Package, Transform) && TestLists(Base, Transform, Second) && TestLanguages(Base, Package, Transform))
        TestInstalledProduct(Base, Transform);

Cleanup:
    MsiConfigureProductW(PRODUCT, 0, INSTALLSTATE_ABSENT);
    MsiSetInternalUI(Level, NULL);
    RemoveFiles(Directory);
    ok(RemoveDirectoryW(Directory), "Cannot remove the directory, error %lu\n", GetLastError());
}
