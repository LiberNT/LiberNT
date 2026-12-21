/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the remote computer's certificate and ask the user as Remote Desktop Connection does
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <freerdp/config.h>
#include <winpr/crypto.h>
#include <freerdp/crypto/certificate.h>
#include <wincrypt.h>
#include <cryptuiapi.h>
#include "certificate.h"
#include "dialog.h"
#include "resource.h"

#define CERT_HASH_SIZE 32
#define CERT_SERVERS_KEY L"Software\\Microsoft\\Terminal Server Client\\Servers\\"
#define CERT_HASH_VALUE L"CertHash"
#define CERT_BANNER_HEIGHT 34

typedef struct CERT_PROMPT
{
    HINSTANCE Instance;
    const char *Host;
    PCCERT_CONTEXT Certificate;
    DWORD Error;
    BOOL Refuse;
    BOOL TimeInvalid;
    HICON Icons[5];
} CERT_PROMPT;

static WCHAR *Wide(const char *text)
{
    int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    WCHAR *wide;
    if (size <= 0)
        return NULL;
    wide = malloc((size_t)size * sizeof(*wide));
    if (wide && MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, size) != size)
    {
        free(wide);
        wide = NULL;
    }
    return wide;
}

static WCHAR *ServerKey(const char *host)
{
    WCHAR *name = Wide(host);
    WCHAR *key = NULL;
    size_t length;
    if (!name)
        return NULL;
    length = wcslen(CERT_SERVERS_KEY) + wcslen(name) + 1;
    if (name[0] && !wcschr(name, L'\\'))
        key = malloc(length * sizeof(*key));
    if (key)
        _snwprintf(key, length, L"%ls%ls", CERT_SERVERS_KEY, name);
    free(name);
    return key;
}

static BOOL Hash(const BYTE *der, size_t size, BYTE *hash)
{
    assert(der);
    assert(hash);
    return winpr_Digest(WINPR_MD_SHA256, der, size, hash, CERT_HASH_SIZE);
}

static DWORD GetChain(PCCERT_CONTEXT certificate, PCCERT_CHAIN_CONTEXT *chain)
{
    LPSTR usage = szOID_PKIX_KP_SERVER_AUTH;
    CERT_CHAIN_PARA chainPara;
    DWORD error;
    assert(certificate);
    assert(chain);
    *chain = NULL;
    ZeroMemory(&chainPara, sizeof(chainPara));
    chainPara.cbSize = sizeof(chainPara);
    chainPara.RequestedUsage.dwType = USAGE_MATCH_TYPE_AND;
    chainPara.RequestedUsage.Usage.cUsageIdentifier = 1;
    chainPara.RequestedUsage.Usage.rgpszUsageIdentifier = &usage;
    if (CertGetCertificateChain(HCCE_LOCAL_MACHINE, certificate, NULL, certificate->hCertStore, &chainPara, 0, NULL,
                                chain))
    {
        assert(*chain);
        return ERROR_SUCCESS;
    }
    error = GetLastError();
    return error == ERROR_SUCCESS ? (DWORD)TRUST_E_FAIL : error;
}

DWORD RdpClientCertificatePolicy(const BYTE *der, size_t size, const char *host)
{
    SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl;
    CERT_CHAIN_POLICY_PARA policy;
    CERT_CHAIN_POLICY_STATUS status;
    PCCERT_CHAIN_CONTEXT chain = NULL;
    PCCERT_CONTEXT certificate;
    WCHAR *server;
    DWORD error;
    assert(der);
    assert(host);
    if (size > MAXDWORD)
        return (DWORD)CRYPT_E_BAD_ENCODE;
    certificate = CertCreateCertificateContext(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, der, (DWORD)size);
    if (!certificate)
        return (DWORD)CRYPT_E_BAD_ENCODE;
    server = Wide(host);
    error = server ? GetChain(certificate, &chain) : ERROR_OUTOFMEMORY;
    if (error == ERROR_SUCCESS)
    {
        ZeroMemory(&ssl, sizeof(ssl));
        ssl.cbSize = sizeof(ssl);
        ssl.dwAuthType = AUTHTYPE_SERVER;
        ssl.pwszServerName = server;
        ZeroMemory(&policy, sizeof(policy));
        policy.cbSize = sizeof(policy);
        policy.pvExtraPolicyPara = &ssl;
        ZeroMemory(&status, sizeof(status));
        status.cbSize = sizeof(status);
        if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain, &policy, &status))
            error = status.dwError;
        else
        {
            error = GetLastError();
            if (error == ERROR_SUCCESS)
                error = (DWORD)TRUST_E_FAIL;
        }
        CertFreeCertificateChain(chain);
    }
    free(server);
    CertFreeCertificateContext(certificate);
    return error;
}

