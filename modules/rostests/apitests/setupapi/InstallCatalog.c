/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test installing a driver catalog directly and through SetupCopyOEMInf
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <mscat.h>
#include <softpub.h>
#include <setupapi.h>
#include <wine/test.h>

typedef DWORD (WINAPI *PFN_INSTALL_CATALOG)(LPCWSTR, LPCWSTR, LPWSTR);

static const CHAR PackageInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/13/2026,1.0.0.0\r\n"
    "CatalogFile=lntcatonly.cat\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_CATALOG_ONLY_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_CATALOG_ONLY_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_CATALOG_ONLY_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Dev=\"LiberNT catalog only test device\"\r\n";

static BOOL
WriteCatalog(const WCHAR *Path)
{
    static CHAR ListOid[] = "1.3.6.1.4.1.311.12.1.1";
    static CHAR MemberOid[] = "1.3.6.1.4.1.311.12.1.2";
    LPSTR Usage = ListOid;
    CMSG_SIGNED_ENCODE_INFO Sign = { sizeof(Sign) };
    CTL_INFO Info = { CTL_V1 };
    BYTE Buffer[1024];
    DWORD Size = sizeof(Buffer), Written = 0;
    HANDLE File;

    Info.SubjectUsage.cUsageIdentifier = 1;
    Info.SubjectUsage.rgpszUsageIdentifier = &Usage;
    Info.SubjectAlgorithm.pszObjId = MemberOid;
    GetSystemTimeAsFileTime(&Info.ThisUpdate);
    if (!CryptMsgEncodeAndSignCTL(PKCS_7_ASN_ENCODING | X509_ASN_ENCODING, &Info, &Sign, 0, Buffer, &Size))
        return FALSE;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Buffer, Size, &Written, NULL);
    CloseHandle(File);
    return Written == Size;
}

static const WCHAR SignerContainer[] = L"lnt_installcatalog_signer";

static BOOL
EncodeObject(LPCSTR Type, const void *Info, CRYPT_DATA_BLOB *Blob)
{
    Blob->cbData = 0;
    Blob->pbData = NULL;
    if (!CryptEncodeObject(X509_ASN_ENCODING, Type, Info, NULL, &Blob->cbData))
        return FALSE;
    Blob->pbData = HeapAlloc(GetProcessHeap(), 0, Blob->cbData);
    return Blob->pbData && CryptEncodeObject(X509_ASN_ENCODING, Type, Info, Blob->pbData, &Blob->cbData);
}

static VOID
FreeBlobs(CRYPT_DATA_BLOB *Blobs, DWORD Count)
{
    DWORD i;

    for (i = 0; i < Count; i++)
        HeapFree(GetProcessHeap(), 0, Blobs[i].pbData);
}

static BOOL
SetSignerTrust(PCCERT_CONTEXT Cert, BOOL Trust)
{
    static const WCHAR *Stores[] = { L"Root", L"TrustedPublisher" };
    PCCERT_CONTEXT Found;
    HCERTSTORE Store;
    BOOL Ret = TRUE;
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Stores); i++)
    {
        Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, Stores[i]);
        if (!Store)
        {
            Ret = FALSE;
            continue;
        }
        if (Trust)
        {
            Ret = CertAddCertificateContextToStore(Store, Cert, CERT_STORE_ADD_REPLACE_EXISTING, NULL) && Ret;
        }
        else
        {
            Found = CertFindCertificateInStore(Store, X509_ASN_ENCODING, 0, CERT_FIND_EXISTING, Cert, NULL);
            if (Found)
                Ret = CertDeleteCertificateFromStore(Found) && Ret;
        }
        CertCloseStore(Store, 0);
    }
    return Ret;
}

