/*
 * PROJECT:     LiberNT crypt32 tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registry store cache visibility and change notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wine/test.h>
#include <winreg.h>
#include <wincrypt.h>

static BOOL
PrepareKey(HKEY Key, PCCERT_CONTEXT Certificate)
{
    static const char * const Names[] = {"Certificates", "CRLs", "CTLs"};
    BYTE Hash[20];
    char Name[sizeof("Certificates\\") + 2 * sizeof(Hash)];
    DWORD Size = sizeof(Hash), i;
    HKEY SubKey;
    LONG Status;

    for (i = 0; i < ARRAY_SIZE(Names); ++i)
    {
        Status = RegCreateKeyExA(Key, Names[i], 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &SubKey, NULL);
        if (Status)
            return FALSE;
        RegCloseKey(SubKey);
    }
    if (!CertGetCertificateContextProperty(Certificate, CERT_HASH_PROP_ID, Hash, &Size) || Size != sizeof(Hash))
        return FALSE;
    strcpy(Name, "Certificates\\");
    for (i = 0; i < Size; ++i)
        sprintf(Name + sizeof("Certificates\\") - 1 + 2 * i, "%02X", Hash[i]);
    Status = RegCreateKeyExA(Key, Name, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &SubKey, NULL);
    if (Status)
        return FALSE;
    RegCloseKey(SubKey);
    return TRUE;
}

static void
CheckVisible(HCERTSTORE Store, PCCERT_CONTEXT Certificate, BOOL Present, BOOL Find, const char *Step)
{
    PCCERT_CONTEXT Found;
    DWORD Error;

    SetLastError(0xdeadbeef);
    if (Find)
        Found = CertFindCertificateInStore(Store, X509_ASN_ENCODING, 0, CERT_FIND_ANY, NULL, NULL);
    else
        Found = CertEnumCertificatesInStore(Store, NULL);
    Error = GetLastError();
    ok(!!Found == Present, "%s: expected present %d, got %p, error %lx\n", Step, Present, Found, Error);
    if (!Found)
        ok(Error == CRYPT_E_NOT_FOUND, "%s: error %lx\n", Step, Error);
    else
    {
        ok(Found->cbCertEncoded == Certificate->cbCertEncoded &&
           !memcmp(Found->pbCertEncoded, Certificate->pbCertEncoded, Found->cbCertEncoded), "%s: wrong data\n", Step);
        Found = CertEnumCertificatesInStore(Store, Found);
        ok(!Found, "%s: unexpected second certificate\n", Step);
        CertFreeCertificateContext(Found);
    }
}

static void
CheckFlags(HKEY Key, HANDLE Event)
{
    static const DWORD Flags[] = {0, CERT_STORE_CTRL_INHIBIT_DUPLICATE_HANDLE_FLAG, 0x80000000};
    DWORD i;

    for (i = 0; i < ARRAY_SIZE(Flags); ++i)
    {
        HCERTSTORE Store = CertOpenStore(CERT_STORE_PROV_REG, 0, 0, 0, Key);
        BOOL Result;
        DWORD Error;

        ok(Store != NULL, "flags store failed %lx\n", GetLastError());
        if (!Store)
            continue;
        SetLastError(0xdeadbeef);
        Result = CertControlStore(Store, Flags[i], CERT_STORE_CTRL_AUTO_RESYNC, NULL);
        Error = GetLastError();
        ok(Result && Error == CRYPT_E_NOT_FOUND, "flags %lx: auto returned error %lx\n", Flags[i], Error);
        ok(CertControlStore(Store, Flags[i], CERT_STORE_CTRL_AUTO_RESYNC, &Event), "flags %lx: auto event failed %lx\n", Flags[i], GetLastError());
        Result = CertControlStore(Store, Flags[i], CERT_STORE_CTRL_NOTIFY_CHANGE, &Event);
        ok(Result, "flags %lx: notify failed %lx\n", Flags[i], GetLastError());
        if (Result)
        {
            ok(CertControlStore(Store, Flags[i], CERT_STORE_CTRL_RESYNC, &Event), "flags %lx: resync failed %lx\n", Flags[i], GetLastError());
            ok(CertControlStore(Store, 0, CERT_STORE_CTRL_CANCEL_NOTIFY, &Event), "flags %lx: cancel failed %lx\n", Flags[i], GetLastError());
        }
        CertCloseStore(Store, 0);
    }
}

static void
CheckStores(HKEY Key, PCCERT_CONTEXT Certificate, HANDLE Event)
{
    HCERTSTORE Writer = CertOpenStore(CERT_STORE_PROV_REG, 0, 0, 0, Key);
    HCERTSTORE Manual = CertOpenStore(CERT_STORE_PROV_REG, 0, 0, 0, Key);
    HCERTSTORE Auto = CertOpenStore(CERT_STORE_PROV_REG, 0, 0, 0, Key);
    HCERTSTORE Both = CertOpenStore(CERT_STORE_PROV_REG, 0, 0, 0, Key);
    PCCERT_CONTEXT Added = NULL;
    BOOL Notify, Rearmed, Result;

    ok(Writer && Manual && Auto && Both, "CertOpenStore failed %lu\n", GetLastError());
    if (Writer && Manual && Auto && Both)
    {
        CheckVisible(Auto, Certificate, FALSE, FALSE, "initial");
        ok(CertControlStore(Auto, 0, CERT_STORE_CTRL_AUTO_RESYNC, NULL), "auto failed %lu\n", GetLastError());
        ok(CertControlStore(Auto, 0, CERT_STORE_CTRL_AUTO_RESYNC, NULL), "repeat failed %lu\n", GetLastError());
        ok(CertControlStore(Both, 0, CERT_STORE_CTRL_AUTO_RESYNC, NULL), "auto with notify failed %lu\n", GetLastError());
        Notify = CertControlStore(Both, 0, CERT_STORE_CTRL_NOTIFY_CHANGE, &Event);
        ok(Notify, "notify failed %lu\n", GetLastError());
        ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "premature notification\n");
        Result = CertAddCertificateContextToStore(Writer, Certificate, CERT_STORE_ADD_ALWAYS, &Added);
        ok(Result, "add failed %lx\n", GetLastError());
        if (Result)
        {
            Result = CertControlStore(Writer, 0, CERT_STORE_CTRL_COMMIT, NULL);
            ok(Result, "commit failed %lx\n", GetLastError());
            if (Result && Notify)
                ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "missing add event\n");
            CheckVisible(Manual, Certificate, FALSE, TRUE, "cached after add");
            CheckVisible(Auto, Certificate, TRUE, FALSE, "auto enum after add");
            CheckVisible(Both, Certificate, TRUE, TRUE, "auto find after add");
            ok(CertControlStore(Manual, 0, CERT_STORE_CTRL_RESYNC, NULL), "resync failed %lu\n", GetLastError());
            CheckVisible(Manual, Certificate, TRUE, FALSE, "manual after add");
            ResetEvent(Event);
            Rearmed = CertControlStore(Both, 0, CERT_STORE_CTRL_RESYNC, &Event);
            ok(Rearmed, "rearm failed %lu\n", GetLastError());
            Result = CertDeleteCertificateFromStore(Added);
            ok(Result, "delete failed %lx\n", GetLastError());
            Result = Result && CertControlStore(Writer, 0, CERT_STORE_CTRL_COMMIT, NULL);
            ok(Result, "delete commit failed %lx\n", GetLastError());
            if (Result && Rearmed)
                ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "missing delete event\n");
            CheckVisible(Manual, Certificate, TRUE, FALSE, "cached after delete");
            CheckVisible(Auto, Certificate, FALSE, TRUE, "auto find after delete");
            CheckVisible(Both, Certificate, FALSE, FALSE, "auto enum after delete");
            ok(CertControlStore(Manual, 0, CERT_STORE_CTRL_RESYNC, NULL), "delete resync failed %lu\n", GetLastError());
            CheckVisible(Manual, Certificate, FALSE, FALSE, "manual after delete");
        }
        if (Notify)
            ok(CertControlStore(Both, 0, CERT_STORE_CTRL_CANCEL_NOTIFY, &Event), "cancel failed %lu\n", GetLastError());
    }
    if (Both)
        CertCloseStore(Both, 0);
    if (Auto)
        CertCloseStore(Auto, 0);
    if (Manual)
        CertCloseStore(Manual, 0);
    if (Writer)
        CertCloseStore(Writer, 0);
}

void
TestRegistryControl(const BYTE *Encoded, DWORD Length)
{
    PCCERT_CONTEXT Certificate = CertCreateCertificateContext(X509_ASN_ENCODING, Encoded, Length);
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    char Name[64];
    DWORD Disposition;
    HKEY Key;
    LONG Status;

    sprintf(Name, "Software\\LiberNTRegistryControl%lu", GetCurrentProcessId());
    Status = RegCreateKeyExA(HKEY_CURRENT_USER, Name, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, &Disposition);
    ok(!Status && Disposition == REG_CREATED_NEW_KEY, "new volatile key failed %ld\n", Status);
    ok(Certificate && Event, "setup failed %lx\n", GetLastError());
    if (!Status)
    {
        if (Disposition == REG_CREATED_NEW_KEY && Certificate && Event)
        {
            BOOL Ready = PrepareKey(Key, Certificate);
            ok(Ready, "volatile store setup failed %lu\n", GetLastError());
            if (Ready)
            {
                CheckFlags(Key, Event);
                ResetEvent(Event);
                CheckStores(Key, Certificate, Event);
            }
        }
        RegCloseKey(Key);
        if (Disposition == REG_CREATED_NEW_KEY)
        {
            Status = RegDeleteTreeA(HKEY_CURRENT_USER, Name);
            ok(!Status, "key cleanup failed %ld\n", Status);
        }
    }
    CertFreeCertificateContext(Certificate);
    if (Event)
        CloseHandle(Event);
}