BOOL RdpClientCertificateKnown(const char *host, const BYTE *der, size_t size)
{
    BYTE hash[CERT_HASH_SIZE], stored[CERT_HASH_SIZE];
    DWORD storedSize = sizeof(stored);
    WCHAR *key = ServerKey(host);
    BOOL known = FALSE;
    if (key && Hash(der, size, hash) &&
        RegGetValueW(HKEY_CURRENT_USER, key, CERT_HASH_VALUE, RRF_RT_REG_BINARY, NULL, stored, &storedSize) ==
            ERROR_SUCCESS)
    {
        known = storedSize == sizeof(stored) && !memcmp(stored, hash, sizeof(hash));
    }
    free(key);
    return known;
}

BOOL RdpClientRememberCertificate(const char *host, const BYTE *der, size_t size)
{
    BYTE hash[CERT_HASH_SIZE];
    WCHAR *key = ServerKey(host);
    HKEY server;
    BOOL saved = FALSE;
    if (key && Hash(der, size, hash) &&
        RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &server, NULL) == ERROR_SUCCESS)
    {
        saved = RegSetValueExW(server, CERT_HASH_VALUE, 0, REG_BINARY, hash, sizeof(hash)) == ERROR_SUCCESS;
        RegCloseKey(server);
    }
    free(key);
    return saved;
}

static int ChildTop(HWND window, int id)
{
    RECT rect;
    GetWindowRect(GetDlgItem(window, id), &rect);
    MapWindowPoints(NULL, window, (POINT *)&rect, 2);
    return rect.top;
}

