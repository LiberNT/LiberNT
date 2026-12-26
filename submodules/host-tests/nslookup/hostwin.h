/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Windows types and routines nslookup needs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <arpa/inet.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef int BOOL;
typedef char CHAR, *PCHAR, *PSTR;
typedef unsigned char UCHAR, *PUCHAR;
typedef short SHORT, *PSHORT;
typedef unsigned short USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG, DWORD;
typedef void *HANDLE, *PVOID;
typedef int SOCKET;
typedef struct sockaddr SOCKADDR;
typedef struct sockaddr_in SOCKADDR_IN;
typedef struct sockaddr_in6 SOCKADDR_IN6;
typedef union { SOCKADDR_IN Ipv4; SOCKADDR_IN6 Ipv6; unsigned short si_family; } SOCKADDR_INET;
typedef struct { union { UCHAR Byte[16]; } u; } IN6_ADDR;
typedef struct { union { struct { UCHAR s_b1, s_b2, s_b3, s_b4; } S_un_b; } S_un; } IN_ADDR;
typedef struct { int unused; } WSADATA;
typedef struct { CHAR DomainName[132]; struct { struct { CHAR String[16]; } IpAddress; } DnsServerList; } FIXED_INFO, *PFIXED_INFO;

typedef struct _IP_ADAPTER_ADDRESSES
{
    struct _IP_ADAPTER_ADDRESSES *Next;
    int OperStatus;
    ULONG Ipv4Metric, Ipv6IfIndex;
    struct { struct { SOCKADDR *lpSockaddr; } Address; } *FirstDnsServerAddress;
} *PIP_ADAPTER_ADDRESSES;

#define IfOperStatusUp 1
#define GAA_FLAG_SKIP_ANYCAST 2
#define GAA_FLAG_SKIP_MULTICAST 4
#define GAA_FLAG_SKIP_FRIENDLY_NAME 32
#define GetAdaptersAddresses(family, flags, reserved, list, size) ERROR_NOT_SUPPORTED
#define ERROR_NOT_SUPPORTED 50
#define FALSE 0
#define TRUE 1
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define NO_ERROR 0
#define ERROR_BUFFER_OVERFLOW 111
#define MAKEWORD(low, high) ((low) | (high) << 8)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define _T(text) text
#define _tprintf printf
#define _istspace(c) isspace((unsigned char)(c))
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define RtlZeroMemory(data, size) memset(data, 0, size)
#define CopyMemory memcpy
#define GetProcessHeap() NULL
#define HeapAlloc(heap, flags, size) malloc(size)
#define HeapFree(heap, flags, data) free(data)
#define WSAStartup(version, data) 0
#define WSACleanup()
#define WSAGetLastError() WSAETIMEDOUT
#define closesocket(s)
#define socket(family, type, protocol) 3
#define bind(s, address, length) 0
#define setsockopt(s, level, option, value, length) 0
#define sendto host_sendto
#define recvfrom host_recvfrom

enum
{
    WSAEACCES,
    WSAEADDRNOTAVAIL,
    WSAEAFNOSUPPORT,
    WSAECONNABORTED,
    WSAECONNRESET,
    WSAEDESTADDRREQ,
    WSAEFAULT,
    WSAEHOSTUNREACH,
    WSAEINPROGRESS,
    WSAEINTR,
    WSAEINVAL,
    WSAEMSGSIZE,
    WSAENETDOWN,
    WSAENETRESET,
    WSAENETUNREACH,
    WSAENOBUFS,
    WSAENOTCONN,
    WSAENOTSOCK,
    WSAEOPNOTSUPP,
    WSAESHUTDOWN,
    WSAETIMEDOUT,
    WSAEWOULDBLOCK,
    WSANOTINITIALISED,
};

int host_sendto(SOCKET s, const char *data, int length, int flags, const SOCKADDR *to, int to_length);
int host_recvfrom(SOCKET s, char *data, int length, int flags, SOCKADDR *from, int *from_length);
ULONG GetNetworkParams(PFIXED_INFO info, PULONG length);