static PCCERT_CONTEXT
CreateSigner(HCRYPTPROV *Prov)
{
    static CHAR CodeSigning[] = szOID_PKIX_KP_CODE_SIGNING;
    LPSTR Usage = CodeSigning;
    CERT_ENHKEY_USAGE KeyUsage = { 1, &Usage };
    CRYPT_KEY_PROV_INFO KeyInfo = { (LPWSTR)SignerContainer, (LPWSTR)MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, 0, 0,
                                    NULL, AT_SIGNATURE };
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = { (LPSTR)szOID_RSA_SHA256RSA };
    CERT_EXTENSION Extension = { (LPSTR)szOID_ENHANCED_KEY_USAGE, FALSE };
    CERT_EXTENSIONS Extensions = { 1, &Extension };
    CERT_NAME_BLOB Subject;
    PCCERT_CONTEXT Cert;
    BYTE Name[128];
    HCRYPTKEY Key;

    CryptAcquireContextW(Prov, SignerContainer, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    if (!CryptAcquireContextW(Prov, SignerContainer, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET))
        return NULL;
    if (!CryptGenKey(*Prov, AT_SIGNATURE, 2048 << 16, &Key))
        return NULL;
    CryptDestroyKey(Key);

    Subject.cbData = sizeof(Name);
    Subject.pbData = Name;
    if (!CertStrToNameW(X509_ASN_ENCODING, L"CN=LiberNT catalog test", CERT_X500_NAME_STR, NULL, Name, &Subject.cbData,
                        NULL))
        return NULL;
    if (!EncodeObject(X509_ENHANCED_KEY_USAGE, &KeyUsage, &Extension.Value))
        return NULL;
    Cert = CertCreateSelfSignCertificate(*Prov, &Subject, 0, &KeyInfo, &Algorithm, NULL, NULL, &Extensions);
    FreeBlobs(&Extension.Value, 1);
    return Cert;
}

static VOID
DeleteSigner(HCRYPTPROV Prov, PCCERT_CONTEXT Cert)
{
    HCRYPTPROV Deleted;

    if (Cert)
    {
        SetSignerTrust(Cert, FALSE);
        CertFreeCertificateContext(Cert);
    }
    if (Prov)
        CryptReleaseContext(Prov, 0);
    CryptAcquireContextW(&Deleted, SignerContainer, MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_DELETEKEYSET);
}

static BOOL
WriteSignedCatalog(const WCHAR *Path, const WCHAR *MemberName, HCRYPTPROV Prov, PCCERT_CONTEXT Cert)
{
    static CHAR ListOid[] = szOID_CATALOG_LIST;
    static const WCHAR HexDigits[] = L"0123456789ABCDEF";
    LPSTR Usage = ListOid;
    BYTE Hash[20];
    WCHAR Tag[ARRAYSIZE(Hash) * 2 + 1], Version[] = L"2:10.0";
    DWORD HashSize = sizeof(Hash), Size = 0, Written = 0, i;
    HCRYPTHASH Hasher;
    SPC_LINK Link = { SPC_FILE_LINK_CHOICE };
    SPC_INDIRECT_DATA_CONTENT Indirect = { { (LPSTR)SPC_CAB_DATA_OBJID } };
    CAT_MEMBERINFO MemberInfo = { (LPWSTR)L"{DE351A42-8E59-11D0-8C47-00C04FC295EE}", 0x200 };
    CAT_NAMEVALUE FileName = { (LPWSTR)L"File", 0x10010001 }, OsAttr = { (LPWSTR)L"OSAttr", 0x10010001 };
    SPC_SP_OPUS_INFO Opus = { NULL };
    CRYPT_DATA_BLOB Blobs[6] = { { 0 } };
    CRYPT_ATTRIBUTE MemberAttributes[4], SignerAttribute;
    CERT_EXTENSION CatalogAttribute = { (LPSTR)CAT_NAMEVALUE_OBJID, FALSE };
    CTL_ENTRY Entry;
    CTL_INFO Info = { CTL_V1 };
    CMSG_SIGNER_ENCODE_INFO Signer = { sizeof(Signer) };
    CMSG_SIGNED_ENCODE_INFO Sign = { sizeof(Sign) };
    CERT_BLOB CertBlob = { Cert->cbCertEncoded, Cert->pbCertEncoded };
    BYTE *Buffer = NULL;
    HANDLE File;
    BOOL Ret = FALSE;

    if (!CryptCreateHash(Prov, CALG_SHA1, 0, 0, &Hasher))
        return FALSE;
    if (CryptHashData(Hasher, (const BYTE *)PackageInf, sizeof(PackageInf) - 1, 0))
        Ret = CryptGetHashParam(Hasher, HP_HASHVAL, Hash, &HashSize, 0);
    CryptDestroyHash(Hasher);
    if (!Ret || HashSize != sizeof(Hash))
        return FALSE;
    for (i = 0; i < HashSize; i++)
    {
        Tag[i * 2] = HexDigits[Hash[i] >> 4];
        Tag[i * 2 + 1] = HexDigits[Hash[i] & 15];
    }
    Tag[HashSize * 2] = UNICODE_NULL;

    Link.pwszFile = (LPWSTR)L"";
    Indirect.DigestAlgorithm.pszObjId = (LPSTR)szOID_OIWSEC_sha1;
    Indirect.Digest.cbData = HashSize;
    Indirect.Digest.pbData = Hash;
    FileName.Value.cbData = (lstrlenW(MemberName) + 1) * sizeof(WCHAR);
    FileName.Value.pbData = (BYTE *)MemberName;
    OsAttr.Value.cbData = sizeof(Version);
    OsAttr.Value.pbData = (BYTE *)Version;
    Ret = EncodeObject(SPC_LINK_STRUCT, &Link, &Blobs[0]);
    if (Ret)
    {
        Indirect.Data.Value = Blobs[0];
        Ret = EncodeObject(SPC_INDIRECT_DATA_CONTENT_STRUCT, &Indirect, &Blobs[1]) &&
              EncodeObject(CAT_MEMBERINFO_STRUCT, &MemberInfo, &Blobs[2]) &&
              EncodeObject(CAT_NAMEVALUE_STRUCT, &FileName, &Blobs[3]) &&
              EncodeObject(CAT_NAMEVALUE_STRUCT, &OsAttr, &Blobs[4]) &&
              EncodeObject(SPC_SP_OPUS_INFO_STRUCT, &Opus, &Blobs[5]);
    }
    if (!Ret)
    {
        FreeBlobs(Blobs, ARRAYSIZE(Blobs));
        return FALSE;
    }

    MemberAttributes[0].pszObjId = (LPSTR)SPC_INDIRECT_DATA_OBJID;
    MemberAttributes[0].rgValue = &Blobs[1];
    MemberAttributes[1].pszObjId = (LPSTR)CAT_MEMBERINFO_OBJID;
    MemberAttributes[1].rgValue = &Blobs[2];
    MemberAttributes[2].pszObjId = (LPSTR)CAT_NAMEVALUE_OBJID;
    MemberAttributes[2].rgValue = &Blobs[3];
    MemberAttributes[3].pszObjId = (LPSTR)CAT_NAMEVALUE_OBJID;
    MemberAttributes[3].rgValue = &Blobs[4];
    for (i = 0; i < ARRAYSIZE(MemberAttributes); i++)
        MemberAttributes[i].cValue = 1;
    Entry.SubjectIdentifier.cbData = sizeof(Tag);
    Entry.SubjectIdentifier.pbData = (BYTE *)Tag;
    Entry.cAttribute = ARRAYSIZE(MemberAttributes);
    Entry.rgAttribute = MemberAttributes;
    CatalogAttribute.Value = Blobs[4];

    Info.SubjectUsage.cUsageIdentifier = 1;
    Info.SubjectUsage.rgpszUsageIdentifier = &Usage;
    Info.SubjectAlgorithm.pszObjId = (LPSTR)szOID_CATALOG_LIST_MEMBER;
    GetSystemTimeAsFileTime(&Info.ThisUpdate);
    Info.cCTLEntry = 1;
    Info.rgCTLEntry = &Entry;
    Info.cExtension = 1;
    Info.rgExtension = &CatalogAttribute;

    SignerAttribute.pszObjId = (LPSTR)SPC_SP_OPUS_INFO_OBJID;
    SignerAttribute.cValue = 1;
    SignerAttribute.rgValue = &Blobs[5];
    Signer.pCertInfo = Cert->pCertInfo;
    Signer.hCryptProv = Prov;
    Signer.dwKeySpec = AT_SIGNATURE;
    Signer.HashAlgorithm.pszObjId = (LPSTR)szOID_NIST_sha256;
    Signer.cAuthAttr = 1;
    Signer.rgAuthAttr = &SignerAttribute;
    Sign.cSigners = 1;
    Sign.rgSigners = &Signer;
    Sign.cCertEncoded = 1;
    Sign.rgCertEncoded = &CertBlob;

    Ret = CryptMsgEncodeAndSignCTL(PKCS_7_ASN_ENCODING | X509_ASN_ENCODING, &Info, &Sign, 0, NULL, &Size);
    if (Ret)
        Ret = (Buffer = HeapAlloc(GetProcessHeap(), 0, Size)) != NULL;
    if (Ret)
        Ret = CryptMsgEncodeAndSignCTL(PKCS_7_ASN_ENCODING | X509_ASN_ENCODING, &Info, &Sign, 0, Buffer, &Size);
    if (Ret)
    {
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        Ret = File != INVALID_HANDLE_VALUE;
        if (Ret)
        {
            Ret = WriteFile(File, Buffer, Size, &Written, NULL) && Written == Size;
            CloseHandle(File);
        }
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    FreeBlobs(Blobs, ARRAYSIZE(Blobs));
    return Ret;
}

static VOID
GetCatalogPath(WCHAR *Path, const WCHAR *Name)
{
    GetSystemWindowsDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\system32\\CatRoot\\{F750E6C3-38EE-11D1-85E5-00C04FC295EE}\\");
    lstrcatW(Path, Name);
}

static HKEY
OpenDatabasePackage(const WCHAR *PublishedName, WCHAR Package[MAX_PATH])
{
    WCHAR Path[MAX_PATH * 2];
    DWORD Size = MAX_PATH * sizeof(*Package);
    HKEY Key;

    Package[0] = UNICODE_NULL;
    wsprintfW(Path, L"SYSTEM\\DriverDatabase\\DriverInfFiles\\%s", PublishedName);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"Active", RRF_RT_REG_SZ, NULL, Package, &Size) != ERROR_SUCCESS)
        return NULL;
    wsprintfW(Path, L"SYSTEM\\DriverDatabase\\DriverPackages\\%s", Package);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return NULL;
    return Key;
}

