/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pseudo-terminals and their line discipline
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lxcore.h"

#define NDEBUG
#include <debug.h>

#define LX_PTY_MAX          4096
#define LX_DEVPTS_MAX       1048576
#define LX_PTS_MAJOR        136
#define LX_TTY_GID          5

static
VOID
LxTtyLock(
    _In_ PLX_TTY Tty)
{
    KeWaitForSingleObject(&Tty->Lock, Executive, KernelMode, FALSE, NULL);
}

static
VOID
LxTtyUnlock(
    _In_ PLX_TTY Tty)
{
    KeSetEvent(&Tty->Lock, IO_NO_INCREMENT, FALSE);
}

VOID
LxTtyReference(
    _In_ PLX_TTY Tty)
{
    InterlockedIncrement(&Tty->RefCount);
}

VOID
LxTtyDereference(
    _In_ PLX_TTY Tty)
{
    if (InterlockedDecrement(&Tty->RefCount) != 0)
        return;

    LxFree(Tty);
}

static
BOOLEAN
LxDevptsOptionIs(
    _In_ PCSTR Key,
    _In_ SIZE_T Length,
    _In_ PCSTR Name)
{
    return (strlen(Name) == Length) && (RtlCompareMemory(Key, Name, Length) == Length);
}

static
BOOLEAN
LxDevptsParseNumber(
    _In_ PCSTR Value,
    _In_ PCSTR End,
    _In_ ULONG Base,
    _Out_ PULONG Number)
{
    ULONG64 Result = 0;

    if (Value == End)
        return FALSE;
    for (; Value < End; Value++)
    {
        if ((*Value < '0') || (*Value >= (CHAR)('0' + Base)))
            return FALSE;
        Result = Result * Base + (ULONG)(*Value - '0');
        if (Result > MAXULONG)
            return FALSE;
    }
    *Number = (ULONG)Result;
    return TRUE;
}

LONG
LxDevptsCreate(
    _In_opt_ PLX_PROCESS Process,
    _In_ PLX_INSTANCE Instance,
    _In_opt_ PCSTR Data,
    _Out_ PLX_DEVPTS *Result)
{
    PLX_DEVPTS Devpts;
    PCSTR Cursor = Data;

    *Result = NULL;
    Devpts = LxAlloc(sizeof(*Devpts));
    if (Devpts == NULL)
        return -LX_ENOMEM;
    InitializeListHead(&Devpts->Ptys);
    Devpts->PtmxMode = 0;
    Devpts->Mode = 0600;
    Devpts->Max = LX_DEVPTS_MAX;

    while ((Cursor != NULL) && (*Cursor != '\0'))
    {
        PCSTR Key = Cursor, Value = NULL, End;
        SIZE_T KeyLength;
        ULONG Number;

        End = strchr(Cursor, ',');
        if (End == NULL)
            End = Cursor + strlen(Cursor);
        Cursor = (*End == ',') ? End + 1 : End;
        for (KeyLength = 0; (Key + KeyLength < End) && (Key[KeyLength] != '='); KeyLength++)
        {
        }
        if (Key + KeyLength < End)
            Value = Key + KeyLength + 1;
        if (Value == NULL)
        {
            if ((KeyLength == 0) || LxDevptsOptionIs(Key, KeyLength, "newinstance"))
                continue;
            LxFree(Devpts);
            return -LX_EINVAL;
        }
        if (LxDevptsOptionIs(Key, KeyLength, "max"))
        {
            if (!LxDevptsParseNumber(Value, End, 10, &Number) || (Number > LX_DEVPTS_MAX))
            {
                LxFree(Devpts);
                return -LX_EINVAL;
            }
            Devpts->Max = Number;
        }
        else if (LxDevptsOptionIs(Key, KeyLength, "mode") || LxDevptsOptionIs(Key, KeyLength, "ptmxmode"))
        {
            if (!LxDevptsParseNumber(Value, End, 8, &Number))
            {
                LxFree(Devpts);
                return -LX_EINVAL;
            }
            if (KeyLength == 4)
                Devpts->Mode = Number & 07777;
            else
                Devpts->PtmxMode = Number & 07777;
        }
        else if (LxDevptsOptionIs(Key, KeyLength, "uid") || LxDevptsOptionIs(Key, KeyLength, "gid"))
        {
            BOOLEAN Group = (Key[0] == 'g');

            if ((Process == NULL) || !LxDevptsParseNumber(Value, End, 10, &Number) ||
                ((Number = LxCredMakeId(Process, Group, Number)) == MAXULONG))
            {
                LxFree(Devpts);
                return -LX_EINVAL;
            }
            if (Group)
            {
                Devpts->Gid = Number;
                Devpts->GidSet = TRUE;
            }
            else
            {
                Devpts->Uid = Number;
                Devpts->UidSet = TRUE;
            }
        }
        else
        {
            LxFree(Devpts);
            return -LX_EINVAL;
        }
    }

    ExAcquireFastMutex(&Instance->Lock);
    InsertTailList(&Instance->DevptsList, &Devpts->Link);
    ExReleaseFastMutex(&Instance->Lock);
    *Result = Devpts;
    return 0;
}

VOID
LxDevptsFreeAll(
    _In_ PLX_INSTANCE Instance)
{
    while (!IsListEmpty(&Instance->DevptsList))
    {
        PLX_DEVPTS Devpts = CONTAINING_RECORD(RemoveHeadList(&Instance->DevptsList), LX_DEVPTS, Link);

        while (!IsListEmpty(&Devpts->Ptys))
            InitializeListHead(RemoveHeadList(&Devpts->Ptys));
        LxFree(Devpts);
    }
    Instance->Devpts = NULL;
}

static
BOOLEAN
LxTtyIndexUsed(
    _In_ PLX_DEVPTS Devpts,
    _In_ LONG Index)
{
    PLIST_ENTRY Entry;

    for (Entry = Devpts->Ptys.Flink; Entry != &Devpts->Ptys; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, LX_TTY, Link)->Index == Index)
            return TRUE;
    }
    return FALSE;
}

