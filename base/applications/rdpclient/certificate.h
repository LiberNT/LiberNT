/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the remote computer's certificate and ask the user as Remote Desktop Connection does
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <freerdp/freerdp.h>

typedef enum RDPCLIENT_CERT_ANSWER
{
    RdpClientCertRefuse,
    RdpClientCertAccept,
    RdpClientCertRemember
} RDPCLIENT_CERT_ANSWER;

DWORD RdpClientCertificatePolicy(const BYTE *der, size_t size, const char *host);
BOOL RdpClientCertificateKnown(const char *host, const BYTE *der, size_t size);
BOOL RdpClientRememberCertificate(const char *host, const BYTE *der, size_t size);
RDPCLIENT_CERT_ANSWER RdpClientCertificatePrompt(HINSTANCE instance, HWND owner, const char *host, const BYTE *der,
                                                 size_t size, DWORD error, BOOL refuse);
DWORD RdpClientVerifyCertificate(freerdp *instance, const char *host, UINT16 port, const char *commonName,
                                 const char *subject, const char *issuer, const char *fingerprint, DWORD flags);
DWORD RdpClientVerifyChangedCertificate(freerdp *instance, const char *host, UINT16 port, const char *commonName,
                                        const char *subject, const char *issuer, const char *fingerprint,
                                        const char *oldSubject, const char *oldIssuer, const char *oldFingerprint,
                                        DWORD flags);
BOOL RdpClientUseCertificateDialog(rdpContext *context);
void RdpClientPaintBanner(HWND window, int icon);
