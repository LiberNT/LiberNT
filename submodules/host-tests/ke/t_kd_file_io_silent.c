/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The debugger writes no file request on a serial terminal that nobody has answered from
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/kd/kdtransport.c"
#include <hostrt.h>

KDP_DEBUG_MODE KdpDebugMode;
CPPORT SerialPortInfo;
static BOOLEAN TerminalAnswered;
static ULONG SerialBytes, NetBytes;
static CHAR ImageName[] = "\\SystemRoot\\system32\\drivers\\BasicDisplay.sys";

VOID NTAPI KdPortPutBufferEx(PCPPORT PortInformation, PCCH Buffer, ULONG Length)
{
    HOST_CHECK(PortInformation == &SerialPortInfo && Buffer != NULL);
    SerialBytes += Length;
}

BOOLEAN NTAPI KdPortGetByteEx(PCPPORT PortInformation, PUCHAR ByteReceived)
{
    (void)PortInformation; (void)ByteReceived;
    return FALSE;
}

VOID KdpNetSendBytes(PCCH Buffer, ULONG Length)
{
    (void)Buffer;
    NetBytes += Length;
}

BOOLEAN KdpNetQueryAttached(PULONG Columns, PULONG Rows) { (void)Columns; (void)Rows; return FALSE; }
BOOLEAN KdpNetIsReady(VOID) { return FALSE; }
BOOLEAN KdpFileRequestInProgress(VOID) { return FALSE; }
BOOLEAN KdpTerminalHasAnswered(VOID) { return TerminalAnswered; }

static VOID SendCreate(VOID)
{
    DBGKD_FILE_IO FileIo;
    STRING Header = { sizeof(FileIo), sizeof(FileIo), (PCHAR)&FileIo };
    STRING Data = { sizeof(ImageName), sizeof(ImageName), ImageName };

    RtlZeroMemory(&FileIo, sizeof(FileIo));
    FileIo.ApiNumber = DbgKdCreateFileApi;
    KdSendPacket(PACKET_TYPE_KD_FILE_IO, &Header, &Data, NULL);
}

int main(void)
{
    KdpDebugMode.Serial = TRUE;

    /* Nobody has sent a byte on the line: what is on the other end is a person reading the log */
    SendCreate();
    HOST_CHECK_MSG(SerialBytes == 0, "a file request went out as %u raw bytes on an unanswered serial terminal", SerialBytes);

    /* A host relaying the terminal makes itself known by sending */
    TerminalAnswered = TRUE;
    SendCreate();
    HOST_CHECK_MSG(SerialBytes == sizeof(KD_PACKET) + sizeof(DBGKD_FILE_IO) + sizeof(ImageName) + 1, "%u bytes sent", SerialBytes);

    /* A request asked for at the prompt goes out even before anything was read back */
    TerminalAnswered = FALSE;
    SerialBytes = 0;
    KdpFileIoHostUnknown = FALSE;
    SendCreate();
    HOST_CHECK(SerialBytes != 0);

    /* A host that never answered a create is not asked again */
    SerialBytes = 0;
    TerminalAnswered = TRUE;
    KdpFileIoHostAbsent = TRUE;
    SendCreate();
    HOST_CHECK(SerialBytes == 0);
    HOST_CHECK(NetBytes == 0);
    return HOST_CHECK_DONE();
}
