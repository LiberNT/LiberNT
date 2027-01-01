/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interleave a seek with each file-backed send path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "transmit.h"

static FILE_OBJECT File;
static ULONG Reads;

static NTSTATUS
Read(HANDLE Handle, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, BOOLEAN MovesPosition)
{
    HOST_CHECK(Handle == &File && Length && Offset->QuadPart == 10 + Reads);
    *(PUCHAR)Buffer = (UCHAR)Reads;
    Iosb->Status = STATUS_SUCCESS;
    Iosb->Information = 1;
    if (MovesPosition)
        File.CurrentByteOffset.QuadPart = Offset->QuadPart + 1;
    /* The other handle seeks immediately after the first read releases the lock */
    if (++Reads == 1)
        File.CurrentByteOffset.QuadPart = 12345;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
LntReadFileAt(HANDLE Handle, HANDLE Event, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset)
{
    return Read(Handle, Iosb, Buffer, Length, Offset, FALSE);
}

NTSTATUS NTAPI
ZwReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Iosb, PVOID Buffer,
           ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    return Read(Handle, Iosb, Buffer, Length, Offset, TRUE);
}

NTSTATUS NTAPI
FsRtlGetFileSize(PFILE_OBJECT FileObject, PLARGE_INTEGER FileSize)
{
    HOST_CHECK(FileObject == &File);
    FileSize->QuadPart = 12;
    return STATUS_SUCCESS;
}

static VOID
CheckPosition(ULONG Path, IO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(Iosb.Status == STATUS_SUCCESS && Iosb.Information == 2);
    HOST_CHECK(Reads == 2 && Sends == (Path == 2 ? 1 : 2));
    HOST_CHECK(SentBytes == 2 && Sent[0] == 0 && Sent[1] == 1);
    HOST_CHECK_MSG(File.CurrentByteOffset.QuadPart == 12345, "path %u, position %lld", Path,
                   (long long)File.CurrentByteOffset.QuadPart);
    File.CurrentByteOffset.QuadPart = 7;
    Reads = 0;
}

int main(void)
{
    AFD_TRANSMIT_PACKET_ELEMENT_INFO Element = {0};
    AFD_TRANSMIT_PACKETS_INFO Packets = {0};
    AFD_TRANSMIT_FILE_INFO Info = {{{0}}};
    ULONG Path;

    File.Flags = FO_SYNCHRONOUS_IO;
    File.CurrentByteOffset.QuadPart = 7;
    Info.Offset.QuadPart = Element.FileOffset.QuadPart = 10;
    Info.FileHandle = Element.Address = (ULONG_PTR)&File;
    Info.WriteLength = Element.Length = 2;
    Element.Flags = AFD_TP_ELEMENT_FILE;
    Packets.Elements = (ULONG_PTR)&Element;
    Packets.ElementCount = 1;

    OpenSocket(FALSE);
    CheckPosition(0, Transmit(AfdTransmitFile, &Info, sizeof(Info)));
    for (Path = 1; Path <= 2; Path++)
    {
        OpenSocket(Path == 2);
        CheckPosition(Path, Transmit(AfdTransmitPackets, &Packets, sizeof(Packets)));
    }
    return HOST_CHECK_DONE();
}