static void Collapse(HWND window, int top, int delta)
{
    HWND child;
    RECT rect;
    assert(delta >= 0);
    for (child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        GetWindowRect(child, &rect);
        MapWindowPoints(NULL, window, (POINT *)&rect, 2);
        if (rect.top >= top)
            SetWindowPos(child, NULL, rect.left, rect.top - delta, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        else if (rect.bottom > top)
            SetWindowPos(child, NULL, 0, 0, rect.right - rect.left, rect.bottom - rect.top - delta,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    GetWindowRect(window, &rect);
    SetWindowPos(window, NULL, 0, 0, rect.right - rect.left, rect.bottom - rect.top - delta,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Hide(HWND window, int id)
{
    ShowWindow(GetDlgItem(window, id), SW_HIDE);
    EnableWindow(GetDlgItem(window, id), FALSE);
}

static void SetString(HWND window, CERT_PROMPT *prompt, int id, UINT string)
{
    WCHAR text[512];
    if (LoadStringW(prompt->Instance, string, text, ARRAYSIZE(text)))
        SetDlgItemTextW(window, id, text);
}

static void SetErrorText(HWND window, CERT_PROMPT *prompt, int id)
{
    WCHAR *message = NULL;
    WCHAR text[32];
    if (prompt->Error == (DWORD)CERT_E_UNTRUSTEDROOT)
        SetString(window, prompt, id, IDS_CERT_UNTRUSTED);
    else if (prompt->Error == (DWORD)CERT_E_CN_NO_MATCH)
        SetString(window, prompt, id, IDS_CERT_NAME_INVALID);
    else if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                            NULL, prompt->Error, 0, (LPWSTR)&message, 0, NULL) && message)
    {
        SetDlgItemTextW(window, id, message);
        LocalFree(message);
    }
    else
    {
        _snwprintf(text, ARRAYSIZE(text), L"0x%08lX", prompt->Error);
        text[ARRAYSIZE(text) - 1] = L'\0';
        SetDlgItemTextW(window, id, text);
    }
}

static void SetErrors(HWND window, CERT_PROMPT *prompt)
{
    if (prompt->TimeInvalid)
        SetString(window, prompt, IDC_CERT_ERROR, IDS_CERT_TIME);
    else
        SetErrorText(window, prompt, IDC_CERT_ERROR);
    if (prompt->TimeInvalid && prompt->Error != (DWORD)CERT_E_EXPIRED)
        SetErrorText(window, prompt, IDC_CERT_ERROR2);
    else
    {
        Hide(window, IDC_CERT_ERROR2_ICON);
        Hide(window, IDC_CERT_ERROR2);
        Collapse(window, ChildTop(window, IDC_CERT_ERROR2_ICON),
                 ChildTop(window, IDC_CERT_ERROR2_ICON) - ChildTop(window, IDC_CERT_ERROR_ICON));
    }
}

static void SetIcon(HWND window, CERT_PROMPT *prompt, UINT slot, int id, LPCWSTR glyph, int size)
{
    HDC dc = GetDC(window);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : USER_DEFAULT_SCREEN_DPI;
    if (dc)
        ReleaseDC(window, dc);
    assert(slot < ARRAYSIZE(prompt->Icons));
    prompt->Icons[slot] = RdpClientGlyph(glyph, MulDiv(size, dpi, USER_DEFAULT_SCREEN_DPI));
    if (prompt->Icons[slot])
        SendDlgItemMessageW(window, id, STM_SETICON, (WPARAM)prompt->Icons[slot], 0);
}

static void InitPrompt(HWND window, CERT_PROMPT *prompt)
{
    WCHAR name[256];
    WCHAR *host = Wide(prompt->Host);
    HICON icon = LoadIconW(prompt->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT));
    if (icon)
    {
        SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    }
    SetIcon(window, prompt, 0, IDC_CERT_BANNER, L"shield_error_24_regular", 32);
    SetIcon(window, prompt, 1, IDC_CERT_HOST_ICON, L"desktop_20_regular", 20);
    SetIcon(window, prompt, 2, IDC_CERT_NAME_ICON, L"certificate_20_regular", 20);
    SetIcon(window, prompt, 3, IDC_CERT_ERROR_ICON, L"warning_16_regular", 16);
    SetIcon(window, prompt, 4, IDC_CERT_ERROR2_ICON, L"warning_16_regular", 16);
    if (host)
        SetDlgItemTextW(window, IDC_CERT_HOST, host);
    free(host);
    if (CertGetNameStringW(prompt->Certificate, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, name, ARRAYSIZE(name)) > 1)
        SetDlgItemTextW(window, IDC_CERT_NAME, name);
    SetErrors(window, prompt);
    if (prompt->Error == (DWORD)CERT_E_CN_NO_MATCH)
        SetString(window, prompt, IDC_CERT_GROUP, IDS_CERT_MISMATCH);
    else
    {
        Hide(window, IDC_CERT_HOST_ICON);
        Hide(window, IDC_CERT_HOST_LABEL);
        Hide(window, IDC_CERT_HOST);
        Collapse(window, ChildTop(window, IDC_CERT_NAME_ICON),
                 ChildTop(window, IDC_CERT_NAME_ICON) - ChildTop(window, IDC_CERT_HOST_ICON));
    }
    if (prompt->Refuse)
    {
        SetString(window, prompt, IDC_CERT_HEADER, IDS_CERT_REFUSED);
        SetString(window, prompt, IDC_CERT_QUESTION, IDS_CERT_CANNOT_CONTINUE);
        Hide(window, IDC_CERT_REMEMBER);
        Hide(window, IDYES);
        Hide(window, IDNO);
        Collapse(window, ChildTop(window, IDOK), ChildTop(window, IDOK) - ChildTop(window, IDC_CERT_REMEMBER));
        SendMessageW(window, DM_SETDEFID, IDOK, 0);
        SendMessageW(window, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(window, IDOK), TRUE);
    }
    else
    {
        if (prompt->TimeInvalid)
        {
            Hide(window, IDC_CERT_REMEMBER);
            Collapse(window, ChildTop(window, IDC_CERT_VIEW),
                     ChildTop(window, IDC_CERT_VIEW) - ChildTop(window, IDC_CERT_REMEMBER));
        }
        Hide(window, IDOK);
        SendMessageW(window, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(window, IDNO), TRUE);
    }
}

static void DrawBannerIcon(HWND window, HDC dc, int banner)
{
    HWND control = GetDlgItem(window, banner);
    HICON icon = control ? (HICON)SendMessageW(control, STM_GETICON, 0, 0) : NULL;
    ICONINFO info;
    BITMAP bitmap = { 0 };
    RECT rect;
    if (!icon || !GetIconInfo(icon, &info))
        return;
    GetObjectW(info.hbmColor ? info.hbmColor : info.hbmMask, sizeof(bitmap), &bitmap);
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (info.hbmMask)
        DeleteObject(info.hbmMask);
    GetWindowRect(control, &rect);
    MapWindowPoints(NULL, window, (POINT *)&rect, 2);
    DrawIconEx(dc, (rect.left + rect.right - bitmap.bmWidth) / 2, (rect.top + rect.bottom - bitmap.bmWidth) / 2, icon,
               bitmap.bmWidth, bitmap.bmWidth, 0, NULL, DI_NORMAL);
}

void RdpClientPaintBanner(HWND window, int icon, int height, COLORREF left, COLORREF right)
{
    PAINTSTRUCT paint;
    RECT client, banner = { 0, 0, 0, height };
    TRIVERTEX vertices[2];
    GRADIENT_RECT gradient = { 0, 1 };
    HDC dc = BeginPaint(window, &paint);
    if (!dc)
        return;
    GetClientRect(window, &client);
    MapDialogRect(window, &banner);
    vertices[0].x = 0;
    vertices[0].y = 0;
    vertices[0].Red = (COLOR16)(GetRValue(left) << 8);
    vertices[0].Green = (COLOR16)(GetGValue(left) << 8);
    vertices[0].Blue = (COLOR16)(GetBValue(left) << 8);
    vertices[0].Alpha = 0;
    vertices[1].x = client.right;
    vertices[1].y = banner.bottom;
    vertices[1].Red = (COLOR16)(GetRValue(right) << 8);
    vertices[1].Green = (COLOR16)(GetGValue(right) << 8);
    vertices[1].Blue = (COLOR16)(GetBValue(right) << 8);
    vertices[1].Alpha = 0;
    GradientFill(dc, vertices, ARRAYSIZE(vertices), &gradient, 1, GRADIENT_FILL_RECT_H);
    DrawBannerIcon(window, dc, icon);
    EndPaint(window, &paint);
}

static INT_PTR CALLBACK PromptProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    CERT_PROMPT *prompt = (CERT_PROMPT *)GetWindowLongPtrW(window, DWLP_USER);
    int id;
    switch (message)
    {
    case WM_INITDIALOG:
        prompt = (CERT_PROMPT *)lParam;
        assert(prompt);
        SetWindowLongPtrW(window, DWLP_USER, (LONG_PTR)prompt);
        InitPrompt(window, prompt);
        return FALSE;
    case WM_PAINT:
        RdpClientPaintBanner(window, IDC_CERT_BANNER, CERT_BANNER_HEIGHT, RDPCLIENT_BANNER_WARNING_LEFT,
                             RDPCLIENT_BANNER_WARNING_RIGHT);
        return TRUE;
    case WM_CTLCOLORSTATIC:
        id = GetDlgCtrlID((HWND)lParam);
        if (id != IDC_CERT_BANNER && id != IDC_CERT_HEADER)
            return FALSE;
        SetBkMode((HDC)wParam, TRANSPARENT);
        SetTextColor((HDC)wParam, RGB(0, 0, 0));
        return (INT_PTR)GetStockObject(NULL_BRUSH);
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_CERT_VIEW:
            if (prompt)
            {
                CryptUIDlgViewContext(CERT_STORE_CERTIFICATE_CONTEXT, (void *)prompt->Certificate, window, NULL, 0,
                                      NULL);
            }
            return TRUE;
        case IDYES:
            EndDialog(window, IsDlgButtonChecked(window, IDC_CERT_REMEMBER) == BST_CHECKED ? RdpClientCertRemember
                                                                                         : RdpClientCertAccept);
            return TRUE;
        case IDNO:
        case IDOK:
        case IDCANCEL:
            EndDialog(window, RdpClientCertRefuse);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

RDPCLIENT_CERT_ANSWER RdpClientCertificatePrompt(HINSTANCE instance, HWND owner, const char *host, const BYTE *der,
                                                 size_t size, DWORD error, BOOL refuse)
{
    CERT_PROMPT prompt;
    PCCERT_CHAIN_CONTEXT chain;
    INT_PTR result = -1;
    UINT i;
    assert(host);
    assert(der);
    assert(error != ERROR_SUCCESS);
    ZeroMemory(&prompt, sizeof(prompt));
    prompt.Instance = instance;
    prompt.Host = host;
    prompt.Error = error;
    prompt.Refuse = refuse;
    if (size > MAXDWORD)
        return RdpClientCertRefuse;
    prompt.Certificate = CertCreateCertificateContext(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, der, (DWORD)size);
    if (!prompt.Certificate)
        return RdpClientCertRefuse;
    if (GetChain(prompt.Certificate, &chain) == ERROR_SUCCESS)
    {
        prompt.TimeInvalid = (chain->TrustStatus.dwErrorStatus & CERT_TRUST_IS_NOT_TIME_VALID) != 0;
        CertFreeCertificateChain(chain);
    }
    if (RdpClientGlyphsStart())
    {
        result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_CERTIFICATE), owner, PromptProc, (LPARAM)&prompt);
        for (i = 0; i < ARRAYSIZE(prompt.Icons); ++i)
        {
            if (prompt.Icons[i])
                DestroyIcon(prompt.Icons[i]);
        }
        RdpClientGlyphsStop();
    }
    CertFreeCertificateContext(prompt.Certificate);
    if (refuse || (result != RdpClientCertAccept && result != RdpClientCertRemember))
        return RdpClientCertRefuse;
    return (RDPCLIENT_CERT_ANSWER)result;
}

static DWORD Verify(freerdp *instance, const char *host, const char *pem, DWORD flags)
{
    rdpCertificate *certificate;
    rdpSettings *settings;
    RDPCLIENT_CERT_ANSWER answer;
    BYTE *der = NULL;
    size_t size = 0;
    DWORD error, result = 0;
    BOOL refuse;
    assert(instance);
    assert(instance->context);
    if (!host || !pem || !(flags & VERIFY_CERT_FLAG_FP_IS_PEM))
        return 0;
    settings = instance->context->settings;
    certificate = freerdp_certificate_new_from_pem(pem);
    if (certificate)
        der = freerdp_certificate_get_der(certificate, &size);
    freerdp_certificate_free(certificate);
    if (!der)
        return 0;
    refuse = freerdp_settings_get_uint32(settings, FreeRDP_AuthenticationLevel) == 1;
    error = RdpClientCertificatePolicy(der, size, host);
    if (error == ERROR_SUCCESS)
        result = 2;
    else if (!refuse && RdpClientCertificateKnown(host, der, size))
        result = 2;
    else
    {
        answer = RdpClientCertificatePrompt(GetModuleHandleW(NULL), NULL, host, der, size, error, refuse);
        if (answer == RdpClientCertRemember)
            (void)RdpClientRememberCertificate(host, der, size);
        result = answer == RdpClientCertRefuse ? 0 : 2;
    }
    free(der);
    return result;
}

DWORD RdpClientVerifyCertificate(freerdp *instance, const char *host, UINT16 port, const char *commonName,
                                 const char *subject, const char *issuer, const char *fingerprint, DWORD flags)
{
    UNREFERENCED_PARAMETER(port);
    UNREFERENCED_PARAMETER(commonName);
    UNREFERENCED_PARAMETER(subject);
    UNREFERENCED_PARAMETER(issuer);
    return Verify(instance, host, fingerprint, flags);
}

DWORD RdpClientVerifyChangedCertificate(freerdp *instance, const char *host, UINT16 port, const char *commonName,
                                        const char *subject, const char *issuer, const char *fingerprint,
                                        const char *oldSubject, const char *oldIssuer, const char *oldFingerprint,
                                        DWORD flags)
{
    UNREFERENCED_PARAMETER(port);
    UNREFERENCED_PARAMETER(commonName);
    UNREFERENCED_PARAMETER(subject);
    UNREFERENCED_PARAMETER(issuer);
    UNREFERENCED_PARAMETER(oldSubject);
    UNREFERENCED_PARAMETER(oldIssuer);
    UNREFERENCED_PARAMETER(oldFingerprint);
    return Verify(instance, host, fingerprint, flags);
}

BOOL RdpClientUseCertificateDialog(rdpContext *context)
{
    assert(context);
    assert(context->instance);
    if (!freerdp_settings_set_bool(context->settings, FreeRDP_CertificateCallbackPreferPEM, TRUE))
        return FALSE;
    context->instance->VerifyCertificateEx = RdpClientVerifyCertificate;
    context->instance->VerifyChangedCertificateEx = RdpClientVerifyChangedCertificate;
    return TRUE;
}
