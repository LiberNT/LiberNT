/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Control interface between lxrun and the lxcore driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define LX_DEVICE_NAME        L"\\Device\\lxcore"
#define LX_DOS_DEVICE_NAME    L"\\DosDevices\\lxcore"
#define LX_USER_DEVICE_NAME   L"\\\\.\\lxcore"
#define LX_USER_PTY_NAME      L"\\\\.\\lxcore\\pty"
#define LX_PTY_FILE_NAME      L"\\pty"
#define LX_SERVICE_NAME       L"lxcore"

#define IOCTL_LX_CREATE_PROCESS CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_LX_PTY_RESIZE     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_LX_QUERY_INSTANCE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define LX_CREATE_PROCESS_VERSION 6

#define LX_CREATE_BOOT          0x00000001
#define LX_CREATE_NEW_INSTANCE  0x00000002
#define LX_CREATE_TRACE         0x00000004
#define LX_CREATE_TRACE_ALL     0x00000008
#define LX_CREATE_JOIN          0x00000010
#define LX_CREATE_USER          0x00000020
#define LX_CREATE_SEARCH_PATH   0x00000040
#define LX_CREATE_RUNTIME_DIR   0x00000080

#define LX_CREATE_MAX_GROUPS    32

typedef struct _LX_CREATE_PROCESS_IN
{
    ULONG Size;
    ULONG Version;
    HANDLE StdHandles[3];
    HANDLE Pty;
    ULONG RootOffset;
    ULONG RootLength;
    ULONG CwdOffset;
    ULONG CwdLength;
    ULONG FileOffset;
    ULONG FileLength;
    ULONG ArgOffset;
    ULONG ArgLength;
    ULONG ArgCount;
    ULONG EnvOffset;
    ULONG EnvLength;
    ULONG EnvCount;
    ULONG TtyMask;
    USHORT Rows;
    USHORT Columns;
    ULONG Flags;
    ULONG InteropFlags;
    HANDLE Broker;
    HANDLE Ready;
    ULONG Uid;
    ULONG Gid;
    ULONG GroupCount;
    ULONG Groups[LX_CREATE_MAX_GROUPS];
} LX_CREATE_PROCESS_IN, *PLX_CREATE_PROCESS_IN;

typedef struct _LX_PTY_SIZE
{
    USHORT Rows;
    USHORT Columns;
} LX_PTY_SIZE, *PLX_PTY_SIZE;

typedef struct _LX_CREATE_PROCESS_OUT
{
    HANDLE ProcessHandle;
    ULONG ProcessId;
    ULONG Reserved;
} LX_CREATE_PROCESS_OUT, *PLX_CREATE_PROCESS_OUT;

#define LX_INSTANCE_RUNNING     0x00000001
#define LX_INSTANCE_BOOTED      0x00000002

typedef struct _LX_QUERY_INSTANCE_OUT
{
    ULONG Flags;
} LX_QUERY_INSTANCE_OUT, *PLX_QUERY_INSTANCE_OUT;

#define IOCTL_LX_WIN_ATTACH     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x810, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_LX_WIN_RECEIVE    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x811, METHOD_OUT_DIRECT, FILE_ANY_ACCESS)
#define IOCTL_LX_WIN_SEND       CTL_CODE(FILE_DEVICE_UNKNOWN, 0x812, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define LX_STREAM_DEVICE_NAME   L"\\Device\\lxstream"
#define LX_STREAM_DOS_NAME      L"\\DosDevices\\lxstream"
#define LX_USER_STREAM_NAME     L"\\\\.\\lxstream\\interop"
#define LX_INTEROP_FILE_NAME    L"\\interop"
#define IOCTL_LX_TAKE           CTL_CODE(FILE_DEVICE_UNKNOWN, 0x830, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_LX_REPLY          CTL_CODE(FILE_DEVICE_UNKNOWN, 0x831, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_LX_MOUNTS         CTL_CODE(FILE_DEVICE_UNKNOWN, 0x832, METHOD_BUFFERED, FILE_READ_ACCESS)

typedef struct _LX_TAKE
{
    HANDLE Streams[3];
    HANDLE Cancel;
} LX_TAKE;

typedef struct _LX_REPLY
{
    ULONG64 Id;
    ULONG Started;
    ULONG Result;
} LX_REPLY;

typedef struct _LX_PACKET
{
    ULONG64 Id;
    ULONG Args, ArgCount;
    ULONG Env, EnvCount;
    ULONG Maps;
    CHAR Application[4096];
    CHAR Directory[4096];
    CHAR Data[ANYSIZE_ARRAY];
} LX_PACKET;