static VOID
TestCopyOEMInf(DWORD CopyStyle, const char *Stage)
{
    WCHAR Dir[MAX_PATH], Inf[MAX_PATH], Catalog[MAX_PATH], Published[MAX_PATH] = L"", Name[MAX_PATH], Installed[MAX_PATH];
    WCHAR FirstName[MAX_PATH] = L"", FirstId[MAX_PATH] = L"", Id[MAX_PATH];
    WCHAR *Component = NULL;
    DWORD Written = 0, Pass;
    FILETIME Recorded = { 0 }, Current;
    HKEY Package = NULL, Key;
    LONG Error;
    HCRYPTPROV Prov = 0;
    PCCERT_CONTEXT Signer;
    HANDLE File;
    BOOL Ret, Expected;

    Signer = CreateSigner(&Prov);
    ok(Signer != NULL, "%s: the signer was not created, error 0x%lx\n", Stage, GetLastError());
    if (!Signer)
    {
        DeleteSigner(Prov, NULL);
        return;
    }
    ok(SetSignerTrust(Signer, TRUE), "%s: the signer is not trusted, error 0x%lx\n", Stage, GetLastError());

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntcatonly");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Inf, L"%s\\lntcatonly.inf", Dir);
    wsprintfW(Catalog, L"%s\\lntcatonly.cat", Dir);

    File = CreateFileW(Inf, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The INF was not created, error %lu\n", GetLastError());
    WriteFile(File, PackageInf, sizeof(PackageInf) - 1, &Written, NULL);
    CloseHandle(File);
    ok(WriteSignedCatalog(Catalog, L"lntcatonly.inf", Prov, Signer), "%s: the catalog was not written, error 0x%lx\n",
       Stage, GetLastError());

    for (Pass = 0; Pass < 2; Pass++)
    {
        Published[0] = UNICODE_NULL;
        Component = NULL;
        Ret = SetupCopyOEMInfW(Inf, NULL, SPOST_NONE, CopyStyle, Published, ARRAYSIZE(Published), NULL, &Component);
        ok(Ret, "%s pass %lu: SetupCopyOEMInfW failed, error 0x%lx\n", Stage, Pass, GetLastError());
        if (!Ret || !Component)
            break;
        ok(GetFileAttributesW(Published) != INVALID_FILE_ATTRIBUTES, "%s pass %lu: %s was not published\n", Stage,
           Pass, wine_dbgstr_w(Published));
        ok(GetFileAttributesW(Inf) != INVALID_FILE_ATTRIBUTES, "%s pass %lu: the source INF is gone\n", Stage, Pass);

        Key = OpenDatabasePackage(Component, Id);
        ok(Key != NULL, "%s pass %lu: %s is not in the driver database\n", Stage, Pass, wine_dbgstr_w(Component));
        if (!Pass)
        {
            Package = Key;
            lstrcpyW(FirstName, Component);
            lstrcpyW(FirstId, Id);
            Error = RegQueryInfoKeyW(Package, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &Recorded);
            ok(Error == ERROR_SUCCESS, "%s: the recorded package cannot be queried, error %ld\n", Stage, Error);
        }
        else
        {
            ok(!lstrcmpiW(Component, FirstName), "%s: published as %s, then as %s\n", Stage, wine_dbgstr_w(FirstName),
               wine_dbgstr_w(Component));
            ok(!lstrcmpiW(Id, FirstId), "%s: the active package was %s, then %s\n", Stage, wine_dbgstr_w(FirstId),
               wine_dbgstr_w(Id));
            Error = RegQueryInfoKeyW(Package, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &Current);
            ok(Error == ERROR_SUCCESS, "%s: the package was recorded again, error %ld\n", Stage, Error);
            ok(Error != ERROR_SUCCESS || !CompareFileTime(&Recorded, &Current), "%s: the package was written again\n",
               Stage);
            RegCloseKey(Key);
        }

        lstrcpyW(Name, Component);
        lstrcpyW(wcsrchr(Name, L'.'), L".cat");
        GetCatalogPath(Installed, Name);
        Expected = !Pass || (CopyStyle & SP_COPY_OEMINF_CATALOG_ONLY);
        ok((GetFileAttributesW(Installed) != INVALID_FILE_ATTRIBUTES) == Expected, "%s pass %lu: %s is %s\n", Stage,
           Pass, wine_dbgstr_w(Installed), Expected ? "not installed" : "installed again");
        SetFileAttributesW(Installed, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(Installed);
    }

    RegCloseKey(Package);
    if (FirstName[0])
        SetupUninstallOEMInfW(FirstName, SUOI_FORCEDELETE, NULL);
    if (Component && lstrcmpiW(Component, FirstName))
        SetupUninstallOEMInfW(Component, SUOI_FORCEDELETE, NULL);
    DeleteFileW(Catalog);
    DeleteFileW(Inf);
    RemoveDirectoryW(Dir);
    DeleteSigner(Prov, Signer);
}

static void
TestReplaceCatalog(const GUID *Subsystem, const WCHAR *Source, DWORD SourceAttributes)
{
    static WCHAR Name[] = L"lnt_replace.cat";
    CATALOG_INFO Info = { sizeof(Info) };
    HCATADMIN Admin;
    HCATINFO Catalog;
    HANDLE File;
    ULONG Round, Error;

    ok(CryptCATAdminAcquireContext(&Admin, Subsystem, 0), "No context, error %lu\n", GetLastError());
    for (Round = 0; Round < 3; Round++)
    {
        SetFileAttributesW(Source, SourceAttributes);
        Catalog = CryptCATAdminAddCatalog(Admin, (PWSTR)Source, Name, 0);
        ok(Catalog != NULL, "Round %lu: error %lu\n", Round, GetLastError());
        if (!Catalog)
            continue;
        ok(CryptCATCatalogInfoFromContext(Catalog, &Info, 0), "Round %lu: error %lu\n", Round, GetLastError());
        ok(GetFileAttributesW(Info.wszCatalogFile) == FILE_ATTRIBUTE_SYSTEM, "Round %lu, source 0x%lx: attributes 0x%lx\n",
           Round, SourceAttributes, GetFileAttributesW(Info.wszCatalogFile));
        CryptCATAdminReleaseCatalogContext(Admin, Catalog, 0);
    }
    File = CreateFileW(Info.wszCatalogFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The installed catalog was not opened, error %lu\n", GetLastError());
    Catalog = CryptCATAdminAddCatalog(Admin, (PWSTR)Source, Name, 0);
    Error = GetLastError();
    ok(Catalog == NULL && Error == ERROR_SHARING_VIOLATION, "Catalog in use: %p, error %lu\n", Catalog, Error);
    CloseHandle(File);
    ok(GetFileAttributesW(Info.wszCatalogFile) == FILE_ATTRIBUTE_SYSTEM, "Attributes after the refused copy 0x%lx\n",
       GetFileAttributesW(Info.wszCatalogFile));
    SetFileAttributesW(Info.wszCatalogFile, FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_READONLY);
    Catalog = CryptCATAdminAddCatalog(Admin, (PWSTR)Source, Name, 0);
    ok(Catalog != NULL, "Over a read-only system file: error %lu\n", GetLastError());
    if (Catalog)
        CryptCATAdminReleaseCatalogContext(Admin, Catalog, 0);
    ok(GetFileAttributesW(Info.wszCatalogFile) == FILE_ATTRIBUTE_SYSTEM, "Attributes 0x%lx\n",
       GetFileAttributesW(Info.wszCatalogFile));
    SetFileAttributesW(Source, FILE_ATTRIBUTE_NORMAL);
    ok(CryptCATAdminRemoveCatalog(Admin, Name, 0), "Not removed, error %lu\n", GetLastError());
    CryptCATAdminReleaseContext(Admin, 0);
}

START_TEST(InstallCatalog)
{
    static const WCHAR Name[] = L"lnt_installcatalog_test.cat";
    PFN_INSTALL_CATALOG InstallCatalog;
    WCHAR Source[MAX_PATH], Expected[MAX_PATH], Installed[MAX_PATH];
    DWORD Error;
    HANDLE File;
    static const GUID Verify = DRIVER_ACTION_VERIFY;
    static const GUID Other = { 0xdeadbeef, 0xdead, 0xbeef, { 0xde, 0xad, 0xbe, 0xef, 0xde, 0xad, 0xbe, 0xef } };

    InstallCatalog = (PFN_INSTALL_CATALOG)GetProcAddress(LoadLibraryW(L"setupapi.dll"), "pSetupInstallCatalog");
    ok(InstallCatalog != NULL, "pSetupInstallCatalog is not exported\n");
    if (!InstallCatalog)
        return;

    GetTempPathW(ARRAYSIZE(Source), Source);
    lstrcatW(Source, L"lnt_source.cat");
    ok(WriteCatalog(Source), "The catalog was not written, error 0x%lx\n", GetLastError());

    TestReplaceCatalog(&Verify, Source, FILE_ATTRIBUTE_ARCHIVE);
    TestReplaceCatalog(&Verify, Source, FILE_ATTRIBUTE_READONLY);
    TestReplaceCatalog(&Other, Source, FILE_ATTRIBUTE_ARCHIVE);
    TestReplaceCatalog(&Other, Source, FILE_ATTRIBUTE_READONLY);

    GetCatalogPath(Expected, Name);

    Error = InstallCatalog(Source, NULL, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "No name: got %lu\n", Error);

    Installed[0] = UNICODE_NULL;
    Error = InstallCatalog(Source, Name, Installed);
    ok(Error == NO_ERROR, "Install: got %lu\n", Error);
    ok(!lstrcmpiW(Installed, Expected), "Installed as %s\n", wine_dbgstr_w(Installed));
    ok(GetFileAttributesW(Expected) != INVALID_FILE_ATTRIBUTES, "%s does not exist\n", wine_dbgstr_w(Expected));
    ok(GetFileAttributesW(Expected) == FILE_ATTRIBUTE_ARCHIVE, "First install: attributes 0x%lx\n", GetFileAttributesW(Expected));

    Installed[0] = UNICODE_NULL;
    Error = InstallCatalog(Source, Name, Installed);
    ok(Error == NO_ERROR, "Second install: got %lu\n", Error);
    ok(!lstrcmpiW(Installed, Expected), "Second install as %s\n", wine_dbgstr_w(Installed));

    Error = InstallCatalog(Source, Name, NULL);
    ok(Error == NO_ERROR, "No buffer: got %lu\n", Error);
    ok(GetFileAttributesW(Expected) == FILE_ATTRIBUTE_ARCHIVE, "Attributes 0x%lx\n", GetFileAttributesW(Expected));

    File = CreateFileW(Expected, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The installed catalog was not opened, error %lu\n", GetLastError());
    Error = InstallCatalog(Source, Name, NULL);
    ok(Error == ERROR_SHARING_VIOLATION, "Catalog in use: got %lu\n", Error);
    CloseHandle(File);
    ok(GetFileAttributesW(Expected) == FILE_ATTRIBUTE_NORMAL, "Attributes after the refused copy 0x%lx\n",
       GetFileAttributesW(Expected));

    SetFileAttributesW(Expected, FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_READONLY);
    Error = InstallCatalog(Source, Name, NULL);
    ok(Error == NO_ERROR, "Over a read-only system file: got %lu\n", Error);
    ok(GetFileAttributesW(Expected) == FILE_ATTRIBUTE_ARCHIVE, "Attributes 0x%lx\n", GetFileAttributesW(Expected));

    SetFileAttributesW(Expected, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Expected);
    DeleteFileW(Source);

    TestCopyOEMInf(SP_COPY_OEMINF_CATALOG_ONLY, "catalog only");
    TestCopyOEMInf(0, "plain copy");
}
