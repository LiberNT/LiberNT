# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The debugger writes no file request on a serial terminal that nobody has answered from
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'ntos/kd/kdtransport.c').read_text()


def body(name):
    start = source.index('\n' + name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define NULL ((void *)0)
#define CHECK(x) do { if (!(x)) { printf("%d: %s failed\n", __LINE__, #x); exit(1); } } while (0)
#define PACKET_LEADER 0x30303030
#define PACKET_TRAILING_BYTE 0xAA
#define PACKET_TYPE_KD_FILE_IO 11
#define PACKET_MAX_SIZE 4000
#define INITIAL_PACKET_ID 0x80800000
#define DbgKdCreateFileApi 0x3430
#define _In_
#define _In_opt_
#define _In_reads_bytes_(x)
typedef unsigned char BOOLEAN, UCHAR;
typedef char CHAR;
typedef const char *PCCH;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef struct { USHORT Length, MaximumLength; CHAR *Buffer; } STRING, *PSTRING;
typedef struct { ULONG PacketLeader; USHORT PacketType, ByteCount; ULONG PacketId, Checksum; } KD_PACKET;
typedef struct { ULONG ApiNumber; ULONG Status; unsigned char u[56]; } DBGKD_FILE_IO, *PDBGKD_FILE_IO;
static struct { BOOLEAN Net, Serial; } KdpDebugMode;
static struct { int Unused; } SerialPortInfo;
static ULONG KdpFileIoPacketId = INITIAL_PACKET_ID;
static ULONG KdpFileIoApiNumber;
static BOOLEAN KdpFileIoHostAbsent;
static BOOLEAN KdpFileIoHostUnknown = TRUE;
static BOOLEAN TerminalAnswered;
static ULONG SerialBytes, NetBytes;
static void KdPortPutBufferEx(void *Port, PCCH Buffer, ULONG Length) { (void)Port; (void)Buffer; SerialBytes += Length; }
static void KdpNetSendBytes(PCCH Buffer, ULONG Length) { (void)Buffer; NetBytes += Length; }
static BOOLEAN KdpNetQueryAttached(void *A, void *B) { (void)A; (void)B; return FALSE; }
static BOOLEAN KdpNetIsReady(void) { return FALSE; }
static BOOLEAN KdpFileRequestInProgress(void) { return FALSE; }
__attribute__((unused)) static BOOLEAN KdpTerminalHasAnswered(void) { return TerminalAnswered; }
static BOOLEAN KdpFileIoNetAttached(void) { @NET@ }
@SERIALHOST@
static BOOLEAN KdpFileIoTransportReady(void) { @READY@ }
static void KdpFileIoPut(PCCH Buffer, ULONG Length) { @PUT@ }
static ULONG KdpFileIoChecksum(PCCH Buffer, ULONG Length) { @SUM@ }
static void KdpSendFileIoPacket(PSTRING MessageHeader, PSTRING MessageData) { @SEND@ }
static CHAR ImageName[] = "\\SystemRoot\\system32\\drivers\\BasicDisplay.sys";
static void SendCreate(void)
{
    DBGKD_FILE_IO FileIo;
    STRING Header = { sizeof(FileIo), sizeof(FileIo), (CHAR *)&FileIo };
    STRING Data = { sizeof(ImageName), sizeof(ImageName), ImageName };

    memset(&FileIo, 0, sizeof(FileIo));
    FileIo.ApiNumber = DbgKdCreateFileApi;
    KdpSendFileIoPacket(&Header, &Data);
}
int main(void) {
    KdpDebugMode.Serial = TRUE;

    /* Nobody has sent a byte on the line: what is on the other end is a person reading the log */
    SendCreate();
    if (SerialBytes != 0) { printf("a file request went out as %u raw bytes on an unanswered serial terminal\n", SerialBytes); return 1; }

    /* A host relaying the terminal makes itself known by sending */
    TerminalAnswered = TRUE;
    SendCreate();
    CHECK(SerialBytes == sizeof(KD_PACKET) + sizeof(DBGKD_FILE_IO) + sizeof(ImageName) + 1);

    /* A request asked for at the prompt goes out even before anything was read back */
    TerminalAnswered = FALSE;
    SerialBytes = 0;
    KdpFileIoHostUnknown = FALSE;
    SendCreate();
    CHECK(SerialBytes != 0);

    /* A host that never answered a create is not asked again */
    SerialBytes = 0;
    TerminalAnswered = TRUE;
    KdpFileIoHostAbsent = TRUE;
    SendCreate();
    CHECK(SerialBytes == 0);
    CHECK(NetBytes == 0);
    return 0;
}
'''
serial_host = ''
if '\nKdpFileIoSerialHost(' in source:
    serial_host = 'static BOOLEAN KdpFileIoSerialHost(void) { ' + body('KdpFileIoSerialHost') + ' }'
fixture = fixture.replace('@SERIALHOST@', serial_host)
for marker, name in (('@NET@', 'KdpFileIoNetAttached'), ('@READY@', 'KdpFileIoTransportReady'),
                     ('@PUT@', 'KdpFileIoPut'), ('@SUM@', 'KdpFileIoChecksum'), ('@SEND@', 'KdpSendFileIoPacket')):
    fixture = fixture.replace(marker, body(name))
with tempfile.TemporaryDirectory(prefix='kd-file-io-silent-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True, timeout=10)
