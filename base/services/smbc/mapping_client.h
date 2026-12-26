/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The user-mode end of the control channel: one command and its reply
 *              through the redirector's control device (mapping_control.h has the wire
 *              and the splitter). Header-only, included by the provider (ntlanman) and
 *              by wkssvc.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef _MAPPING_CLIENT_H_
#define _MAPPING_CLIENT_H_

#include "mapping_control.h"

/* one command and its reply; Reply (ReplySize characters) gets the engine's text, NUL-terminated,
 * *ReplyChars its length with the NUL. NO_ERROR or a Win32 error: ERROR_NO_NETWORK when the
 * redirector is not loaded or the engine is not attached, the driver's error when the IOCTL fails. */
static inline
DWORD
SmbcCtlExecuteWait(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars, ULONG TimeoutMs)
{
    SMBC_CTL_VERSION_QUERY VersionQuery;
    SMBC_CTL_VERSION_INFO VersionInfo;
    SMBC_CTL_ECHO_REQUEST *EchoRequest;
    SMBC_CTL_ECHO_REPLY *EchoReply;
    UCHAR Buffer[sizeof(SMBC_CTL_ECHO_REPLY) + SMBC_CTL_MAX_PAYLOAD];
    WCHAR Payload[SMBC_CTL_PAYLOAD_CHARS + 1];
    HANDLE Device;
    DWORD Returned, Error, RequestChars, ReplyCharsReturned;

    Reply[0] = 0;
    *ReplyChars = 0;
    RequestChars = (DWORD)wcslen(Request);
    if (RequestChars >= SMBC_CTL_PAYLOAD_CHARS)
        return ERROR_INVALID_PARAMETER;

    Device = CreateFileW(SMBC_CTL_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
        if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
            return ERROR_NO_NETWORK;
        return Error;
    }

    VersionQuery.Size = sizeof(VersionQuery);
    VersionQuery.Reserved = 0;
    ZeroMemory(&VersionInfo, sizeof(VersionInfo));
    Returned = 0;
    if (!DeviceIoControl(Device, SMBC_CTL_VERSION, &VersionQuery, sizeof(VersionQuery),
                         &VersionInfo, sizeof(VersionInfo), &Returned, NULL))
    {
        Error = GetLastError();
        CloseHandle(Device);
        return Error;
    }
    if (Returned < sizeof(VersionInfo) || VersionInfo.Version != SMBC_CTL_PROTOCOL_VERSION)
    {
        CloseHandle(Device);
        return ERROR_INVALID_LEVEL;
    }
    if (!(VersionInfo.Flags & SMBC_CTL_ENGINE_ATTACHED))
    {
        CloseHandle(Device);
        return ERROR_NO_NETWORK;
    }

    EchoRequest = (SMBC_CTL_ECHO_REQUEST *)Buffer;
    EchoRequest->Size = sizeof(SMBC_CTL_ECHO_REQUEST) + (RequestChars + 1) * sizeof(WCHAR);
    EchoRequest->TimeoutMs = TimeoutMs;
    EchoRequest->PayloadLength = (RequestChars + 1) * sizeof(WCHAR);
    EchoRequest->Reserved = 0;
    CopyMemory(EchoRequest + 1, Request, EchoRequest->PayloadLength);
    Returned = 0;
    if (!DeviceIoControl(Device, SMBC_CTL_ECHO, Buffer, EchoRequest->Size, Buffer, sizeof(Buffer), &Returned, NULL))
    {
        Error = GetLastError();
        CloseHandle(Device);
        SecureZeroMemory(Buffer, sizeof(Buffer));
        return Error;
    }
    CloseHandle(Device);

    EchoReply = (SMBC_CTL_ECHO_REPLY *)Buffer;
    if (Returned < sizeof(SMBC_CTL_ECHO_REPLY) || (EchoReply->PayloadLength & 1) != 0 ||
        EchoReply->PayloadLength > SMBC_CTL_MAX_PAYLOAD ||
        sizeof(SMBC_CTL_ECHO_REPLY) + EchoReply->PayloadLength > Returned)
        return ERROR_INVALID_DATA;
    ReplyCharsReturned = EchoReply->PayloadLength / sizeof(WCHAR);
    if (ReplyCharsReturned == 0)
        return ERROR_INVALID_DATA;
    CopyMemory(Payload, EchoReply + 1, ReplyCharsReturned * sizeof(WCHAR));
    Payload[ReplyCharsReturned] = 0;    /* the engine terminates; the client does not trust it */
    wcsncpy(Reply, Payload, ReplySize - 1);
    Reply[ReplySize - 1] = 0;
    *ReplyChars = (ULONG)wcslen(Reply) + 1;
    SecureZeroMemory(Buffer, sizeof(Buffer));
    return NO_ERROR;
}

static inline
DWORD
SmbcCtlExecute(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars)
{
    return SmbcCtlExecuteWait(Request, Reply, ReplySize, ReplyChars, SMBC_CTL_TIMEOUT_MS);
}

#endif /* _MAPPING_CLIENT_H_ */
