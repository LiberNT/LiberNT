/*
 * PROJECT:     LiberNT SMB tools
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Prove the mrxsmb channel without SMB: an ECHO through the redirector
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Sends IOCTL_SMB2_ECHO to the redirector's control device: the driver queues
 * the payload as an ECHO upcall, the engine answers with the same bytes and the
 * tool prints what came back. With --timeout the same request is made while the
 * engine is stopped and the tool reports the error the driver returns once the
 * budget is over. Design: M1a-channel-design.md, section 9.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mrxsmb.h"

/* Win32 mappings of STATUS_IO_TIMEOUT: Windows' ERROR_TIMEOUT (1460, not named in psdk/winerror.h)
 * and ReactOS' ERROR_SEM_TIMEOUT (sdk/lib/rtl/error.c) */
#define SMBC_ERROR_TIMEOUT 1460

static int
RunEcho(const char *Payload, BOOL TimeoutMode)
{
    PUCHAR Buffer;
    PSMB2_ECHO_REQUEST Request;
    PSMB2_ECHO_REPLY Reply;
    SIZE_T PayloadLength = strlen(Payload);
    HANDLE Device;
    DWORD Returned = 0, Error, Start, Elapsed;
    BOOL Ok;
    int Result = 1;

    if (PayloadLength > SMB2_RDR_MAX_ECHO_PAYLOAD)
    {
        fprintf(stderr, "smbc-echo: payload longer than %lu bytes\n", (ULONG)SMB2_RDR_MAX_ECHO_PAYLOAD);
        return 2;
    }

    Buffer = malloc(sizeof(SMB2_ECHO_REPLY) + SMB2_RDR_MAX_ECHO_PAYLOAD);
    if (Buffer == NULL)
    {
        fprintf(stderr, "smbc-echo: out of memory\n");
        return 1;
    }
    memset(Buffer, 0, sizeof(SMB2_ECHO_REPLY) + SMB2_RDR_MAX_ECHO_PAYLOAD);
    Request = (PSMB2_ECHO_REQUEST)Buffer;
    Request->Size = sizeof(SMB2_ECHO_REQUEST) + (ULONG)PayloadLength;
    Request->TimeoutMs = 0; /* the driver's budget */
    Request->PayloadLength = (ULONG)PayloadLength;
    memcpy(Request + 1, Payload, PayloadLength);

    Device = CreateFile(SMB2_RDR_USER_DEVICE_NAME_A, GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
    {
        fprintf(stderr, "smbc-echo: cannot open %s, error %lu\n", SMB2_RDR_USER_DEVICE_NAME_A, GetLastError());
        free(Buffer);
        return 1;
    }

    if (TimeoutMode)
        printf("smbc-echo: waiting up to the driver's budget of %lu ms\n", (ULONG)SMB2_RDR_BUDGET_MS);
    Start = GetTickCount();
    Ok = DeviceIoControl(Device, IOCTL_SMB2_ECHO, Buffer, Request->Size, Buffer,
                         sizeof(SMB2_ECHO_REPLY) + SMB2_RDR_MAX_ECHO_PAYLOAD, &Returned, NULL);
    Elapsed = GetTickCount() - Start;
    Error = GetLastError();
    CloseHandle(Device);

    if (!Ok)
    {
        printf("smbc-echo: IOCTL_SMB2_ECHO failed with error %lu after %lu ms", Error, Elapsed);
        if (Error == SMBC_ERROR_TIMEOUT || Error == ERROR_SEM_TIMEOUT)
            printf(" (STATUS_IO_TIMEOUT: the budget of %lu ms is over)", (ULONG)SMB2_RDR_BUDGET_MS);
        else if (Error == ERROR_NETNAME_DELETED)
            printf(" (STATUS_CONNECTION_DISCONNECTED: the engine is gone)");
        else if (Error == ERROR_NOT_READY)
            printf(" (STATUS_DEVICE_NOT_READY)");
        printf("\n");
        free(Buffer);
        return 1;
    }

    Reply = (PSMB2_ECHO_REPLY)Buffer;
    if (Returned < sizeof(SMB2_ECHO_REPLY) || Reply->Size != Returned ||
        Reply->PayloadLength != Returned - sizeof(SMB2_ECHO_REPLY))
    {
        printf("smbc-echo: bad reply (%lu bytes)\n", Returned);
    }
    else
    {
        printf("smbc-echo: xid %I64u echoed %lu bytes in %lu ms: %.*s\n",
               Reply->Xid, Reply->PayloadLength, Elapsed, (int)Reply->PayloadLength, (char *)(Reply + 1));
        Result = 0;
    }
    free(Buffer);
    return Result;
}

int main(int argc, char **argv)
{
    const char *Payload = "hello";
    BOOL TimeoutMode = FALSE;
    int i;

    for (i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--timeout") == 0)
            TimeoutMode = TRUE;
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0)
        {
            printf("usage: smbc-echo [--timeout] [payload]\n");
            return 0;
        }
        else
            Payload = argv[i];
    }

    return RunEcho(Payload, TimeoutMode);
}
