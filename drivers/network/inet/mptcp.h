/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MPTCP v1 connection, subflow and data sequence state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <stddef.h>

typedef enum
{
    MpClosed,
    MpSynSent,
    MpSynReceived,
    MpPreEstablished,
    MpEstablished,
    MpFallback,
    MpRejected
} MP_STATE;

typedef struct
{
    uint8_t Bytes[40];
    uint8_t Size;
} MP_OPTION;

typedef struct
{
    uint8_t Key[8];
    uint8_t Token[4];
    uint64_t Initial;
} MP_PEER;

typedef struct
{
    MP_STATE State;
    MP_PEER Local;
    MP_PEER Remote;
    uint64_t SendNext;
    uint64_t SendUna;
    uint64_t ReceiveNext;
    uint8_t Checksum;
    uint8_t Initiator;
    uint8_t Confirmed;
    uint8_t RemoteNoJoin;
    uint8_t SendFin;
    uint8_t ReceiveFin;
} MP_CONNECTION;

typedef struct
{
    MP_STATE State;
    uint8_t LocalId;
    uint8_t RemoteId;
    uint8_t Backup;
    uint8_t LocalNonce[4];
    uint8_t RemoteNonce[4];
    uint32_t SendNext;
    uint32_t Credit;
    uint32_t Rtt;
    uint32_t InFlight;
    uint32_t SlowStartThreshold;
    uint8_t Recovery;
} MP_SUBFLOW;

typedef struct
{
    uint64_t Sequence;
    uint64_t Ack;
    uint32_t Relative;
    uint16_t Length;
    uint16_t Checksum;
    uint8_t Fin;
    uint8_t HasAck;
} MP_MAPPING;

typedef struct
{
    uint64_t Start;
    uint64_t End;
} MP_RANGE;

typedef struct
{
    MP_RANGE Ranges[4];
    uint64_t Highest;
    uint8_t Count;
    uint8_t Fin;
    uint8_t Valid;
} MP_COVERAGE;

typedef struct
{
    uint8_t *Data;
    uint8_t *Present;
    uint32_t Capacity;
    uint32_t Head;
    uint32_t Ready;
    uint32_t Buffered;
    uint32_t Span;
    uint8_t Fin;
} MP_WINDOW;

int MpRandom(uint8_t *Buffer, uint32_t Size);
int MpDigest(const uint8_t *Key, uint32_t KeySize, const uint8_t *Bytes, uint32_t Size, uint8_t *Hash);
void MpClear(void *Buffer, size_t Size);
int MpFindOption(const uint8_t *First, uint16_t FirstSize, const uint8_t *Second, uint16_t Size, uint8_t Subtype, MP_OPTION *Output);
uint32_t MpUnmatchedSyn(const uint8_t *First, uint16_t FirstSize, const uint8_t *Second, uint16_t Size);
int MpOpen(MP_CONNECTION *Connection, const MP_OPTION *Syn, MP_OPTION *Output);
int MpConfirm(MP_CONNECTION *Connection, const MP_OPTION *Input, MP_OPTION *Output);
int MpAdvertisePort(const MP_CONNECTION *Connection, uint8_t Id, const void *Address, uint8_t Size, uint16_t Port, MP_OPTION *Output);
int MpAdvertise(const MP_CONNECTION *Connection, uint8_t Id, const void *Address, uint8_t Size, MP_OPTION *Output);
int MpCheckAddress(const MP_CONNECTION *Connection, const MP_OPTION *Option);
int MpJoin(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, const MP_OPTION *Syn, MP_OPTION *Output);
int MpAuthenticate(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, const MP_OPTION *Input, MP_OPTION *Output);
int MpRetryJoin(const MP_CONNECTION *Connection, const MP_SUBFLOW *Flow, MP_OPTION *Output);
int MpJoinAcknowledged(const MP_CONNECTION *Connection, MP_SUBFLOW *Flow);
int MpSubflowAck(MP_SUBFLOW *Flows, size_t Count, size_t Index, uint32_t Bytes, uint16_t Mss);
MP_SUBFLOW *MpSelect(MP_SUBFLOW *Flows, size_t Count, uint32_t Size);
int MpMap(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, const uint8_t *Data, uint16_t Size, int Fin, MP_OPTION *Output);
int MpSendInfinite(const MP_CONNECTION *Connection, MP_OPTION *Output);
int MpReadInfinite(const MP_CONNECTION *Connection, const MP_OPTION *Input);
int MpReadPrimary(MP_CONNECTION *Connection, MP_COVERAGE *Coverage, const MP_OPTION *Input, const uint8_t *Data, uint16_t Size, uint64_t Sequence, int Fin);
int MpReadMapping(MP_CONNECTION *Connection, const MP_OPTION *Input, const uint8_t *Data, uint16_t Size, MP_MAPPING *Mapping);
int MpReadFragment(MP_CONNECTION *Connection, const MP_OPTION *Input, const uint8_t *Data, uint16_t Size, MP_MAPPING *Mapping);
int MpVerifyMapping(const MP_MAPPING *Map, const uint8_t *Data, uint16_t Size);
void MpFailure(uint64_t Sequence, MP_OPTION *Output);
int MpReadFailure(const MP_CONNECTION *Connection, const MP_OPTION *Input);
int MpReadSpan(MP_CONNECTION *Connection, MP_MAPPING *Span, const MP_OPTION *Input, const uint8_t *Data, uint16_t Size, uint32_t Relative, MP_MAPPING *Part);
int MpReinject(MP_CONNECTION *Connection, MP_SUBFLOW *Flow, uint64_t Sequence, const uint8_t *Data, uint16_t Size, int Fin, MP_OPTION *Output);
int MpWindow(MP_WINDOW *Window, uint8_t *Storage, uint32_t Size);
int MpReceive(MP_CONNECTION *Connection, MP_WINDOW *Window, const MP_MAPPING *Mapping, const uint8_t *Data, uint16_t Size);
uint32_t MpDrain(MP_WINDOW *Window, uint8_t *Buffer, uint32_t Size);