NTSTATUS
LxTtyCreate(
    _In_ PLX_INSTANCE Instance,
    _In_opt_ PLX_DEVPTS Devpts,
    _In_ ULONG Flags,
    _In_ ULONG Uid,
    _In_ ULONG Gid,
    _In_ USHORT Rows,
    _In_ USHORT Columns,
    _Out_ PLX_TTY *Result)
{
    PLX_TTY Tty;
    LONG Index;

    *Result = NULL;
    Tty = LxAlloc(sizeof(*Tty));
    if (Tty == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Tty->RefCount = 1;
    KeInitializeEvent(&Tty->Lock, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Tty->ReadLock, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Tty->DataReady, NotificationEvent, FALSE);
    KeInitializeEvent(&Tty->InputSpace, NotificationEvent, TRUE);
    KeInitializeEvent(&Tty->OutputReady, NotificationEvent, FALSE);
    KeInitializeEvent(&Tty->OutputSpace, NotificationEvent, TRUE);
    LxPollHeadInit(&Tty->Poll);
    LxPollHeadInit(&Tty->MasterPoll);
    InitializeListHead(&Tty->Link);
    Tty->Index = -1;
    Tty->Uid = Uid;
    Tty->Gid = LX_TTY_GID;
    Tty->Mode = 0620;
    if (Devpts != NULL)
    {
        Tty->Uid = Devpts->UidSet ? Devpts->Uid : Uid;
        Tty->Gid = Devpts->GidSet ? Devpts->Gid : Gid;
        Tty->Mode = Devpts->Mode;
    }
    Tty->Locked = (Flags & LX_TTY_LOCKED) != 0;
    Tty->NtMaster = (Flags & LX_TTY_NT_MASTER) != 0;

    Tty->Termios.Iflag = LX_ICRNL | LX_IXON;
    Tty->Termios.Oflag = LX_OPOST | LX_ONLCR;
    Tty->Termios.Cflag = LX_B38400 | LX_CS8 | LX_CREAD | ((Flags & LX_TTY_CONSOLE) ? LX_HUPCL : 0);
    Tty->Termios.Lflag = LX_ISIG | LX_ICANON | LX_ECHO | LX_ECHOE | LX_ECHOK |
                         LX_IEXTEN | LX_ECHOCTL | LX_ECHOKE;
    Tty->Termios.Cc[LX_VINTR] = 0x03;
    Tty->Termios.Cc[LX_VQUIT] = 0x1C;
    Tty->Termios.Cc[LX_VERASE] = 0x7F;
    Tty->Termios.Cc[LX_VKILL] = 0x15;
    Tty->Termios.Cc[LX_VEOF] = 0x04;
    Tty->Termios.Cc[LX_VMIN] = 1;
    Tty->Termios.Cc[LX_VSTART] = 0x11;
    Tty->Termios.Cc[LX_VSTOP] = 0x13;
    Tty->Termios.Cc[LX_VSUSP] = 0x1A;
    Tty->Termios.Cc[LX_VREPRINT] = 0x12;
    Tty->Termios.Cc[LX_VDISCARD] = 0x0F;
    Tty->Termios.Cc[LX_VWERASE] = 0x17;
    Tty->Termios.Cc[LX_VLNEXT] = 0x16;
    Tty->WinSize.Rows = Rows;
    Tty->WinSize.Cols = Columns;

    if (!(Flags & LX_TTY_CONSOLE) && (Devpts != NULL))
    {
        LONG Limit = ((Devpts->Max == 0) || (Devpts->Max > LX_PTY_MAX)) ? LX_PTY_MAX : (LONG)Devpts->Max;

        ExAcquireFastMutex(&Instance->Lock);
        for (Index = 0; Index < Limit; Index++)
        {
            if (!LxTtyIndexUsed(Devpts, Index))
                break;
        }
        if (Index == Limit)
        {
            ExReleaseFastMutex(&Instance->Lock);
            LxFree(Tty);
            return STATUS_TOO_MANY_OPENED_FILES;
        }
        Tty->Index = Index;
        InsertTailList(&Devpts->Ptys, &Tty->Link);
        ExReleaseFastMutex(&Instance->Lock);
    }

    LxInstanceReference(Instance);
    Tty->Instance = Instance;
    *Result = Tty;
    return STATUS_SUCCESS;
}

ULONG64
LxTtyDevice(
    _In_ PLX_TTY Tty)
{
    ULONG64 Minor;

    if (Tty->Index < 0)
        return (5 << 8) | 1;
    Minor = (ULONG)Tty->Index;
    return (Minor & 0xFF) | (LX_PTS_MAJOR << 8) | ((Minor & ~0xFFULL) << 12);
}

PLX_TTY
LxTtyLookup(
    _In_ PLX_INSTANCE Instance,
    _In_ PLX_DEVPTS Devpts,
    _In_ ULONG Index)
{
    PLIST_ENTRY Entry;
    PLX_TTY Found = NULL;

    ExAcquireFastMutex(&Instance->Lock);
    for (Entry = Devpts->Ptys.Flink; Entry != &Devpts->Ptys; Entry = Entry->Flink)
    {
        PLX_TTY Tty = CONTAINING_RECORD(Entry, LX_TTY, Link);

        if ((ULONG)Tty->Index == Index)
        {
            LxTtyReference(Tty);
            Found = Tty;
            break;
        }
    }
    ExReleaseFastMutex(&Instance->Lock);
    return Found;
}

ULONG
LxTtyList(
    _In_ PLX_INSTANCE Instance,
    _In_ PLX_DEVPTS Devpts,
    _Out_writes_(Count) PULONG Indexes,
    _In_ ULONG Count)
{
    PLIST_ENTRY Entry;
    ULONG Used = 0;

    ExAcquireFastMutex(&Instance->Lock);
    for (Entry = Devpts->Ptys.Flink; (Entry != &Devpts->Ptys) && (Used < Count); Entry = Entry->Flink)
        Indexes[Used++] = (ULONG)CONTAINING_RECORD(Entry, LX_TTY, Link)->Index;
    ExReleaseFastMutex(&Instance->Lock);
    return Used;
}

PLX_TTY
LxProcessGetTty(
    _In_ PLX_PROCESS Process)
{
    PLX_TTY Tty;

    ExAcquireFastMutex(&Process->Lock);
    Tty = Process->Tty;
    if (Tty != NULL)
        LxTtyReference(Tty);
    ExReleaseFastMutex(&Process->Lock);
    return Tty;
}

static
BOOLEAN
LxTtySetControlling(
    _In_ PLX_PROCESS Process,
    _In_ PLX_TTY Tty)
{
    BOOLEAN Attached = FALSE;

    LxTtyReference(Tty);
    ExAcquireFastMutex(&Process->Lock);
    if (Process->Tty == NULL)
    {
        Process->Tty = Tty;
        Attached = TRUE;
    }
    ExReleaseFastMutex(&Process->Lock);
    if (!Attached)
        LxTtyDereference(Tty);
    return Attached;
}

BOOLEAN
LxTtyAttachControlling(
    _In_ PLX_PROCESS Process,
    _In_ PLX_TTY Tty)
{
    BOOLEAN Claimed = FALSE;
    BOOLEAN Held;

    if ((Process->Sid != Process->Pid) || (Process->Tty != NULL))
        return FALSE;

    LxTtyLock(Tty);
    if ((Tty->Session == 0) || (Tty->Session == Process->Sid))
    {
        Tty->Session = Process->Sid;
        Tty->ForegroundPgrp = Process->Pgid;
        Claimed = TRUE;
    }
    LxTtyUnlock(Tty);
    if (!Claimed)
        return FALSE;
    if (LxTtySetControlling(Process, Tty))
        return TRUE;
    ExAcquireFastMutex(&Process->Lock);
    Held = (Process->Tty == Tty);
    ExReleaseFastMutex(&Process->Lock);
    if (Held)
        return TRUE;
    LxTtyLock(Tty);
    if (Tty->Session == Process->Sid)
    {
        Tty->Session = 0;
        Tty->ForegroundPgrp = 0;
    }
    LxTtyUnlock(Tty);
    return FALSE;
}

static
VOID
LxTtyClearSession(
    _In_ PLX_INSTANCE Instance,
    _In_ PLX_TTY Tty,
    _In_ ULONG Session)
{
    PLX_PROCESS Targets[128];
    PLIST_ENTRY Entry;
    ULONG Count, Index;

    LxTtyLock(Tty);
    if (Tty->Session == Session)
    {
        Tty->Session = 0;
        Tty->ForegroundPgrp = 0;
    }
    LxTtyUnlock(Tty);

    do
    {
        Count = 0;
        ExAcquireFastMutex(&LxProcessListLock);
        for (Entry = LxProcessList.Flink; (Entry != &LxProcessList) && (Count < RTL_NUMBER_OF(Targets)); Entry = Entry->Flink)
        {
            PLX_PROCESS Process = CONTAINING_RECORD(Entry, LX_PROCESS, GlobalLink);

            if ((Process->Instance == Instance) && (Process->Sid == Session) && (Process->Tty == Tty))
            {
                LxProcessReference(Process);
                Targets[Count++] = Process;
            }
        }
        ExReleaseFastMutex(&LxProcessListLock);

        for (Index = 0; Index < Count; Index++)
        {
            PLX_PROCESS Process = Targets[Index];
            BOOLEAN Release = FALSE;

            ExAcquireFastMutex(&Process->Lock);
            if (Process->Tty == Tty)
            {
                Process->Tty = NULL;
                Release = TRUE;
            }
            ExReleaseFastMutex(&Process->Lock);
            if (Release)
                LxTtyDereference(Tty);
            LxProcessDereference(Process);
        }
    } while (Count == RTL_NUMBER_OF(Targets));
}

VOID
LxTtyCheckSession(
    _In_ PLX_PROCESS Process)
{
    PLX_TTY Tty = LxProcessGetTty(Process);
    BOOLEAN Release = FALSE;
    BOOLEAN Keep;

    if (Tty == NULL)
        return;
    LxTtyLock(Tty);
    Keep = (Tty->Session == Process->Sid);
    LxTtyUnlock(Tty);
    if (!Keep)
    {
        ExAcquireFastMutex(&Process->Lock);
        if (Process->Tty == Tty)
        {
            Process->Tty = NULL;
            Release = TRUE;
        }
        ExReleaseFastMutex(&Process->Lock);
        if (Release)
            LxTtyDereference(Tty);
    }
    LxTtyDereference(Tty);
}

VOID
LxTtyDisassociate(
    _In_ PLX_PROCESS Process,
    _In_ BOOLEAN Exiting)
{
    PLX_TTY Tty;
    LX_SIGINFO Info;
    ULONG Foreground;

    if (Process->Sid != Process->Pid)
        return;
    Tty = LxProcessGetTty(Process);
    if (Tty == NULL)
        return;
    LxTtyLock(Tty);
    Foreground = (Tty->Session == Process->Sid) ? Tty->ForegroundPgrp : 0;
    LxTtyUnlock(Tty);
    if (Foreground != 0)
    {
        RtlZeroMemory(&Info, sizeof(Info));
        Info.Code = LX_SI_KERNEL;
        LxSignalGroupInfo(Process->Instance, NULL, Foreground, LX_SIGHUP, &Info, NULL, NULL);
        if (!Exiting)
            LxSignalGroupInfo(Process->Instance, NULL, Foreground, LX_SIGCONT, &Info, NULL, NULL);
    }
    LxTtyClearSession(Process->Instance, Tty, Process->Sid);
    LxTtyDereference(Tty);
}

static
BOOLEAN
LxTtySlaveGone(
    _In_ PLX_TTY Tty)
{
    return !Tty->NtMaster && Tty->SlaveOpened && (Tty->SlaveOpens == 0);
}

static
BOOLEAN
LxTtyCanonical(
    _In_ PLX_TTY Tty)
{
    return (Tty->Termios.Lflag & LX_ICANON) != 0;
}

static
BOOLEAN
LxTtyHasInput(
    _In_ PLX_TTY Tty)
{
    if (LxTtyCanonical(Tty))
        return Tty->LineCount != 0;
    return Tty->ReadyLength != 0;
}

static
BOOLEAN
LxTtyInputRoom(
    _In_ PLX_TTY Tty)
{
    return Tty->PendingLength < LX_TTY_PENDING;
}

static
BOOLEAN
LxTtyControl(
    _In_ UCHAR Byte)
{
    return (Byte < 0x20) || (Byte == 0x7F);
}

static
BOOLEAN
LxTtyContinuation(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Byte)
{
    return (Tty->Termios.Iflag & LX_IUTF8) && ((Byte & 0xC0) == 0x80);
}

static
BOOLEAN
LxTtyOutputRaw(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Byte)
{
    if (Tty->OutputLength >= LX_TTY_OUTPUT)
        return FALSE;
    Tty->Output[Tty->OutputLength++] = Byte;
    return TRUE;
}

static
BOOLEAN
LxTtyOutputByte(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Byte)
{
    ULONG Oflag = Tty->Termios.Oflag;
    ULONG Spaces;

    if (!(Oflag & LX_OPOST))
        return LxTtyOutputRaw(Tty, Byte);
    if (Tty->OutputLength >= LX_TTY_OUTPUT)
        return FALSE;

    switch (Byte)
    {
        case '\n':
            if (Oflag & LX_ONLRET)
                Tty->Column = 0;
            if (Oflag & LX_ONLCR)
            {
                if (Tty->OutputLength + 2 > LX_TTY_OUTPUT)
                    return FALSE;
                Tty->CanonColumn = Tty->Column = 0;
                LxTtyOutputRaw(Tty, '\r');
                return LxTtyOutputRaw(Tty, '\n');
            }
            Tty->CanonColumn = Tty->Column;
            break;

        case '\r':
            if ((Oflag & LX_ONOCR) && (Tty->Column == 0))
                return TRUE;
            if (Oflag & LX_OCRNL)
            {
                Byte = '\n';
                if (Oflag & LX_ONLRET)
                    Tty->CanonColumn = Tty->Column = 0;
                break;
            }
            Tty->CanonColumn = Tty->Column = 0;
            break;

        case '\t':
            Spaces = 8 - (Tty->Column & 7);
            if ((Oflag & LX_TABDLY) == LX_XTABS)
            {
                if (Tty->OutputLength + Spaces > LX_TTY_OUTPUT)
                    return FALSE;
                Tty->Column += Spaces;
                while (Spaces-- != 0)
                    LxTtyOutputRaw(Tty, ' ');
                return TRUE;
            }
            Tty->Column += Spaces;
            break;

        case '\b':
            if (Tty->Column > 0)
                Tty->Column--;
            break;

        default:
            if (!LxTtyControl(Byte))
            {
                if ((Oflag & LX_OLCUC) && (((Byte >= 'a') && (Byte <= 'z')) || ((Byte >= 0xDF) && (Byte != 0xF7))))
                    Byte -= 0x20;
                if (!LxTtyContinuation(Tty, Byte))
                    Tty->Column++;
            }
            break;
    }
    return LxTtyOutputRaw(Tty, Byte);
}

static
VOID
LxTtyEchoByte(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Byte)
{
    if ((Tty->Termios.Lflag & LX_ECHOCTL) && LxTtyControl(Byte) && (Byte != '\t'))
    {
        if (Tty->OutputLength + 2 > LX_TTY_OUTPUT)
            return;
        LxTtyOutputRaw(Tty, '^');
        LxTtyOutputRaw(Tty, Byte ^ 0x40);
        Tty->Column += 2;
    }
    else
    {
        LxTtyOutputByte(Tty, Byte);
    }
}

static
VOID
LxTtyEchoErase(
    _In_ PLX_TTY Tty)
{
    if (Tty->OutputLength + 3 > LX_TTY_OUTPUT)
        return;
    LxTtyOutputByte(Tty, '\b');
    LxTtyOutputByte(Tty, ' ');
    LxTtyOutputByte(Tty, '\b');
}

static
VOID
LxTtyEchoEraseTab(
    _In_ PLX_TTY Tty,
    _In_ ULONG End)
{
    ULONG Columns = 0, Back;
    BOOLEAN AfterTab = FALSE;

    while (End != 0)
    {
        UCHAR Byte = Tty->Line[--End];

        if (Byte == '\t')
        {
            AfterTab = TRUE;
            break;
        }
        if (LxTtyControl(Byte))
        {
            if (Tty->Termios.Lflag & LX_ECHOCTL)
                Columns += 2;
        }
        else if (!LxTtyContinuation(Tty, Byte))
        {
            Columns++;
        }
    }
    if (!AfterTab)
        Columns += Tty->CanonColumn;
    Back = 8 - (Columns & 7);
    if (Tty->OutputLength + Back > LX_TTY_OUTPUT)
        return;
    while (Back-- != 0)
        LxTtyOutputByte(Tty, '\b');
}

static
VOID
LxTtyEchoLineStart(
    _In_ PLX_TTY Tty)
{
    if (Tty->LineLength == 0)
        Tty->CanonColumn = Tty->Column;
}

static
VOID
LxTtyCommitLine(
    _In_ PLX_TTY Tty,
    _In_ BOOLEAN Eof)
{
    if (Eof)
        Tty->Line[Tty->LineLength++] = 0;
    RtlCopyMemory(Tty->Ready + Tty->ReadyLength, Tty->Line, Tty->LineLength);
    Tty->ReadyLength += Tty->LineLength;
    Tty->LineEnds[Tty->LineCount++] = Tty->ReadyLength | (Eof ? LX_TTY_LINE_EOF : 0);
    Tty->LineLength = 0;
}

static
VOID
LxTtyFlushInput(
    _In_ PLX_TTY Tty,
    _In_ BOOLEAN Pending)
{
    Tty->LineLength = 0;
    Tty->ReadyLength = 0;
    Tty->LineCount = 0;
    Tty->LiteralNext = FALSE;
    Tty->HeldLength = 0;
    if (Pending)
        Tty->PendingLength = 0;
    if (!Tty->Hangup)
        KeClearEvent(&Tty->DataReady);
    KeSetEvent(&Tty->InputSpace, IO_NO_INCREMENT, FALSE);
}

static
VOID
LxTtyFlushOutput(
    _In_ PLX_TTY Tty,
    _In_ BOOLEAN Delivered)
{
    Tty->OutputLength = Delivered ? 0 : min(Tty->OutputLength, LX_TTY_BUFFER - 1);
    if ((Tty->OutputLength == 0) && !Tty->Hangup && !LxTtySlaveGone(Tty) && !(Tty->Packet && (Tty->PacketStatus != 0)))
        KeClearEvent(&Tty->OutputReady);
    KeSetEvent(&Tty->OutputSpace, IO_NO_INCREMENT, FALSE);
}

static
VOID
LxTtySetPacketStatus(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Clear,
    _In_ UCHAR Set)
{
    Tty->PacketStatus = (Tty->PacketStatus & ~Clear) | Set;
    KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
}

static
VOID
LxTtyStop(
    _In_ PLX_TTY Tty,
    _In_ BOOLEAN Stop)
{
    if (Tty->Stopped == Stop)
        return;
    Tty->Stopped = Stop;
    if (Tty->Packet)
        LxTtySetPacketStatus(Tty, LX_TIOCPKT_STOP | LX_TIOCPKT_START, Stop ? LX_TIOCPKT_STOP : LX_TIOCPKT_START);
    if (Stop)
    {
        KeClearEvent(&Tty->OutputSpace);
        return;
    }
    if (Tty->HeldLength != 0)
    {
        ULONG Count = min(Tty->HeldLength, LX_TTY_OUTPUT - Tty->OutputLength);

        RtlCopyMemory(Tty->Output + Tty->OutputLength, Tty->Held, Count);
        Tty->OutputLength += Count;
        Tty->HeldLength = 0;
        KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
    }
    KeSetEvent(&Tty->OutputSpace, IO_NO_INCREMENT, FALSE);
}

static
VOID
LxTtyHoldEchoes(
    _In_ PLX_TTY Tty,
    _In_ ULONG Mark)
{
    ULONG Count = min(Tty->OutputLength - Mark, LX_TTY_BUFFER - Tty->HeldLength);

    RtlCopyMemory(Tty->Held + Tty->HeldLength, Tty->Output + Mark, Count);
    Tty->HeldLength += Count;
    Tty->OutputLength = Mark;
}

static
VOID
LxTtyErase(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Byte)
{
    PLX_TERMIOS Termios = &Tty->Termios;
    BOOLEAN Echo = (Termios->Lflag & LX_ECHO) != 0;
    ULONG Kind, SeenAlnum = 0;

    if (Tty->LineLength == 0)
        return;
    if (Byte == Termios->Cc[LX_VERASE])
    {
        Kind = LX_VERASE;
    }
    else if (Byte == Termios->Cc[LX_VWERASE])
    {
        Kind = LX_VWERASE;
    }
    else
    {
        if (!Echo)
        {
            Tty->LineLength = 0;
            return;
        }
        if ((Termios->Lflag & (LX_ECHOK | LX_ECHOKE | LX_ECHOE)) != (LX_ECHOK | LX_ECHOKE | LX_ECHOE))
        {
            Tty->LineLength = 0;
            LxTtyEchoByte(Tty, Byte);
            if (Termios->Lflag & LX_ECHOK)
                LxTtyOutputByte(Tty, '\n');
            return;
        }
        Kind = LX_VKILL;
    }

    /* TODO: ECHOPRT does not print the erased characters between backslash and slash */
    while (Tty->LineLength != 0)
    {
        ULONG Head = Tty->LineLength;
        UCHAR Last;

        do
        {
            Last = Tty->Line[--Head];
        } while (LxTtyContinuation(Tty, Last) && (Head != 0));
        if (LxTtyContinuation(Tty, Last))
            break;
        if (Kind == LX_VWERASE)
        {
            if (((Last >= '0') && (Last <= '9')) || ((Last | 0x20) >= 'a' && (Last | 0x20) <= 'z') || (Last == '_'))
                SeenAlnum++;
            else if (SeenAlnum != 0)
                break;
        }
        Tty->LineLength = Head;
        if (Echo)
        {
            if ((Kind == LX_VERASE) && !(Termios->Lflag & LX_ECHOE))
            {
                LxTtyEchoByte(Tty, Termios->Cc[LX_VERASE]);
            }
            else if (Last == '\t')
            {
                LxTtyEchoEraseTab(Tty, Head);
            }
            else
            {
                if (LxTtyControl(Last) && (Termios->Lflag & LX_ECHOCTL))
                    LxTtyEchoErase(Tty);
                if (!LxTtyControl(Last) || (Termios->Lflag & LX_ECHOCTL))
                    LxTtyEchoErase(Tty);
            }
        }
        if (Kind == LX_VERASE)
            break;
    }
}

static
BOOLEAN
LxTtyReceiveRoom(
    _In_ PLX_TTY Tty)
{
    LONG Room = LX_TTY_BUFFER - (LONG)(Tty->ReadyLength + Tty->LineLength) - 1;

    if (Room > 0)
        return TRUE;
    if (!LxTtyCanonical(Tty) || (Tty->ReadyLength != 0))
        return FALSE;
    if (Room < 0)
        Tty->LineLength--;
    return TRUE;
}

static
VOID
LxTtyStoreByte(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Byte)
{
    if (LxTtyCanonical(Tty))
        Tty->Line[Tty->LineLength++] = Byte;
    else
        Tty->Ready[Tty->ReadyLength++] = Byte;
}

static
VOID
LxTtyInputByte(
    _In_ PLX_TTY Tty,
    _In_ UCHAR Byte,
    _Inout_ PLONG Signal)
{
    PLX_TERMIOS Termios = &Tty->Termios;
    BOOLEAN DoEcho = (Termios->Lflag & LX_ECHO) != 0;
    BOOLEAN Canonical = LxTtyCanonical(Tty);

    if (Termios->Iflag & LX_ISTRIP)
        Byte &= 0x7F;
    if ((Termios->Iflag & LX_IUCLC) && (Termios->Lflag & LX_IEXTEN) && (Byte >= 'A') && (Byte <= 'Z'))
        Byte += 0x20;

    if (Tty->LiteralNext)
    {
        Tty->LiteralNext = FALSE;
        if (DoEcho)
        {
            LxTtyEchoLineStart(Tty);
            LxTtyEchoByte(Tty, Byte);
        }
        LxTtyStoreByte(Tty, Byte);
        return;
    }

    if (Termios->Iflag & LX_IXON)
    {
        if (Byte == Termios->Cc[LX_VSTART])
        {
            if (!Tty->TcoStopped)
                LxTtyStop(Tty, FALSE);
            return;
        }
        if (Byte == Termios->Cc[LX_VSTOP])
        {
            LxTtyStop(Tty, TRUE);
            return;
        }
    }

    if ((Termios->Lflag & LX_ISIG) && (Byte != 0))
    {
        LONG Raised = 0;

        if (Byte == Termios->Cc[LX_VINTR])
            Raised = LX_SIGINT;
        else if (Byte == Termios->Cc[LX_VQUIT])
            Raised = LX_SIGQUIT;
        else if (Byte == Termios->Cc[LX_VSUSP])
            Raised = LX_SIGTSTP;

        if (Raised != 0)
        {
            if (!(Termios->Lflag & LX_NOFLSH))
            {
                LxTtyFlushInput(Tty, FALSE);
                LxTtyFlushOutput(Tty, FALSE);
                if (Tty->Packet)
                    LxTtySetPacketStatus(Tty, 0, LX_TIOCPKT_FLUSHREAD | LX_TIOCPKT_FLUSHWRITE);
            }
            if ((Termios->Iflag & LX_IXON) && !Tty->TcoStopped)
                LxTtyStop(Tty, FALSE);
            if (DoEcho)
                LxTtyEchoByte(Tty, Byte);
            *Signal = Raised;
            return;
        }
    }

    if (((Termios->Iflag & (LX_IXON | LX_IXANY)) == (LX_IXON | LX_IXANY)) && !Tty->TcoStopped)
        LxTtyStop(Tty, FALSE);

    if (Byte == '\r')
    {
        if (Termios->Iflag & LX_IGNCR)
            return;
        if (Termios->Iflag & LX_ICRNL)
            Byte = '\n';
    }
    else if ((Byte == '\n') && (Termios->Iflag & LX_INLCR))
    {
        Byte = '\r';
    }

    if (Canonical && (Byte != 0))
    {
        if ((Byte == Termios->Cc[LX_VERASE]) || (Byte == Termios->Cc[LX_VKILL]) ||
            ((Byte == Termios->Cc[LX_VWERASE]) && (Termios->Lflag & LX_IEXTEN)))
        {
            LxTtyErase(Tty, Byte);
            return;
        }

        if ((Byte == Termios->Cc[LX_VLNEXT]) && (Termios->Lflag & LX_IEXTEN))
        {
            Tty->LiteralNext = TRUE;
            if (DoEcho && (Termios->Lflag & LX_ECHOCTL))
            {
                LxTtyOutputByte(Tty, '^');
                LxTtyOutputByte(Tty, '\b');
            }
            return;
        }

        if ((Byte == Termios->Cc[LX_VREPRINT]) && DoEcho && (Termios->Lflag & LX_IEXTEN))
        {
            ULONG Index;

            LxTtyEchoByte(Tty, Byte);
            LxTtyOutputByte(Tty, '\n');
            for (Index = 0; Index < Tty->LineLength; Index++)
                LxTtyEchoByte(Tty, Tty->Line[Index]);
            return;
        }

        if (Byte == '\n')
        {
            if (DoEcho || (Termios->Lflag & LX_ECHONL))
                LxTtyOutputByte(Tty, '\n');
            LxTtyStoreByte(Tty, Byte);
            LxTtyCommitLine(Tty, FALSE);
            return;
        }

        if (Byte == Termios->Cc[LX_VEOF])
        {
            LxTtyCommitLine(Tty, TRUE);
            return;
        }

        if ((Byte == Termios->Cc[LX_VEOL]) || ((Byte == Termios->Cc[LX_VEOL2]) && (Termios->Lflag & LX_IEXTEN)))
        {
            if (DoEcho)
            {
                LxTtyEchoLineStart(Tty);
                LxTtyEchoByte(Tty, Byte);
            }
            LxTtyStoreByte(Tty, Byte);
            LxTtyCommitLine(Tty, FALSE);
            return;
        }
    }

    if (DoEcho)
    {
        if (Canonical)
            LxTtyEchoLineStart(Tty);
        if (Byte == '\n')
            LxTtyOutputByte(Tty, Byte);
        else
            LxTtyEchoByte(Tty, Byte);
    }
    LxTtyStoreByte(Tty, Byte);
}

static
VOID
LxTtyReceive(
    _In_ PLX_TTY Tty)
{
    for (;;)
    {
        PLX_INSTANCE Instance = NULL;
        ULONG OutputBefore, Foreground = 0, Used = 0;
        LONG Signal = 0;
        UCHAR StatusBefore;
        BOOLEAN Echoed, Readable;

        LxTtyLock(Tty);
        OutputBefore = Tty->OutputLength;
        StatusBefore = Tty->PacketStatus;
        while ((Used < Tty->PendingLength) && (Signal == 0) && LxTtyReceiveRoom(Tty))
        {
            ULONG Mark = Tty->OutputLength;

            LxTtyInputByte(Tty, Tty->Pending[Used++], &Signal);
            if (Tty->Stopped && (Tty->OutputLength > Mark))
                LxTtyHoldEchoes(Tty, Mark);
        }
        if (Used != 0)
        {
            RtlMoveMemory(Tty->Pending, Tty->Pending + Used, Tty->PendingLength - Used);
            Tty->PendingLength -= Used;
            KeSetEvent(&Tty->InputSpace, IO_NO_INCREMENT, FALSE);
        }
        Readable = LxTtyHasInput(Tty);
        if (Readable)
            KeSetEvent(&Tty->DataReady, IO_NO_INCREMENT, FALSE);
        Echoed = (Tty->OutputLength != OutputBefore) || (Tty->PacketStatus != StatusBefore);
        if (Echoed)
            KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
        if ((Signal != 0) && (Tty->ForegroundPgrp != 0) && (Tty->Instance != NULL))
        {
            Foreground = Tty->ForegroundPgrp;
            Instance = Tty->Instance;
            LxInstanceReference(Instance);
        }
        LxTtyUnlock(Tty);

        if (Used == 0)
            return;
        if (Readable)
            LxPollWake(&Tty->Poll, LX_POLLIN | LX_POLLRDNORM);
        LxPollWake(&Tty->Poll, LX_POLLOUT | LX_POLLWRNORM);
        LxPollWake(&Tty->MasterPoll, (Echoed ? (LX_POLLIN | LX_POLLRDNORM | LX_POLLPRI) : 0) | LX_POLLOUT | LX_POLLWRNORM);
        if (Instance != NULL)
        {
            LxSignalGroup(Instance, NULL, Foreground, Signal);
            LxInstanceDereference(Instance);
        }
    }
}

LONG64
LxTtyMasterWrite(
    _In_ PLX_TTY Tty,
    _In_reads_bytes_(Length) const VOID *Buffer,
    _In_ ULONG Length,
    _In_ BOOLEAN NonBlocking)
{
    const UCHAR *Data = Buffer;
    ULONG Done = 0;
    NTSTATUS Status;

    while (Done < Length)
    {
        ULONG Count;
        BOOLEAN Room;

        LxTtyLock(Tty);
        if (Tty->Hangup || LxTtySlaveGone(Tty))
        {
            LxTtyUnlock(Tty);
            return (Done != 0) ? (LONG64)Done : -LX_EIO;
        }
        if (Tty->MasterStopped)
        {
            KeClearEvent(&Tty->InputSpace);
            LxTtyUnlock(Tty);
            if (NonBlocking)
                return (Done != 0) ? (LONG64)Done : -LX_EAGAIN;
            Status = KeWaitForSingleObject(&Tty->InputSpace, UserRequest, UserMode, TRUE, NULL);
            if (Status != STATUS_SUCCESS)
                return (Done != 0) ? (LONG64)Done : -LX_EINTR;
            continue;
        }
        Count = min(Length - Done, LX_TTY_PENDING - Tty->PendingLength);
        RtlCopyMemory(Tty->Pending + Tty->PendingLength, Data + Done, Count);
        Tty->PendingLength += Count;
        Done += Count;
        LxTtyUnlock(Tty);

        LxTtyReceive(Tty);

        LxTtyLock(Tty);
        Room = LxTtyInputRoom(Tty);
        if (!Room)
            KeClearEvent(&Tty->InputSpace);
        LxTtyUnlock(Tty);

        if ((Done < Length) && !Room)
        {
            if (NonBlocking)
                return (Done != 0) ? (LONG64)Done : -LX_EAGAIN;
            Status = KeWaitForSingleObject(&Tty->InputSpace, UserRequest, UserMode, TRUE, NULL);
            if (Status != STATUS_SUCCESS)
                return (Done != 0) ? (LONG64)Done : -LX_EINTR;
        }
    }
    return (LONG64)Done;
}

LONG64
LxTtyMasterRead(
    _In_ PLX_TTY Tty,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ BOOLEAN NonBlocking)
{
    NTSTATUS Status;

    if (Length == 0)
        return 0;

    for (;;)
    {
        ULONG Count;

        LxTtyLock(Tty);
        if (Tty->Packet && (Tty->PacketStatus != 0))
        {
            *(PUCHAR)Buffer = Tty->PacketStatus;
            Tty->PacketStatus = 0;
            if ((Tty->OutputLength == 0) && !Tty->Hangup && !LxTtySlaveGone(Tty))
                KeClearEvent(&Tty->OutputReady);
            LxTtyUnlock(Tty);
            return 1;
        }
        if (Tty->OutputLength != 0)
        {
            ULONG Header = Tty->Packet ? 1 : 0;

            Count = min(min(Length - Header, Tty->OutputLength), LX_TTY_BUFFER - 1);
            if (Header != 0)
                *(PUCHAR)Buffer = 0;
            RtlCopyMemory((PUCHAR)Buffer + Header, Tty->Output, Count);
            RtlMoveMemory(Tty->Output, Tty->Output + Count, Tty->OutputLength - Count);
            Tty->OutputLength -= Count;
            if ((Tty->OutputLength == 0) && !Tty->Hangup && !LxTtySlaveGone(Tty))
                KeClearEvent(&Tty->OutputReady);
            KeSetEvent(&Tty->OutputSpace, IO_NO_INCREMENT, FALSE);
            LxTtyUnlock(Tty);
            LxPollWake(&Tty->Poll, LX_POLLOUT | LX_POLLWRNORM);
            return Count + Header;
        }

        if (Tty->Hangup || LxTtySlaveGone(Tty))
        {
            LxTtyUnlock(Tty);
            return -LX_EIO;
        }

        KeClearEvent(&Tty->OutputReady);
        LxTtyUnlock(Tty);

        if (NonBlocking)
            return -LX_EAGAIN;

        Status = KeWaitForSingleObject(&Tty->OutputReady, UserRequest, UserMode, TRUE, NULL);
        if (Status != STATUS_SUCCESS)
            return -LX_EINTR;
    }
}

static
VOID
LxTtyApplyWinSize(
    _In_ PLX_TTY Tty,
    _In_ PLX_WINSIZE WinSize,
    _In_opt_ PLX_INSTANCE Instance)
{
    BOOLEAN Changed;
    ULONG Foreground;

    LxTtyLock(Tty);
    Changed = (Tty->WinSize.Rows != WinSize->Rows) || (Tty->WinSize.Cols != WinSize->Cols);
    Tty->WinSize = *WinSize;
    Foreground = Tty->ForegroundPgrp;
    if (Instance == NULL)
        Instance = Tty->Instance;
    if (Instance != NULL)
        LxInstanceReference(Instance);
    LxTtyUnlock(Tty);

    if (Instance == NULL)
        return;
    if (Changed && (Foreground != 0))
        LxSignalGroup(Instance, NULL, Foreground, LX_SIGWINCH);
    LxInstanceDereference(Instance);
}

VOID
LxTtySetWinSize(
    _In_ PLX_TTY Tty,
    _In_ USHORT Rows,
    _In_ USHORT Columns)
{
    LX_WINSIZE WinSize;

    RtlZeroMemory(&WinSize, sizeof(WinSize));
    WinSize.Rows = Rows;
    WinSize.Cols = Columns;
    LxTtyApplyWinSize(Tty, &WinSize, NULL);
}

VOID
LxTtyMasterClose(
    _In_ PLX_TTY Tty)
{
    PLX_INSTANCE Instance = Tty->Instance;
    PLX_PROCESS Leader;
    ULONG Session;

    if (Instance == NULL)
        return;

    if (Tty->Index >= 0)
    {
        ExAcquireFastMutex(&Instance->Lock);
        RemoveEntryList(&Tty->Link);
        InitializeListHead(&Tty->Link);
        ExReleaseFastMutex(&Instance->Lock);
    }

    LxTtyLock(Tty);
    Tty->Hangup = TRUE;
    Tty->Instance = NULL;
    Session = Tty->Session;
    KeSetEvent(&Tty->DataReady, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&Tty->InputSpace, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
    KeSetEvent(&Tty->OutputSpace, IO_NO_INCREMENT, FALSE);
    LxTtyUnlock(Tty);

    LxPollWake(&Tty->Poll, LX_POLLIN | LX_POLLRDNORM | LX_POLLOUT | LX_POLLWRNORM | LX_POLLHUP | LX_POLLERR);
    LxPollWake(&Tty->MasterPoll, LX_POLLIN | LX_POLLHUP);

    if (Session != 0)
    {
        Leader = LxProcessLookup(Instance, Session);
        if (Leader != NULL)
        {
            LxSignalSend(Leader, NULL, LX_SIGHUP, NULL);
            LxSignalSend(Leader, NULL, LX_SIGCONT, NULL);
            LxProcessDereference(Leader);
        }
    }
    LxInstanceDereference(Instance);
}

BOOLEAN
LxTtyReadable(
    _In_ PLX_TTY Tty)
{
    BOOLEAN Readable;

    LxTtyLock(Tty);
    Readable = LxTtyHasInput(Tty) || Tty->Hangup;
    LxTtyUnlock(Tty);
    return Readable;
}

LONG64
LxTtyRead(
    _In_ PLX_TTY Tty,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _In_ BOOLEAN NonBlocking)
{
    PUCHAR Data;
    LONG64 Result = 0;
    NTSTATUS Status;

    if (Length == 0)
        return 0;

    Data = LxAllocPaged(LX_TTY_BUFFER);
    if (Data == NULL)
        return -LX_ENOMEM;

    Status = KeWaitForSingleObject(&Tty->ReadLock, UserRequest, UserMode, TRUE, NULL);
    if (Status != STATUS_SUCCESS)
    {
        LxFreePaged(Data);
        return -LX_EINTR;
    }

    for (;;)
    {
        ULONG Count;

        LxTtyLock(Tty);
        if (LxTtyHasInput(Tty))
        {
            ULONG Consume;

            if (LxTtyCanonical(Tty))
            {
                ULONG End = Tty->LineEnds[0] & ~LX_TTY_LINE_EOF, Index;
                ULONG DataLength = End - ((Tty->LineEnds[0] & LX_TTY_LINE_EOF) ? 1 : 0);

                Count = (ULONG)min(Length, DataLength);
                Consume = (Count == DataLength) ? End : Count;
                for (Index = 0; Index < Tty->LineCount; Index++)
                    Tty->LineEnds[Index] -= (USHORT)Consume;
                if (Consume == End)
                {
                    Tty->LineCount--;
                    RtlMoveMemory(Tty->LineEnds, Tty->LineEnds + 1, Tty->LineCount * sizeof(Tty->LineEnds[0]));
                }
            }
            else
            {
                Count = (ULONG)min(Length, Tty->ReadyLength);
                Consume = Count;
            }
            RtlCopyMemory(Data, Tty->Ready, Count);
            RtlMoveMemory(Tty->Ready, Tty->Ready + Consume, Tty->ReadyLength - Consume);
            Tty->ReadyLength -= Consume;
            if (!LxTtyHasInput(Tty) && !Tty->Hangup)
                KeClearEvent(&Tty->DataReady);
            LxTtyUnlock(Tty);
            LxTtyReceive(Tty);
            LxPollWake(&Tty->MasterPoll, LX_POLLOUT | LX_POLLWRNORM);
            Result = LxCopyToUser(Buffer, Data, Count);
            if (Result == 0)
                Result = Count;
            break;
        }

        if (Tty->Hangup)
        {
            LxTtyUnlock(Tty);
            Result = 0;
            break;
        }

        KeClearEvent(&Tty->DataReady);
        LxTtyUnlock(Tty);

        if (NonBlocking)
        {
            Result = -LX_EAGAIN;
            break;
        }

        Status = KeWaitForSingleObject(&Tty->DataReady, UserRequest, UserMode, TRUE, NULL);
        if (Status != STATUS_SUCCESS)
        {
            Result = -LX_EINTR;
            break;
        }
    }

    KeSetEvent(&Tty->ReadLock, IO_NO_INCREMENT, FALSE);
    LxFreePaged(Data);
    return Result;
}

VOID
LxTtyKernelWrite(
    _In_ PLX_TTY Tty,
    _In_reads_(Length) PCSTR Text,
    _In_ ULONG Length)
{
    ULONG Used = 0;

    LxTtyLock(Tty);
    if (!Tty->Hangup)
    {
        while ((Used < Length) && LxTtyOutputByte(Tty, (UCHAR)Text[Used]))
            Used++;
        if (Used != 0)
            KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
    }
    LxTtyUnlock(Tty);
    if (Used != 0)
        LxPollWake(&Tty->MasterPoll, LX_POLLIN | LX_POLLRDNORM);
}

LONG64
LxTtyWrite(
    _In_ PLX_TTY Tty,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _In_ BOOLEAN NonBlocking)
{
    UCHAR Data[512];
    ULONG64 Total = 0;
    NTSTATUS Status;
    LONG64 Error;

    while (Total < Length)
    {
        ULONG Chunk = (ULONG)min(Length - Total, sizeof(Data));
        ULONG Used = 0;

        Error = LxCopyFromUser(Data, Buffer + Total, Chunk);
        if (Error != 0)
            return (Total != 0) ? (LONG64)Total : Error;

        while (Used < Chunk)
        {
            ULONG Before = Used;
            BOOLEAN Full;

            LxTtyLock(Tty);
            if (Tty->Hangup)
            {
                LxTtyUnlock(Tty);
                return (Total != 0) ? (LONG64)Total : -LX_EIO;
            }
            while ((Used < Chunk) && !Tty->Stopped && LxTtyOutputByte(Tty, Data[Used]))
                Used++;
            if (Used != Before)
                KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
            Full = (Used < Chunk);
            if (Full)
                KeClearEvent(&Tty->OutputSpace);
            LxTtyUnlock(Tty);

            Total += Used - Before;
            if (Used != Before)
                LxPollWake(&Tty->MasterPoll, LX_POLLIN | LX_POLLRDNORM);

            if (Full)
            {
                if (NonBlocking)
                    return (Total != 0) ? (LONG64)Total : -LX_EAGAIN;
                Status = KeWaitForSingleObject(&Tty->OutputSpace, UserRequest, UserMode, TRUE, NULL);
                if (Status != STATUS_SUCCESS)
                    return (Total != 0) ? (LONG64)Total : -LX_EINTR;
            }
        }
    }
    return (LONG64)Total;
}

static
LONG
LxTtyCheckChange(
    _In_ PLX_TTY Tty,
    _In_ LONG Signal)
{
    PLX_THREAD Thread = LxCurrentThread();
    PLX_PROCESS Process;
    LX_SIGINFO Info;
    ULONG64 Handler;
    ULONG Foreground;

    if ((Thread == NULL) || (Thread->Process->Tty != Tty))
        return 0;
    Process = Thread->Process;
    LxTtyLock(Tty);
    Foreground = Tty->ForegroundPgrp;
    LxTtyUnlock(Tty);
    if ((Foreground == 0) || (Foreground == Process->Pgid))
        return 0;
    ExAcquireFastMutex(&Process->Lock);
    Handler = Process->SigAction[Signal - 1].Handler;
    ExReleaseFastMutex(&Process->Lock);
    if ((Thread->SigMask & (1ULL << (Signal - 1))) || (Handler == LX_SIG_IGN))
        return (Signal == LX_SIGTTIN) ? -LX_EIO : 0;
    if (LxPgrpOrphaned(Process->Instance, Process->Pgid, NULL))
        return -LX_EIO;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Code = LX_SI_KERNEL;
    LxSignalGroupInfo(Process->Instance, NULL, Process->Pgid, Signal, &Info, NULL, NULL);
    return -LX_ERESTARTSYS;
}

static
LONG
LxTtyPgrpInSession(
    _In_ PLX_INSTANCE Instance,
    _In_ ULONG Pgid,
    _In_ ULONG Sid)
{
    PLIST_ENTRY Entry;
    LONG Result = -LX_ESRCH;
    BOOLEAN Group = FALSE;

    /* Linux takes the session from a member of the group, or failing one from the process that has this ID */
    ExAcquireFastMutex(&LxProcessListLock);
    for (Entry = LxProcessList.Flink; !Group && (Entry != &LxProcessList); Entry = Entry->Flink)
    {
        PLX_PROCESS Process = CONTAINING_RECORD(Entry, LX_PROCESS, GlobalLink);

        if (Process->Instance != Instance)
            continue;
        Group = (Process->Pgid == Pgid);
        if (Group || (Process->Pid == Pgid))
            Result = (Process->Sid == Sid) ? 0 : -LX_EPERM;
    }
    ExReleaseFastMutex(&LxProcessListLock);
    return Result;
}

static
BOOLEAN
LxTtyFlowControl(
    _In_ PLX_TERMIOS Termios)
{
    return (Termios->Iflag & LX_IXON) && (Termios->Cc[LX_VSTOP] == 0x13) && (Termios->Cc[LX_VSTART] == 0x11);
}

static
VOID
LxTtySetTermios(
    _In_ PLX_TTY Tty,
    _In_ PLX_TERMIOS Termios,
    _In_ BOOLEAN Flush)
{
    BOOLEAN Notify = FALSE, Readable, Started = FALSE;

    LxTtyLock(Tty);
    if (Flush)
    {
        LxTtyFlushInput(Tty, TRUE);
        if (Tty->Packet)
            LxTtySetPacketStatus(Tty, 0, LX_TIOCPKT_FLUSHREAD);
        Notify = Tty->Packet;
    }
    if ((Tty->Termios.Iflag & LX_IXON) && !(Termios->Iflag & LX_IXON) && Tty->Stopped && !Tty->TcoStopped)
    {
        LxTtyStop(Tty, FALSE);
        Started = TRUE;
    }
    if ((Tty->Termios.Lflag ^ Termios->Lflag) & LX_ICANON)
    {
        RtlCopyMemory(Tty->Ready + Tty->ReadyLength, Tty->Line, Tty->LineLength);
        Tty->ReadyLength += Tty->LineLength;
        Tty->LineLength = 0;
        Tty->LineCount = 0;
        Tty->LiteralNext = FALSE;
        if ((Termios->Lflag & LX_ICANON) && (Tty->ReadyLength != 0))
            Tty->LineEnds[Tty->LineCount++] = (USHORT)Tty->ReadyLength;
    }
    if (Tty->Packet)
    {
        BOOLEAN OldFlow = LxTtyFlowControl(&Tty->Termios), NewFlow = LxTtyFlowControl(Termios);
        BOOLEAN ExtProc = ((Tty->Termios.Lflag | Termios->Lflag) & LX_EXTPROC) != 0;

        if (OldFlow != NewFlow)
            LxTtySetPacketStatus(Tty, LX_TIOCPKT_DOSTOP | LX_TIOCPKT_NOSTOP, NewFlow ? LX_TIOCPKT_DOSTOP : LX_TIOCPKT_NOSTOP);
        if (ExtProc)
            LxTtySetPacketStatus(Tty, 0, LX_TIOCPKT_IOCTL);
        Notify |= (OldFlow != NewFlow) || ExtProc;
    }
    Tty->Termios = *Termios;
    Readable = LxTtyHasInput(Tty);
    if (Readable)
        KeSetEvent(&Tty->DataReady, IO_NO_INCREMENT, FALSE);
    else if (!Tty->Hangup)
        KeClearEvent(&Tty->DataReady);
    LxTtyUnlock(Tty);
    if (Readable)
        LxPollWake(&Tty->Poll, LX_POLLIN | LX_POLLRDNORM);
    if (Started)
        LxPollWake(&Tty->Poll, LX_POLLOUT | LX_POLLWRNORM);
    if (Notify || Started)
        LxPollWake(&Tty->MasterPoll, LX_POLLIN | LX_POLLRDNORM | LX_POLLPRI);
    if (Flush)
        LxPollWake(&Tty->MasterPoll, LX_POLLOUT | LX_POLLWRNORM);
    LxTtyReceive(Tty);
}

LONG64
LxTtyIoctl(
    _In_ PLX_PROCESS Process,
    _In_ PLX_TTY Tty,
    _In_ ULONG Request,
    _In_ ULONG64 Argument)
{
    LX_TERMIOS Termios;
    LX_TERMIO Termio;
    LX_WINSIZE WinSize;
    LONG Value;
    LONG64 Result;

    switch (Request)
    {
        case LX_TCSETS:
        case LX_TCSETSW:
        case LX_TCSETSF:
        case LX_TCSETS2:
        case LX_TCSETSW2:
        case LX_TCSETSF2:
        case LX_TCSETA:
        case LX_TCSETAW:
        case LX_TCSETAF:
        case LX_TCFLSH:
        case LX_TCSBRK:
        case LX_TCSBRKP:
        case LX_TIOCSBRK:
        case LX_TIOCCBRK:
        case LX_TCXONC:
        case LX_TIOCSPGRP:
            Result = LxTtyCheckChange(Tty, LX_SIGTTOU);
            if (Result != 0)
                return ((Result == -LX_EIO) && (Request == LX_TIOCSPGRP)) ? -LX_ENOTTY : Result;
            break;

        default:
            break;
    }

    switch (Request)
    {
        case LX_TCGETS:
        case LX_TCGETS2:
            LxTtyLock(Tty);
            Termios = Tty->Termios;
            LxTtyUnlock(Tty);
            Result = LxCopyToUser(Argument, &Termios, sizeof(Termios));
            if ((Result == 0) && (Request == LX_TCGETS2))
            {
                ULONG Speeds[2] = { 38400, 38400 };

                Result = LxCopyToUser(Argument + sizeof(Termios), Speeds, sizeof(Speeds));
            }
            return Result;

        case LX_TCSETS:
        case LX_TCSETSW:
        case LX_TCSETSF:
        case LX_TCSETS2:
        case LX_TCSETSW2:
        case LX_TCSETSF2:
            Result = LxCopyFromUser(&Termios, Argument, sizeof(Termios));
            if (Result != 0)
                return Result;
            LxTtySetTermios(Tty, &Termios, (Request == LX_TCSETSF) || (Request == LX_TCSETSF2));
            return 0;

        case LX_TCGETA:
            LxTtyLock(Tty);
            Termios = Tty->Termios;
            LxTtyUnlock(Tty);
            RtlZeroMemory(&Termio, sizeof(Termio));
            Termio.Iflag = (USHORT)Termios.Iflag;
            Termio.Oflag = (USHORT)Termios.Oflag;
            Termio.Cflag = (USHORT)Termios.Cflag;
            Termio.Lflag = (USHORT)Termios.Lflag;
            Termio.Line = Termios.Line;
            RtlCopyMemory(Termio.Cc, Termios.Cc, sizeof(Termio.Cc));
            return LxCopyToUser(Argument, &Termio, sizeof(Termio));

        case LX_TCSETA:
        case LX_TCSETAW:
        case LX_TCSETAF:
            Result = LxCopyFromUser(&Termio, Argument, sizeof(Termio));
            if (Result != 0)
                return Result;
            LxTtyLock(Tty);
            Termios = Tty->Termios;
            LxTtyUnlock(Tty);
            Termios.Iflag = (Termios.Iflag & 0xFFFF0000) | Termio.Iflag;
            Termios.Oflag = (Termios.Oflag & 0xFFFF0000) | Termio.Oflag;
            Termios.Cflag = (Termios.Cflag & 0xFFFF0000) | Termio.Cflag;
            Termios.Lflag = (Termios.Lflag & 0xFFFF0000) | Termio.Lflag;
            Termios.Line = Termio.Line;
            RtlCopyMemory(Termios.Cc, Termio.Cc, sizeof(Termio.Cc));
            LxTtySetTermios(Tty, &Termios, Request == LX_TCSETAF);
            return 0;

        case LX_TIOCGETD:
            Value = LX_N_TTY;
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TIOCSETD:
            Result = LxCopyFromUser(&Value, Argument, sizeof(Value));
            if (Result != 0)
                return Result;
            return (Value == LX_N_TTY) ? 0 : -LX_EINVAL;

        case LX_TIOCGWINSZ:
            LxTtyLock(Tty);
            WinSize = Tty->WinSize;
            LxTtyUnlock(Tty);
            return LxCopyToUser(Argument, &WinSize, sizeof(WinSize));

        case LX_TIOCSWINSZ:
            Result = LxCopyFromUser(&WinSize, Argument, sizeof(WinSize));
            if (Result != 0)
                return Result;
            LxTtyApplyWinSize(Tty, &WinSize, Process->Instance);
            return 0;

        case LX_TIOCGPGRP:
            if (Process->Tty != Tty)
                return -LX_ENOTTY;
            LxTtyLock(Tty);
            Value = (LONG)Tty->ForegroundPgrp;
            LxTtyUnlock(Tty);
            Value = (LONG)LxGlobalToNr(Process, (ULONG)Value);
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TIOCSPGRP:
            Result = LxCopyFromUser(&Value, Argument, sizeof(Value));
            if (Result != 0)
                return Result;
            if (Value < 0)
                return -LX_EINVAL;
            LxTtyLock(Tty);
            Result = ((Process->Tty != Tty) || (Tty->Session != Process->Sid)) ? -LX_ENOTTY : 0;
            LxTtyUnlock(Tty);
            if (Result != 0)
                return Result;
            Value = (Value != 0) ? (LONG)LxNrToGlobal(Process, (ULONG)Value) : 0;
            if (Value <= 0)
                return -LX_ESRCH;
            Result = LxTtyPgrpInSession(Process->Instance, (ULONG)Value, Process->Sid);
            if (Result != 0)
                return Result;
            LxTtyLock(Tty);
            Tty->ForegroundPgrp = (ULONG)Value;
            LxTtyUnlock(Tty);
            return 0;

        case LX_TIOCGSID:
            if (Process->Tty != Tty)
                return -LX_ENOTTY;
            LxTtyLock(Tty);
            Value = (LONG)Tty->Session;
            LxTtyUnlock(Tty);
            if (Value == 0)
                return -LX_ENOTTY;
            Value = (LONG)LxGlobalToNr(Process, (ULONG)Value);
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TIOCSCTTY:
            for (;;)
            {
                LxTtyLock(Tty);
                Value = (LONG)Tty->Session;
                LxTtyUnlock(Tty);
                if ((Process->Tty == Tty) && ((ULONG)Value == Process->Sid))
                    return 0;
                if ((Process->Sid != Process->Pid) || (Process->Tty != NULL))
                    return -LX_EPERM;
                if ((Value != 0) && ((ULONG)Value != Process->Sid))
                {
                    if ((Argument != 1) || !LxCapable(Process, LX_CAP_SYS_ADMIN))
                        return -LX_EPERM;
                    LxTtyClearSession(Process->Instance, Tty, (ULONG)Value);
                }
                if (LxTtyAttachControlling(Process, Tty))
                    return 0;
            }

        case LX_TIOCNOTTY:
            if (Process->Tty != Tty)
                return -LX_ENOTTY;
            if (Process->Sid == Process->Pid)
            {
                LxTtyDisassociate(Process, FALSE);
            }
            else
            {
                BOOLEAN Release;

                ExAcquireFastMutex(&Process->Lock);
                Release = (Process->Tty == Tty);
                if (Release)
                    Process->Tty = NULL;
                ExReleaseFastMutex(&Process->Lock);
                if (!Release)
                    return -LX_ENOTTY;
                LxTtyDereference(Tty);
            }
            return 0;

        case LX_FIONREAD:
            LxTtyLock(Tty);
            Value = (LONG)Tty->ReadyLength;
            if (LxTtyCanonical(Tty))
            {
                ULONG Index;

                for (Index = 0; Index < Tty->LineCount; Index++)
                {
                    if (Tty->LineEnds[Index] & LX_TTY_LINE_EOF)
                        Value--;
                }
            }
            LxTtyUnlock(Tty);
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TCFLSH:
            if (Argument > LX_TCIOFLUSH)
                return -LX_EINVAL;
            LxTtyLock(Tty);
            if (Argument != LX_TCOFLUSH)
            {
                LxTtyFlushInput(Tty, TRUE);
                if (Tty->Packet)
                    LxTtySetPacketStatus(Tty, 0, LX_TIOCPKT_FLUSHREAD);
            }
            if (Argument != LX_TCIFLUSH)
            {
                LxTtyFlushOutput(Tty, FALSE);
                if (Tty->Packet)
                    LxTtySetPacketStatus(Tty, 0, LX_TIOCPKT_FLUSHWRITE);
            }
            LxTtyUnlock(Tty);
            LxPollWake(&Tty->Poll, LX_POLLOUT | LX_POLLWRNORM);
            LxPollWake(&Tty->MasterPoll, LX_POLLIN | LX_POLLRDNORM | LX_POLLPRI | LX_POLLOUT | LX_POLLWRNORM);
            return 0;

        case LX_TIOCOUTQ:
            LxTtyLock(Tty);
            Value = (LONG)Tty->OutputLength;
            LxTtyUnlock(Tty);
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TCXONC:
            if (Argument > LX_TCION)
                return -LX_EINVAL;
            LxTtyLock(Tty);
            if ((Argument == LX_TCOOFF) && !Tty->TcoStopped)
            {
                Tty->TcoStopped = TRUE;
                LxTtyStop(Tty, TRUE);
            }
            else if ((Argument == LX_TCOON) && Tty->TcoStopped)
            {
                Tty->TcoStopped = FALSE;
                LxTtyStop(Tty, FALSE);
            }
            else if ((Argument == LX_TCIOFF) || (Argument == LX_TCION))
            {
                Value = Tty->Termios.Cc[(Argument == LX_TCIOFF) ? LX_VSTOP : LX_VSTART];
                if (Value != 0)
                {
                    LxTtyOutputRaw(Tty, (UCHAR)Value);
                    KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
                }
            }
            LxTtyUnlock(Tty);
            LxPollWake(&Tty->Poll, LX_POLLOUT | LX_POLLWRNORM);
            LxPollWake(&Tty->MasterPoll, LX_POLLIN | LX_POLLRDNORM | LX_POLLPRI);
            return 0;

        case LX_TCSBRK:
        case LX_TCSBRKP:
        case LX_TIOCSBRK:
        case LX_TIOCCBRK:
        case LX_TIOCVHANGUP:
        case LX_TIOCEXCL:
        case LX_TIOCNXCL:
            return 0;

        default:
            return -LX_ENOTTY;
    }
}

static
LONG64
LxTtyFileRead(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    LONG Error;

    UNREFERENCED_PARAMETER(Offset);
    Error = LxTtyCheckChange(File->Object, LX_SIGTTIN);
    if (Error != 0)
        return Error;
    return LxTtyRead(File->Object, Buffer, Length, (File->Flags & LX_O_NONBLOCK) != 0);
}

static
LONG64
LxTtyFileWrite(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    PLX_TTY Tty = File->Object;
    LONG Error;

    UNREFERENCED_PARAMETER(Offset);
    if (Tty->Termios.Lflag & LX_TOSTOP)
    {
        Error = LxTtyCheckChange(Tty, LX_SIGTTOU);
        if (Error != 0)
            return Error;
    }
    return LxTtyWrite(Tty, Buffer, Length, (File->Flags & LX_O_NONBLOCK) != 0);
}

static
LONG64
LxTtyFileIoctl(
    _In_ PLX_FILE File,
    _In_ ULONG Request,
    _In_ ULONG64 Argument)
{
    PLX_THREAD Thread = LxCurrentThread();

    if (Thread == NULL)
        return -LX_ENOTTY;
    return LxTtyIoctl(Thread->Process, File->Object, Request, Argument);
}

static
ULONG
LxTtyFilePoll(
    _In_ PLX_FILE File,
    _In_opt_ PLX_POLL_ENTRY Entry)
{
    PLX_TTY Tty = File->Object;
    ULONG Mask = 0;

    if (Entry != NULL)
        LxPollAdd(&Tty->Poll, Entry);

    LxTtyLock(Tty);
    if (Tty->Hangup)
    {
        Mask = LX_POLLIN | LX_POLLRDNORM | LX_POLLOUT | LX_POLLWRNORM | LX_POLLHUP | LX_POLLERR;
    }
    else
    {
        if (LxTtyHasInput(Tty))
            Mask |= LX_POLLIN | LX_POLLRDNORM;
        if ((Tty->OutputLength < LX_TTY_OUTPUT) && !Tty->Stopped)
            Mask |= LX_POLLOUT | LX_POLLWRNORM;
    }
    LxTtyUnlock(Tty);
    return Mask;
}

static
LONG
LxTtyFileStat(
    _In_ PLX_FILE File,
    _Out_ PLX_STAT Stat)
{
    PLX_TTY Tty = File->Object;
    LARGE_INTEGER Now;

    RtlZeroMemory(Stat, sizeof(*Stat));
    Stat->Mode = LX_S_IFCHR | Tty->Mode;
    Stat->Nlink = 1;
    Stat->Rdev = File->Rdev ? File->Rdev : LxTtyDevice(Tty);
    Stat->Ino = File->Ino;
    Stat->Dev = (File->Mount != NULL) ? File->Mount->Dev : 0x16;
    Stat->BlkSize = 1024;
    Stat->Uid = Tty->Uid;
    Stat->Gid = Tty->Gid;
    KeQuerySystemTime(&Now);
    LxNtTimeToTimespec(Now.QuadPart, &Stat->Mtime);
    Stat->Atime = Stat->Ctime = Stat->Mtime;
    return 0;
}

static
VOID
LxTtyFileRelease(
    _In_ PLX_FILE File)
{
    PLX_TTY Tty = File->Object;
    BOOLEAN Gone;

    LxTtyLock(Tty);
    Tty->SlaveOpens--;
    Gone = LxTtySlaveGone(Tty);
    if (Gone)
    {
        KeSetEvent(&Tty->OutputReady, IO_NO_INCREMENT, FALSE);
        KeSetEvent(&Tty->InputSpace, IO_NO_INCREMENT, FALSE);
    }
    LxTtyUnlock(Tty);

    if (Gone)
        LxPollWake(&Tty->MasterPoll, LX_POLLIN | LX_POLLHUP);
    LxTtyDereference(Tty);
    File->Object = NULL;
}

const LX_FILE_OPS LxTtyFileOps =
{
    LxTtyFileRead, LxTtyFileWrite, LxTtyFileIoctl, LxTtyFilePoll, LxTtyFileStat, NULL, NULL, NULL, LxTtyFileRelease
};

PLX_FILE
LxTtyOpen(
    _In_ PLX_TTY Tty,
    _In_ ULONG Flags)
{
    PLX_FILE File = LxFileAlloc(&LxTtyFileOps, (Flags & (LX_O_ACCMODE | LX_O_NONBLOCK | LX_O_APPEND)), LX_S_IFCHR);

    if (File == NULL)
        return NULL;
    LxTtyReference(Tty);
    LxTtyLock(Tty);
    Tty->SlaveOpens++;
    Tty->SlaveOpened = TRUE;
    LxTtyUnlock(Tty);
    File->Object = Tty;
    File->Mode = 0620;
    return File;
}

LONG
LxTtyOpenSlave(
    _In_ PLX_PROCESS Process,
    _In_ PLX_TTY Tty,
    _In_ ULONG Flags,
    _Out_ PLX_FILE *Result)
{
    PLX_FILE File;
    BOOLEAN Usable;

    *Result = NULL;
    LxTtyLock(Tty);
    Usable = !Tty->Locked && !Tty->Hangup;
    LxTtyUnlock(Tty);
    if (!Usable)
        return -LX_EIO;

    File = LxTtyOpen(Tty, Flags);
    if (File == NULL)
        return -LX_ENOMEM;
    File->Rdev = LxTtyDevice(Tty);
    if (!(Flags & LX_O_NOCTTY))
        LxTtyAttachControlling(Process, Tty);
    *Result = File;
    return 0;
}

PLX_TTY
LxFileGetTty(
    _In_ PLX_FILE File)
{
    return (File->Ops == &LxTtyFileOps) ? File->Object : NULL;
}

VOID
LxTtyGetAttributes(
    _In_ PLX_TTY Tty,
    _Out_ PULONG Mode,
    _Out_ PULONG Uid,
    _Out_ PULONG Gid)
{
    LxTtyLock(Tty);
    *Mode = LX_S_IFCHR | Tty->Mode;
    *Uid = Tty->Uid;
    *Gid = Tty->Gid;
    LxTtyUnlock(Tty);
}

VOID
LxTtySetAttributes(
    _In_ PLX_TTY Tty,
    _In_ ULONG Mode,
    _In_ ULONG Uid,
    _In_ ULONG Gid)
{
    LxTtyLock(Tty);
    Tty->Mode = Mode & 07777;
    Tty->Uid = Uid;
    Tty->Gid = Gid;
    LxTtyUnlock(Tty);
}

static
LONG64
LxPtmxFileRead(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    ULONG Chunk = (ULONG)min(Length, LX_TTY_BUFFER);
    PUCHAR Data;
    LONG64 Result;

    UNREFERENCED_PARAMETER(Offset);
    if (Chunk == 0)
        return 0;
    Data = LxAllocPaged(Chunk);
    if (Data == NULL)
        return -LX_ENOMEM;
    Result = LxTtyMasterRead(File->Object, Data, Chunk, (File->Flags & LX_O_NONBLOCK) != 0);
    if (Result > 0)
    {
        LONG64 Error = LxCopyToUser(Buffer, Data, (ULONG)Result);

        if (Error != 0)
            Result = Error;
    }
    LxFreePaged(Data);
    return Result;
}

static
LONG64
LxPtmxFileWrite(
    _In_ PLX_FILE File,
    _In_ ULONG64 Buffer,
    _In_ ULONG64 Length,
    _Inout_opt_ PLONG64 Offset)
{
    UCHAR Data[512];
    ULONG64 Total = 0;
    LONG64 Result;

    UNREFERENCED_PARAMETER(Offset);
    while (Total < Length)
    {
        ULONG Chunk = (ULONG)min(Length - Total, sizeof(Data));

        Result = LxCopyFromUser(Data, Buffer + Total, Chunk);
        if (Result == 0)
            Result = LxTtyMasterWrite(File->Object, Data, Chunk, (File->Flags & LX_O_NONBLOCK) != 0);
        if (Result < 0)
            return (Total != 0) ? (LONG64)Total : Result;
        Total += (ULONG64)Result;
        if ((ULONG)Result < Chunk)
            break;
    }
    return (LONG64)Total;
}

static
LONG64
LxPtmxFileIoctl(
    _In_ PLX_FILE File,
    _In_ ULONG Request,
    _In_ ULONG64 Argument)
{
    PLX_TTY Tty = File->Object;
    PLX_THREAD Thread = LxCurrentThread();
    PLX_FILE Slave;
    LX_WINSIZE WinSize;
    LONG Value;
    LONG64 Result;

    if (Thread == NULL)
        return -LX_ENOTTY;

    switch (Request)
    {
        case LX_TIOCGPTN:
            Value = Tty->Index;
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TIOCSPTLCK:
            Result = LxCopyFromUser(&Value, Argument, sizeof(Value));
            if (Result != 0)
                return Result;
            LxTtyLock(Tty);
            Tty->Locked = (Value != 0);
            LxTtyUnlock(Tty);
            return 0;

        case LX_TIOCGPTPEER:
        {
            PSTR Path;

            if (Argument & ~(ULONG64)(LX_O_ACCMODE | LX_O_NOCTTY | LX_O_NONBLOCK | LX_O_CLOEXEC))
                return -LX_EINVAL;
            Path = LxStrPrintf("/dev/pts/%ld", Tty->Index);
            if (Path == NULL)
                return -LX_ENOMEM;
            Result = LxVfsOpenResolve(Thread->Process, LX_AT_FDCWD, Path,
                                      (ULONG)Argument & (LX_O_ACCMODE | LX_O_NOCTTY | LX_O_NONBLOCK), 0, 0, &Slave);
            if ((Result == 0) && (LxFileGetTty(Slave) != Tty))
            {
                LxFileDereference(Slave);
                Result = -LX_EIO;
            }
            if (Result == -LX_ENOENT)
            {
                Result = LxTtyOpenSlave(Thread->Process, Tty, (ULONG)Argument, &Slave);
                if (Result == 0)
                {
                    Slave->Path = Path;
                    Path = NULL;
                }
            }
            LxFree(Path);
            if (Result != 0)
                return Result;
            Result = LxFdInstall(Thread->Process, Slave, 0, (Argument & LX_O_CLOEXEC) != 0);
            LxFileDereference(Slave);
            return Result;
        }

        case LX_TIOCSWINSZ:
            Result = LxCopyFromUser(&WinSize, Argument, sizeof(WinSize));
            if (Result != 0)
                return Result;
            LxTtyApplyWinSize(Tty, &WinSize, Thread->Process->Instance);
            return 0;

        case LX_FIONREAD:
            LxTtyLock(Tty);
            Value = (LONG)min(Tty->OutputLength, LX_TTY_BUFFER - 1);
            LxTtyUnlock(Tty);
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TIOCGPGRP:
        case LX_TIOCGSID:
            LxTtyLock(Tty);
            Value = (LONG)((Request == LX_TIOCGSID) ? Tty->Session : Tty->ForegroundPgrp);
            LxTtyUnlock(Tty);
            if ((Value == 0) && (Request == LX_TIOCGSID))
                return -LX_ENOTTY;
            Value = (LONG)LxGlobalToNr(Thread->Process, (ULONG)Value);
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TIOCNOTTY:
            return -LX_ENOTTY;

        case LX_TIOCPKT:
            Result = LxCopyFromUser(&Value, Argument, sizeof(Value));
            if (Result != 0)
                return Result;
            LxTtyLock(Tty);
            if ((Value != 0) && !Tty->Packet)
                Tty->PacketStatus = 0;
            Tty->Packet = (Value != 0);
            LxTtyUnlock(Tty);
            return 0;

        case LX_TIOCGPKT:
            LxTtyLock(Tty);
            Value = Tty->Packet ? 1 : 0;
            LxTtyUnlock(Tty);
            return LxCopyToUser(Argument, &Value, sizeof(Value));

        case LX_TCFLSH:
            if (Argument > LX_TCIOFLUSH)
                return -LX_EINVAL;
            LxTtyLock(Tty);
            if (Argument != LX_TCOFLUSH)
                LxTtyFlushOutput(Tty, TRUE);
            if (Argument != LX_TCIFLUSH)
            {
                Tty->PendingLength = 0;
                KeSetEvent(&Tty->InputSpace, IO_NO_INCREMENT, FALSE);
            }
            LxTtyUnlock(Tty);
            LxPollWake(&Tty->Poll, LX_POLLOUT | LX_POLLWRNORM);
            LxPollWake(&Tty->MasterPoll, LX_POLLOUT | LX_POLLWRNORM);
            return 0;

        case LX_TCXONC:
            if (Argument > LX_TCION)
                return -LX_EINVAL;
            LxTtyLock(Tty);
            if ((Argument == LX_TCOOFF) || (Argument == LX_TCOON))
            {
                Tty->MasterStopped = (Argument == LX_TCOOFF);
                if (!Tty->MasterStopped)
                    KeSetEvent(&Tty->InputSpace, IO_NO_INCREMENT, FALSE);
            }
            else
            {
                Value = Tty->Termios.Cc[(Argument == LX_TCIOFF) ? LX_VSTOP : LX_VSTART];
                if ((Value != 0) && (Tty->PendingLength < LX_TTY_PENDING))
                    Tty->Pending[Tty->PendingLength++] = (UCHAR)Value;
            }
            LxTtyUnlock(Tty);
            LxTtyReceive(Tty);
            LxPollWake(&Tty->MasterPoll, LX_POLLOUT | LX_POLLWRNORM);
            return 0;

        /* FIXME: TIOCSCTTY on the master attaches the replica, so /dev/tty then opens the replica instead of the master */
        default:
            return LxTtyIoctl(Thread->Process, Tty, Request, Argument);
    }
}

static
ULONG
LxPtmxFilePoll(
    _In_ PLX_FILE File,
    _In_opt_ PLX_POLL_ENTRY Entry)
{
    PLX_TTY Tty = File->Object;
    ULONG Mask = 0;

    if (Entry != NULL)
        LxPollAdd(&Tty->MasterPoll, Entry);

    LxTtyLock(Tty);
    if (Tty->OutputLength != 0)
        Mask |= LX_POLLIN | LX_POLLRDNORM;
    if (Tty->Packet && (Tty->PacketStatus != 0))
        Mask |= LX_POLLIN | LX_POLLRDNORM | LX_POLLPRI;
    if (LxTtySlaveGone(Tty))
        Mask |= LX_POLLHUP;
    if (LxTtyInputRoom(Tty) && !Tty->MasterStopped)
        Mask |= LX_POLLOUT | LX_POLLWRNORM;
    LxTtyUnlock(Tty);
    return Mask;
}

static
LONG
LxPtmxFileStat(
    _In_ PLX_FILE File,
    _Out_ PLX_STAT Stat)
{
    LARGE_INTEGER Now;

    RtlZeroMemory(Stat, sizeof(*Stat));
    Stat->Mode = LX_S_IFCHR | 0666;
    Stat->Nlink = 1;
    Stat->Rdev = (5 << 8) | 2;
    Stat->Ino = File->Ino;
    Stat->Dev = (File->Mount != NULL) ? File->Mount->Dev : 5;
    Stat->BlkSize = 4096;
    Stat->Gid = LX_TTY_GID;
    KeQuerySystemTime(&Now);
    LxNtTimeToTimespec(Now.QuadPart, &Stat->Mtime);
    Stat->Atime = Stat->Ctime = Stat->Mtime;
    return 0;
}

static
VOID
LxPtmxFileRelease(
    _In_ PLX_FILE File)
{
    LxTtyMasterClose(File->Object);
    LxTtyDereference(File->Object);
    File->Object = NULL;
}

static const LX_FILE_OPS LxPtmxFileOps =
{
    LxPtmxFileRead, LxPtmxFileWrite, LxPtmxFileIoctl, LxPtmxFilePoll, LxPtmxFileStat, NULL, NULL, NULL, LxPtmxFileRelease
};

LONG
LxPtmxOpen(
    _In_ PLX_PROCESS Process,
    _In_ PLX_DEVPTS Devpts,
    _In_ ULONG Flags,
    _Out_ PLX_FILE *Result)
{
    PLX_FILE File;
    PLX_TTY Tty;
    NTSTATUS Status;

    *Result = NULL;
    Status = LxTtyCreate(Process->Instance, Devpts, LX_TTY_LOCKED, LxProcessCred(Process)->Fsuid, LxProcessCred(Process)->Fsgid, 0, 0, &Tty);
    if (Status == STATUS_TOO_MANY_OPENED_FILES)
        return -LX_ENOSPC;
    if (!NT_SUCCESS(Status))
        return -LX_ENOMEM;

    File = LxFileAlloc(&LxPtmxFileOps, Flags & (LX_O_ACCMODE | LX_O_NONBLOCK), LX_S_IFCHR);
    if (File == NULL)
    {
        LxTtyMasterClose(Tty);
        LxTtyDereference(Tty);
        return -LX_ENOMEM;
    }
    File->Object = Tty;
    File->Mode = 0666;
    File->Rdev = (5 << 8) | 2;
    *Result = File;
    return 0;
}
