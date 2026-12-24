/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the Remote Desktop client checks the remote computer's certificate
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <freerdp/client.h>
#include <freerdp/settings.h>
#include <wf_client.h>
#include "banner.h"
#include "certificate.h"
#include "resource.h"

#define TEST_HOST "rdpclient-test.invalid"
#define TEST_KEY L"Software\\Microsoft\\Terminal Server Client\\Servers\\rdpclient-test.invalid"

static const char CertificateA[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDJDCCAgygAwIBAgIUIXJ4akXPq0+H//QorgkVT2sKR+UwDQYJKoZIhvcNAQEL\n"
    "BQAwITEfMB0GA1UEAwwWcmRwY2xpZW50LXRlc3QuaW52YWxpZDAeFw0yNjEyMTgw\n"
    "ODIyMDhaFw0zNjEyMTUwODIyMDhaMCExHzAdBgNVBAMMFnJkcGNsaWVudC10ZXN0\n"
    "LmludmFsaWQwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDuKH/Uafqw\n"
    "XTxIjnoFsyDfllLLMnWg+TGEpGKnGDQcFD4X+lE8I0WwfyM9+KdZFZlQ4AKXqS/Z\n"
    "YH6m8IxptfYFQW7F/eOho2RaN1xmX+M63oE9r35r91SxiuNpwHfIvAjIWFgre+fy\n"
    "fXyKR9PD1010Z9KJxA0208MtiNVMoeDYDv4qRkoi66Sr+h+l0GhCAKbZB+l3nxKp\n"
    "YxX5qq9hV9Cxa+tH+7pjlG67v/sQfyD9DLWhcwxj1egM7DaGvJF37Gq0wkmELb3L\n"
    "Ucv4qv1rJanYJZSBDahG9HiTeqPfAKNKxc2QPWDS7eMFFDX3P986uTYJq4gS++A2\n"
    "SkTZ0trao0JDAgMBAAGjVDBSMB0GA1UdDgQWBBSz0ONTcTNZcGwxYmHjCkd7IK5z\n"
    "gDAPBgNVHRMBAf8EBTADAQH/MBMGA1UdJQQMMAoGCCsGAQUFBwMBMAsGA1UdDwQE\n"
    "AwIEMDANBgkqhkiG9w0BAQsFAAOCAQEAWKgkdG7fhBJtjq/2APJ0MtBjMqQSp0go\n"
    "nEPZ5lNQ39L8xmWAZCnIJ9jM4FJ866248mVdpmY1tju6eqJ+1ArAi+LnHhoQBkP7\n"
    "iJIrR9HxVpjqBByLPPvTW2YfiFslFjsF75n3YlcPs/S4m4wok9+G6B6Tt37KvOne\n"
    "jAjlmSv1bFzKlhAnaBBwImv9OQ4jwEgIZSCSUN/D6myMGuWrvu9hyC7yIj+E4wHE\n"
    "yavid4fY+FPR3FMt1bBmBMvBcUP70okGHxACCHt1i3LcXSs35ZC+V3I4he2wiNsY\n"
    "6h5Gx4PmFRGqxeN09QEZyXNr7f+ya51eK2B6BupQysnG7U80b5xuCA==\n"
    "-----END CERTIFICATE-----\n";

static const char CertificateB[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDIzCCAgugAwIBAgITSMz8RekrFxMtaD0loMwXKjnR/DANBgkqhkiG9w0BAQsF\n"
    "ADAhMR8wHQYDVQQDDBZyZHBjbGllbnQtdGVzdC5pbnZhbGlkMB4XDTI2MTIxODA4\n"
    "MjIwOFoXDTM2MTIxNTA4MjIwOFowITEfMB0GA1UEAwwWcmRwY2xpZW50LXRlc3Qu\n"
    "aW52YWxpZDCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBAKFnQEA8Q8pU\n"
    "v9xstag9lt27PmD/xcP2m1hVo+2A7C5hg+dwStV91bnhH6F2CDJ8HSK7kpdFxg1e\n"
    "fsy9HZTDeoZ3IsZ9Tm1ZBp6m+30ElVshpQP+kh/qFp3/Cv24u8e0s4p2dwwwjupJ\n"
    "G1XFc1dRK9kJatlDg/FI4/jox0tgLuflL7bW155XRA7g+ll3RS9m6GIRLA+w1GrR\n"
    "bS1sH11q7O587e8OKB3HMSD1GIap6mFOTtXNsgKstRqgd56ZCfHBQwq+Ud2DIfzg\n"
    "Z+oX7+pjGay8QgVpZVr37w0Hk3Hd+LCjlO6GCVUTgTseDmfHWvQITjuYVnLII937\n"
    "WfMfjvrIavECAwEAAaNUMFIwHQYDVR0OBBYEFHe/lSx6jCYW8U7+609Y2GVmUKcZ\n"
    "MA8GA1UdEwEB/wQFMAMBAf8wEwYDVR0lBAwwCgYIKwYBBQUHAwEwCwYDVR0PBAQD\n"
    "AgQwMA0GCSqGSIb3DQEBCwUAA4IBAQCAclQ/H4co6Ac2X6o6J9saI+GdYHaoSoVh\n"
    "PQtNL4GOyAx7h6XgmBwTfNm2Lq8NI9N39FcfQ8uhwKlI9MFhL4VzS+G5dtRe4pyX\n"
    "uGAtV1MuIaAOI8fI/W8+U03QInBdM9k50pnUEtp4c5yZouoKfH3lKtplaz3jvhPa\n"
    "oNNldcBJZikk3LUlt/NpBz49pScs5CizjzkiT/Nyu5jvM0pNKxvtevJNGMBZMPhE\n"
    "y1khUoVJU5Ej/JJe4/6Swq6/ry1OgyzVjWj+IY3qhF4TpvUgjYAPIFYTyD7Dyrj+\n"
    "qI+8J6yUWOm8DOxHGuo8J4yTkgw+8qJ2QxpCGd51/yxTLOPfR/ro\n"
    "-----END CERTIFICATE-----\n";

static const char CertificateExpired[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDAjCCAeqgAwIBAgIUVsXuPJZeAKQL7BsyLEQCOJWH/mQwDQYJKoZIhvcNAQEL\n"
    "BQAwITEfMB0GA1UEAwwWcmRwY2xpZW50LXRlc3QuaW52YWxpZDAeFw0wMDAxMDEw\n"
    "MDAwMDBaFw0wMTAxMDEwMDAwMDBaMCExHzAdBgNVBAMMFnJkcGNsaWVudC10ZXN0\n"
    "LmludmFsaWQwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQCrEoAP/2iY\n"
    "udzWqqCU3ONoP3qqRxuYNQpmHiFeT5hghPcOPYfMrzCLI5Z3NvgKIMSQ0pywpRKi\n"
    "iGmdk0tI0drsilTH0j/FQmlBXGvKwubASkESWIrHaR2WOyJd7oV0SS9ijBCnZoKV\n"
    "eR4MqMDMLkb1u2+W4HnflYsaiNgMIHv3bHaYcNj0TlPgNsDFFWyXAfBUWTsQfJhm\n"
    "GVXEafZlTkI47XqEgU7wb2ms/67gctybldVHdQhZUUocnA78NPSzyr3cTaRxEp0h\n"
    "z3L4p/Qkz0lQNle2TarLcM9wshXbLX1+JDQxVEXhvHdmWr2trYXXEyWO3t6jGdlL\n"
    "s86WLMrglt07AgMBAAGjMjAwMB0GA1UdDgQWBBSA4TOkuwyCkHBuHNACu8SDJ9sT\n"
    "sjAPBgNVHRMBAf8EBTADAQH/MA0GCSqGSIb3DQEBCwUAA4IBAQA2YGwpotRtwYdc\n"
    "L1P1XG9jVhgxVcc4SjUEeITXAcF7SEkLalKx6kwS8Cgo/m6ABMSjcNHegqYjdaNF\n"
    "Xxkf62oEnzEMQkS78YQENlELFvOzCVdbl+co542/KUxdAkH8S2tfbP7qqVhv/iX9\n"
    "/oiqjvwl9U34M7x/fSdH6y5rWmUMBhA6z+O/yq4PbrtLmQXqxMA562ad/0FoXti3\n"
    "vNQZK8knm7A0OZt+pMMCYicSI1Gc5NY3GMp2XCVC9THlstaJzj3tarY3SxzjU5wr\n"
    "xauZ0mv5u345pWu6sC5vYVY1aMZ0HNVvbWtgzYbajUUEw5wXVqYSmR8pcKa+IfoQ\n"
    "fQivesQD\n"
    "-----END CERTIFICATE-----\n";

static const char CertificateFuture[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDBjCCAe6gAwIBAgIUZVoZIVQxjPziVT3gYu3M0hADSMAwDQYJKoZIhvcNAQEL\n"
    "BQAwITEfMB0GA1UEAwwWcmRwY2xpZW50LXRlc3QuaW52YWxpZDAiGA8yMDkwMDEw\n"
    "MTAwMDAwMFoYDzIwOTEwMTAxMDAwMDAwWjAhMR8wHQYDVQQDDBZyZHBjbGllbnQt\n"
    "dGVzdC5pbnZhbGlkMIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAnefy\n"
    "hf7wGam5/cYF39T+mfEzUaHN3YYkpKScQLtLCd0TpFcfK1Pq/3XT+aH1WKa+S+l+\n"
    "YpQ2FkhYgPQX5PtLNoRaCxSkT02RNGTj5Vnp8sqdRmlBxNag7BxEyc/elHDVLNRM\n"
    "aB/mJn99MXtdBC/pIsSygzvb7ZKV53rcZ4WGwDbVqiap4uvCA8+yoWUgLM1KocYP\n"
    "eDq1B8rVw4DUre2ANcJ5mAR4qvpgn5zDVaLEDOYhhD+9cVpYq0mynX/oQuJ5pSDN\n"
    "h/7UlZ3anL5EGmpS04OatAn+gfzhQlAYfX1dndIc0XYmzbY8pGyH5pYBSlXNsy5y\n"
    "I3/TWsi96FP2uVWF0wIDAQABozIwMDAdBgNVHQ4EFgQUU/hez/njTbigLnSBTzZo\n"
    "8y4lblMwDwYDVR0TAQH/BAUwAwEB/zANBgkqhkiG9w0BAQsFAAOCAQEAa8AyFWGn\n"
    "tRYkhjUp72ljy+vDqcnHhF3NKaFydo5ccHlW7NxLTxbqmP8LP4BpnWeDkkerBxb6\n"
    "pmEcSSisNNTdjAOlQm57gZ7qH/hu9Y6auJJa+/LrBzrWvbWAnDKp+xdIzuMfGSYr\n"
    "EDjH3Cy0cC7x2IhLU5xhRb4cuNlDoeghp9MVeggQJW4O0DiYj4gklz3DX72qiQkM\n"
    "bSC+QRHksRoCK0jlgKqDlnA+KYngLnzqQSw53veJ/CH59mg3MEy1CiwXIyMSdYfz\n"
    "or3SohrlO+44eArGJjD4DL8N7CjCn/I39fcaL/O/3odjDRLqjWxBVE5XV7METJ/d\n"
    "x1tklhTGwmEmsA==\n"
    "-----END CERTIFICATE-----\n";

typedef enum ACTION
{
    ActionCancel,
    ActionYes,
    ActionRemember,
    ActionNo,
    ActionOk
} ACTION;

typedef struct SEEN
{
    LONG Shown;
    WCHAR Header[256];
    WCHAR Group[128];
    WCHAR Host[128];
    WCHAR Name[128];
    WCHAR Error[256];
    WCHAR Error2[256];
    WCHAR Question[256];
    BOOL Error2Visible;
    BOOL HostVisible;
    BOOL RememberVisible;
    BOOL YesVisible;
    BOOL NoVisible;
    BOOL OkVisible;
    LRESULT DefaultId;
    int HostIconTop;
    int NameIconTop;
    int Height;
    BOOL Captured;
    COLORREF IconCorner;
    COLORREF BesideIcon;
} SEEN;

static ACTION Action;
static SEEN Seen;
static HHOOK Hook;

static BOOL Visible(HWND window, int id)
{
    return (GetWindowLongW(GetDlgItem(window, id), GWL_STYLE) & WS_VISIBLE) != 0;
}

static int Top(HWND window, int id)
{
    RECT rect;
    GetWindowRect(GetDlgItem(window, id), &rect);
    MapWindowPoints(NULL, window, (POINT *)&rect, 2);
    return rect.top;
}

static void Record(HWND window)
{
    RECT rect;
    GetDlgItemTextW(window, IDC_CERT_HEADER, Seen.Header, ARRAYSIZE(Seen.Header));
    GetDlgItemTextW(window, IDC_CERT_GROUP, Seen.Group, ARRAYSIZE(Seen.Group));
    GetDlgItemTextW(window, IDC_CERT_HOST, Seen.Host, ARRAYSIZE(Seen.Host));
    GetDlgItemTextW(window, IDC_CERT_NAME, Seen.Name, ARRAYSIZE(Seen.Name));
    GetDlgItemTextW(window, IDC_CERT_ERROR, Seen.Error, ARRAYSIZE(Seen.Error));
    GetDlgItemTextW(window, IDC_CERT_ERROR2, Seen.Error2, ARRAYSIZE(Seen.Error2));
    GetDlgItemTextW(window, IDC_CERT_QUESTION, Seen.Question, ARRAYSIZE(Seen.Question));
    Seen.Error2Visible = GetDlgItem(window, IDC_CERT_ERROR2) && Visible(window, IDC_CERT_ERROR2);
    Seen.HostVisible = Visible(window, IDC_CERT_HOST);
    Seen.RememberVisible = Visible(window, IDC_CERT_REMEMBER);
    Seen.YesVisible = Visible(window, IDYES);
    Seen.NoVisible = Visible(window, IDNO);
    Seen.OkVisible = Visible(window, IDOK);
    Seen.DefaultId = SendMessageW(window, DM_GETDEFID, 0, 0);
    Seen.HostIconTop = Top(window, IDC_CERT_HOST_ICON);
    Seen.NameIconTop = Top(window, IDC_CERT_NAME_ICON);
    GetWindowRect(window, &rect);
    Seen.Height = rect.bottom - rect.top;
}

static void Act(HWND window)
{
    if (!Seen.Captured)
        BannerPixels(window, IDC_CERT_BANNER, &Seen.IconCorner, &Seen.BesideIcon);
    Seen.Captured = TRUE;
    switch (Action)
    {
    case ActionRemember:
        CheckDlgButton(window, IDC_CERT_REMEMBER, BST_CHECKED);
        PostMessageW(window, WM_COMMAND, IDYES, 0);
        break;
    case ActionYes:
        PostMessageW(window, WM_COMMAND, IDYES, 0);
        break;
    case ActionNo:
        PostMessageW(window, WM_COMMAND, IDNO, 0);
        break;
    case ActionOk:
        PostMessageW(window, WM_COMMAND, IDOK, 0);
        break;
    default:
        PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
        break;
    }
}

static LRESULT CALLBACK CbtProc(int code, WPARAM wParam, LPARAM lParam)
{
    HWND window = (HWND)wParam;
    if (code == HCBT_ACTIVATE && GetDlgItem(window, IDC_CERT_ERROR) && GetDlgItem(window, IDC_CERT_REMEMBER))
    {
        if (Seen.Shown++ == 0)
            Record(window);
        BannerAfterPaint(window, Act);
    }
    return CallNextHookEx(Hook, code, wParam, lParam);
}

static void Expect(ACTION action)
{
    Action = action;
    ZeroMemory(&Seen, sizeof(Seen));
}

static BYTE *Der(const char *pem, DWORD *size)
{
    BYTE *der;
    *size = 0;
    if (!CryptStringToBinaryA(pem, 0, CRYPT_STRING_BASE64HEADER, NULL, size, NULL, NULL))
        return NULL;
    der = malloc(*size);
    if (der && !CryptStringToBinaryA(pem, 0, CRYPT_STRING_BASE64HEADER, der, size, NULL, NULL))
    {
        free(der);
        der = NULL;
    }
    return der;
}

static BOOL Sha256(const BYTE *data, DWORD size, BYTE *hash)
{
    HCRYPTPROV provider;
    HCRYPTHASH handle;
    DWORD length = 32;
    BOOL done = FALSE;
    if (!CryptAcquireContextW(&provider, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
        return FALSE;
    if (CryptCreateHash(provider, CALG_SHA_256, 0, 0, &handle))
    {
        done = CryptHashData(handle, data, size, 0) && CryptGetHashParam(handle, HP_HASHVAL, hash, &length, 0) &&
               length == 32;
        CryptDestroyHash(handle);
    }
    CryptReleaseContext(provider, 0);
    return done;
}

static void Forget(void)
{
    LSTATUS error = RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
    ok(error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND, "RegDeleteKey failed %ld\n", error);
}

static void ExpectString(const WCHAR *text, UINT id)
{
    WCHAR expected[512];
    ok(LoadStringW(GetModuleHandleW(NULL), id, expected, ARRAYSIZE(expected)) > 0, "String %u is missing\n", id);
    ok(!wcscmp(text, expected), "The dialog shows %ls, not %ls\n", text, expected);
}

static void TestPolicy(const BYTE *der, DWORD size)
{
    static const BYTE Garbage[] = { 0x30, 0x03, 0x02, 0x01, 0x01 };
    ok(RdpClientCertificatePolicy(der, size, TEST_HOST) == (DWORD)CERT_E_UNTRUSTEDROOT,
       "A self-signed certificate gives 0x%08lx\n", RdpClientCertificatePolicy(der, size, TEST_HOST));
    ok(RdpClientCertificatePolicy(der, size, "192.0.2.1") == (DWORD)CERT_E_UNTRUSTEDROOT,
       "A self-signed certificate for another name gives 0x%08lx\n",
       RdpClientCertificatePolicy(der, size, "192.0.2.1"));
    ok(RdpClientCertificatePolicy(Garbage, sizeof(Garbage), TEST_HOST) != ERROR_SUCCESS,
       "A malformed certificate is trusted\n");
}

static void TestStore(const BYTE *der, DWORD size, const BYTE *other, DWORD otherSize)
{
    BYTE stored[64], expected[32];
    DWORD storedSize = sizeof(stored), type = 0;
    LSTATUS error;
    BOOL hashed;

    Forget();
    ok(!RdpClientCertificateKnown(TEST_HOST, der, size), "An unknown certificate is known\n");
    ok(RdpClientRememberCertificate(TEST_HOST, der, size), "RdpClientRememberCertificate failed\n");
    error = RegGetValueW(HKEY_CURRENT_USER, TEST_KEY, L"CertHash", RRF_RT_ANY, &type, stored, &storedSize);
    ok(error == ERROR_SUCCESS, "CertHash is missing: %ld\n", error);
    ok(type == REG_BINARY, "CertHash has type %lu\n", type);
    ok(storedSize == sizeof(expected), "CertHash has %lu bytes\n", storedSize);
    hashed = Sha256(der, size, expected);
    ok(hashed, "SHA-256 failed\n");
    ok(hashed && storedSize == sizeof(expected) && !memcmp(stored, expected, sizeof(expected)),
       "CertHash is not the SHA-256 of the certificate\n");
    ok(RdpClientCertificateKnown(TEST_HOST, der, size), "The remembered certificate is not known\n");
    ok(!RdpClientCertificateKnown(TEST_HOST, other, otherSize), "Another certificate is known\n");
    ok(!RdpClientCertificateKnown("rdpclient-other.invalid", der, size), "The certificate is known for another host\n");
    Forget();
}

static void TestPrompt(const BYTE *der, DWORD size)
{
    SEEN untrusted, mismatch;
    RDPCLIENT_CERT_ANSWER answer;
    HINSTANCE instance = GetModuleHandleW(NULL);

    Expect(ActionRemember);
    answer = RdpClientCertificatePrompt(instance, NULL, TEST_HOST, der, size, (DWORD)CERT_E_UNTRUSTEDROOT, FALSE);
    ok(answer == RdpClientCertRemember, "Yes with the check box returned %d\n", answer);
    ok(Seen.Shown == 1, "The dialog was shown %ld times\n", Seen.Shown);
    untrusted = Seen;
    ExpectString(untrusted.Error, IDS_CERT_UNTRUSTED);
    ok(!wcscmp(untrusted.Name, L"rdpclient-test.invalid"), "The certificate name is %ls\n", untrusted.Name);
    ok(!untrusted.Error2Visible, "A second error is shown for a certificate in its validity period\n");
    ok(!untrusted.HostVisible, "The requested computer is shown without a name mismatch\n");
    ok(untrusted.RememberVisible && untrusted.YesVisible && untrusted.NoVisible && !untrusted.OkVisible,
       "The buttons are %d %d %d %d\n", untrusted.RememberVisible, untrusted.YesVisible, untrusted.NoVisible,
       untrusted.OkVisible);
    ok(LOWORD(untrusted.DefaultId) == IDNO, "The default button is %u\n", LOWORD(untrusted.DefaultId));
    ExpectBanner(untrusted.IconCorner, untrusted.BesideIcon);

    Expect(ActionYes);
    answer = RdpClientCertificatePrompt(instance, NULL, TEST_HOST, der, size, (DWORD)CERT_E_UNTRUSTEDROOT, FALSE);
    ok(answer == RdpClientCertAccept, "Yes returned %d\n", answer);

    Expect(ActionNo);
    answer = RdpClientCertificatePrompt(instance, NULL, "192.0.2.1", der, size, (DWORD)CERT_E_CN_NO_MATCH, FALSE);
    ok(answer == RdpClientCertRefuse, "No returned %d\n", answer);
    mismatch = Seen;
    ExpectString(mismatch.Group, IDS_CERT_MISMATCH);
    ExpectString(mismatch.Error, IDS_CERT_NAME_INVALID);
    ok(mismatch.HostVisible, "The requested computer is hidden for a name mismatch\n");
    ok(!wcscmp(mismatch.Host, L"192.0.2.1"), "The requested computer is %ls\n", mismatch.Host);
    ok(untrusted.NameIconTop == mismatch.HostIconTop, "The certificate name is at %d, not %d\n", untrusted.NameIconTop,
       mismatch.HostIconTop);
    ok(mismatch.Height - untrusted.Height == mismatch.NameIconTop - mismatch.HostIconTop,
       "The dialog is %d and %d pixels high\n", untrusted.Height, mismatch.Height);
    ok(!wcscmp(untrusted.Header, mismatch.Header), "The headers differ: %ls and %ls\n", untrusted.Header,
       mismatch.Header);

    Expect(ActionCancel);
    answer = RdpClientCertificatePrompt(instance, NULL, TEST_HOST, der, size, (DWORD)CERT_E_UNTRUSTEDROOT, FALSE);
    ok(answer == RdpClientCertRefuse, "Closing the dialog returned %d\n", answer);

    Expect(ActionOk);
    answer = RdpClientCertificatePrompt(instance, NULL, TEST_HOST, der, size, (DWORD)CERT_E_UNTRUSTEDROOT, TRUE);
    ok(answer == RdpClientCertRefuse, "OK returned %d\n", answer);
    ExpectString(Seen.Header, IDS_CERT_REFUSED);
    ExpectString(Seen.Question, IDS_CERT_CANNOT_CONTINUE);
    ok(!Seen.RememberVisible && !Seen.YesVisible && !Seen.NoVisible && Seen.OkVisible,
       "The refusal buttons are %d %d %d %d\n", Seen.RememberVisible, Seen.YesVisible, Seen.NoVisible, Seen.OkVisible);
    ok(LOWORD(Seen.DefaultId) == IDOK, "The default button is %u\n", LOWORD(Seen.DefaultId));
}

static void TestTime(const char *pem)
{
    SEEN time;
    RDPCLIENT_CERT_ANSWER answer;
    DWORD size;
    BYTE *der = Der(pem, &size);
    ok(der != NULL, "Cannot decode the certificate\n");
    if (!der)
        return;
    ok(RdpClientCertificatePolicy(der, size, TEST_HOST) == (DWORD)CERT_E_UNTRUSTEDROOT,
       "A self-signed certificate out of its validity period gives 0x%08lx\n",
       RdpClientCertificatePolicy(der, size, TEST_HOST));
    Expect(ActionYes);
    answer = RdpClientCertificatePrompt(GetModuleHandleW(NULL), NULL, TEST_HOST, der, size,
                                        (DWORD)CERT_E_UNTRUSTEDROOT, FALSE);
    ok(answer == RdpClientCertAccept, "Yes returned %d\n", answer);
    ok(Seen.Shown == 1, "The dialog was shown %ld times\n", Seen.Shown);
    time = Seen;
    ExpectString(time.Error, IDS_CERT_TIME);
    ok(time.Error2Visible, "The second error is hidden\n");
    ExpectString(time.Error2, IDS_CERT_UNTRUSTED);
    ok(!time.RememberVisible, "The dialog offers to remember a certificate out of its validity period\n");
    ok(time.YesVisible && time.NoVisible && !time.OkVisible, "The buttons are %d %d %d\n", time.YesVisible,
       time.NoVisible, time.OkVisible);
    free(der);
}

static rdpContext *NewContext(void)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpContext *context;
    RdpClientEntry(&entryPoints);
    context = freerdp_client_context_new(&entryPoints);
    ok(context != NULL, "freerdp_client_context_new failed\n");
    return context;
}

static DWORD Verify(rdpContext *context, const char *pem, DWORD flags, ACTION action)
{
    Expect(action);
    return context->instance->VerifyCertificateEx(context->instance, TEST_HOST, 3389, TEST_HOST, "CN=" TEST_HOST,
                                                 "CN=" TEST_HOST, pem, flags);
}

static void TestCallback(const BYTE *der, DWORD size)
{
    rdpContext *context = NewContext();
    DWORD result;

    if (!context)
        return;
    ok(RdpClientUseCertificateDialog(context), "RdpClientUseCertificateDialog failed\n");
    ok(context->instance->VerifyCertificateEx == RdpClientVerifyCertificate,
       "The client does not ask with its dialog\n");
    ok(context->instance->VerifyChangedCertificateEx == RdpClientVerifyChangedCertificate,
       "The client does not ask with its dialog about a changed certificate\n");
    ok(freerdp_settings_get_bool(context->settings, FreeRDP_CertificateCallbackPreferPEM),
       "The client does not get the certificate itself\n");

    Forget();
    result = Verify(context, CertificateA, VERIFY_CERT_FLAG_FP_IS_PEM, ActionNo);
    ok(result == 0, "No returned %lu\n", result);
    ok(Seen.Shown == 1, "The dialog was shown %ld times\n", Seen.Shown);
    ok(!RdpClientCertificateKnown(TEST_HOST, der, size), "No remembered the certificate\n");

    result = Verify(context, CertificateA, VERIFY_CERT_FLAG_FP_IS_PEM, ActionYes);
    ok(result == 2, "Yes returned %lu\n", result);
    ok(!RdpClientCertificateKnown(TEST_HOST, der, size), "Yes remembered the certificate\n");

    result = Verify(context, CertificateA, VERIFY_CERT_FLAG_FP_IS_PEM, ActionRemember);
    ok(result == 2, "Yes with the check box returned %lu\n", result);
    ok(RdpClientCertificateKnown(TEST_HOST, der, size), "The certificate was not remembered\n");

    result = Verify(context, CertificateA, VERIFY_CERT_FLAG_FP_IS_PEM, ActionCancel);
    ok(result == 2, "A remembered certificate returned %lu\n", result);
    ok(Seen.Shown == 0, "The dialog was shown %ld times for a remembered certificate\n", Seen.Shown);

    result = Verify(context, CertificateB, VERIFY_CERT_FLAG_FP_IS_PEM, ActionNo);
    ok(result == 0, "Another certificate returned %lu\n", result);
    ok(Seen.Shown == 1, "The dialog was shown %ld times for another certificate\n", Seen.Shown);
    ok(RdpClientCertificateKnown(TEST_HOST, der, size), "Refusing another certificate forgot the remembered one\n");

    result = context->instance->VerifyChangedCertificateEx(context->instance, TEST_HOST, 3389, TEST_HOST,
                                                           "CN=" TEST_HOST, "CN=" TEST_HOST, CertificateA,
                                                           "CN=" TEST_HOST, "CN=" TEST_HOST, CertificateB,
                                                           VERIFY_CERT_FLAG_FP_IS_PEM | VERIFY_CERT_FLAG_CHANGED);
    ok(result == 2, "A changed certificate that is remembered returned %lu\n", result);

    ok(freerdp_settings_set_uint32(context->settings, FreeRDP_AuthenticationLevel, 1), "Cannot set the level\n");
    result = Verify(context, CertificateA, VERIFY_CERT_FLAG_FP_IS_PEM, ActionOk);
    ok(result == 0, "Authentication level 1 returned %lu\n", result);
    ok(Seen.Shown == 1, "The dialog was shown %ld times at authentication level 1\n", Seen.Shown);
    ok(!Seen.YesVisible, "Authentication level 1 offers to connect\n");

    result = Verify(context, "not a certificate", 0, ActionYes);
    ok(result == 0, "A fingerprint returned %lu\n", result);
    ok(Seen.Shown == 0, "The dialog was shown %ld times for a fingerprint\n", Seen.Shown);
    Forget();
    freerdp_client_context_free(context);
}

START_TEST(ClientCertificate)
{
    BYTE *der, *other;
    DWORD size, otherSize;

    der = Der(CertificateA, &size);
    other = Der(CertificateB, &otherSize);
    ok(der && other, "Cannot decode the test certificates\n");
    if (!der || !other)
    {
        free(der);
        free(other);
        return;
    }
    Hook = SetWindowsHookExW(WH_CBT, CbtProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    if (Hook && BannerHooksStart())
    {
        TestPolicy(der, size);
        TestStore(der, size, other, otherSize);
        TestPrompt(der, size);
        TestTime(CertificateExpired);
        TestTime(CertificateFuture);
        TestCallback(der, size);
    }
    BannerHooksStop();
    if (Hook)
        UnhookWindowsHookEx(Hook);
    free(der);
    free(other);
}
