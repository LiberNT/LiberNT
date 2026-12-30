/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Console manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

#include <initguid.h>

DEFINE_GUID(PRIMARY_SAC_CHANNEL_APPLICATION_GUID,
            0x63D02270, 0x8AA4, 0x11D5, 0xBC, 0xCF, 0x80, 0x6D, 0x61, 0x72, 0x69, 0x6F);

#define WRITE_ATTEMPTS 32
#define WRITE_RETRY_DELAY (-100000LL)

LONG CurrentChannelRefCount;
KMUTEX CurrentChannelLock;

PSAC_CHANNEL CurrentChannel;
PSAC_CHANNEL SacChannel;

ULONG ExecutePostConsumerCommand;
PSAC_CHANNEL ExecutePostConsumerCommandData;

BOOLEAN InputInEscape, InputInEscTab, ConMgrLastCharWasCR;
CHAR InputBuffer[SAC_VTUTF8_COL_WIDTH];

BOOLEAN GlobalPagingNeeded, GlobalDoThreads;

VOID
NTAPI
SacPutString(
    _In_ PWCHAR String)
{
    NTSTATUS Status;

    Status = ChannelOWrite(SacChannel, (PCHAR)String, (ULONG)(wcslen(String) * sizeof(WCHAR)));
    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_INIT, "SAC XmlMgrSacPutString: OWrite failed\n");
    }
}

BOOLEAN
NTAPI
SacPutSimpleMessage(
    _In_ ULONG MessageIndex)
{
    PWCHAR Message = GetMessage(MessageIndex);

    if (!Message)
        return FALSE;

    SacPutString(Message);
    return TRUE;
}

NTSTATUS
NTAPI
ConMgrDisplayCurrentChannel(VOID)
{
    NTSTATUS Status;
    BOOLEAN HasRedraw;

    SacAssertMutexLockHeld();

    Status = ChannelHasRedrawEvent(CurrentChannel, &HasRedraw);
    if (!NT_SUCCESS(Status))
        return Status;

    _InterlockedExchange(&CurrentChannel->WriteEnabled, TRUE);
    if (HasRedraw)
        ChannelSetRedrawEvent(CurrentChannel);

    return ChannelOFlush(CurrentChannel);
}

NTSTATUS
NTAPI
ConMgrWriteData(
    _In_ PSAC_CHANNEL Channel,
    _In_ PVOID Buffer,
    _In_ ULONG BufferLength)
{
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    LARGE_INTEGER Interval;
    ULONG i;

    for (i = 0; i < WRITE_ATTEMPTS; i++)
    {
        Status = HeadlessDispatch(HeadlessCmdPutData, Buffer, BufferLength, NULL, NULL);
        if (Status != STATUS_UNSUCCESSFUL)
            break;

        Interval.QuadPart = WRITE_RETRY_DELAY;
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }

    ASSERT(NT_SUCCESS(Status));
    return Status;
}

NTSTATUS
NTAPI
ConMgrFlushData(
    _In_ PSAC_CHANNEL Channel)
{
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
ConMgrIsSacChannel(
    _In_ PSAC_CHANNEL Channel)
{
    return Channel == SacChannel;
}

BOOLEAN
NTAPI
ConMgrIsWriteEnabled(
    _In_ PSAC_CHANNEL Channel)
{
    return ChannelIsEqual(Channel, &CurrentChannel->ChannelId);
}

NTSTATUS
NTAPI
ConMgrInitialize(VOID)
{
    SAC_CHANNEL_ATTRIBUTES Attributes;
    PSAC_CHANNEL Channel;
    PWCHAR Message;
    NTSTATUS Status;

    SacInitializeMutexLock();
    SacAcquireMutexLock();

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.ChannelType = VtUtf8;
    Attributes.Flag = SAC_CHANNEL_FLAG_APPLICATION | SAC_CHANNEL_FLAG_INTERNAL;
    Attributes.ChannelId = PRIMARY_SAC_CHANNEL_APPLICATION_GUID;

    Message = GetMessage(SAC_CHANNEL_NAME);
    ASSERT(Message);
    wcsncpy(Attributes.NameBuffer, Message, SAC_CHANNEL_NAME_SIZE);

    Message = GetMessage(SAC_CHANNEL_DESCRIPTION);
    ASSERT(Message);
    wcsncpy(Attributes.DescriptionBuffer, Message, SAC_CHANNEL_DESCRIPTION_SIZE);

    Status = ChanMgrCreateChannel(&SacChannel, &Attributes);
    if (NT_SUCCESS(Status))
        Status = ChanMgrGetByHandle(SacChannel->ChannelId, &Channel);

    if (NT_SUCCESS(Status))
    {
        SacChannel = CurrentChannel = Channel;

        _InterlockedExchange(&Channel->WriteEnabled, FALSE);
        Status = HeadlessDispatch(HeadlessCmdClearDisplay, NULL, 0, NULL, NULL);
        if (!NT_SUCCESS(Status))
        {
            SAC_DBG(SAC_DBG_INIT, "SAC ConMgrInitialize: Failed dispatch\n");
        }

        SacPutSimpleMessage(SAC_NEWLINE);
        SacPutSimpleMessage(SAC_INIT_STATUS);
        SacPutSimpleMessage(SAC_NEWLINE);
        SacPutSimpleMessage(SAC_PROMPT);
        ConMgrDisplayCurrentChannel();
    }

    SacReleaseMutexLock();

    /* FIXME: a failure is not returned, the caller cannot stop the worker thread it has started */
    return STATUS_SUCCESS;
}

VOID
NTAPI
ConMgrEventMessage(
    _In_ PWCHAR EventMessage,
    _In_ BOOLEAN LockHeld)
{
    if (!LockHeld)
        SacAcquireMutexLock();

    SacPutSimpleMessage(SAC_NEWLINE);
    SacPutString(EventMessage);
    SacPutSimpleMessage(SAC_PROMPT);

    if (!LockHeld)
        SacReleaseMutexLock();
}

BOOLEAN
NTAPI
ConMgrSimpleEventMessage(
    _In_ ULONG MessageIndex,
    _In_ BOOLEAN LockHeld)
{
    PWCHAR Message = GetMessage(MessageIndex);

    if (!Message)
        return FALSE;

    ConMgrEventMessage(Message, LockHeld);
    return TRUE;
}

NTSTATUS
NTAPI
ConMgrDisplayFastChannelSwitchingInterface(
    _In_ PSAC_CHANNEL Channel)
{
    /* TODO: show the name, description and type of the channel and how to switch to it */
    ASSERT(FALSE);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
ConMgrSetCurrentChannel(
    _In_ PSAC_CHANNEL Channel)
{
    NTSTATUS Status;
    BOOLEAN HasRedraw;

    SacAssertMutexLockHeld();

    Status = ChannelHasRedrawEvent(CurrentChannel, &HasRedraw);
    if (!NT_SUCCESS(Status))
        return Status;

    if (HasRedraw)
        ChannelClearRedrawEvent(CurrentChannel);

    _InterlockedExchange(&CurrentChannel->WriteEnabled, FALSE);

    Status = ChanMgrReleaseChannel(CurrentChannel);
    if (!NT_SUCCESS(Status))
        return Status;

    CurrentChannel = Channel;
    _InterlockedExchange(&Channel->WriteEnabled, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ConMgrResetCurrentChannel(
    _In_ BOOLEAN KeepChannel)
{
    NTSTATUS Status;
    PSAC_CHANNEL Channel;

    SacAssertMutexLockHeld();

    Status = ChanMgrGetByHandle(SacChannel->ChannelId, &Channel);
    if (!NT_SUCCESS(Status))
        return Status;

    SacChannel = Channel;
    Status = ConMgrSetCurrentChannel(Channel);
    if (!NT_SUCCESS(Status))
        return Status;

    return KeepChannel ? ConMgrDisplayCurrentChannel()
                       : ConMgrDisplayFastChannelSwitchingInterface(CurrentChannel);
}

NTSTATUS
NTAPI
ConMgrChannelClose(
    _In_ PSAC_CHANNEL Channel)
{
    NTSTATUS Status;

    if (!ConMgrIsWriteEnabled(Channel))
        return STATUS_SUCCESS;

    Status = ConMgrResetCurrentChannel(FALSE);
    ASSERT(NT_SUCCESS(Status));
    return Status;
}

NTSTATUS
NTAPI
ConMgrShutdown(VOID)
{
    NTSTATUS Status;

    if (SacChannel)
    {
        Status = ChannelClose(SacChannel);
        if (!NT_SUCCESS(Status))
        {
            SAC_DBG(SAC_DBG_INIT, "SAC ConMgrShutdown: failed closing SAC channel.\n");
        }

        SacChannel = NULL;
    }

    if (CurrentChannel)
    {
        Status = ChanMgrReleaseChannel(CurrentChannel);
        if (!NT_SUCCESS(Status))
        {
            SAC_DBG(SAC_DBG_INIT, "SAC ConMgrShutdown: failed releasing current channel\n");
        }

        CurrentChannel = NULL;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ConMgrAdvanceCurrentChannel(VOID)
{
    NTSTATUS Status;
    PSAC_CHANNEL Channel;
    ULONG Index;

    SacAssertMutexLockHeld();

    Status = ChanMgrGetNextActiveChannel(CurrentChannel, &Index, &Channel);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ConMgrSetCurrentChannel(Channel);
    if (!NT_SUCCESS(Status))
        return Status;

    return ConMgrDisplayFastChannelSwitchingInterface(Channel);
}

NTSTATUS
NTAPI
ConMgrChannelOWrite(
    _In_ PSAC_CHANNEL Channel,
    _In_ PVOID WriteBuffer)
{
    /* TODO: write the data that follows the channel handle and the size in the request */
    ASSERT(FALSE);
    return STATUS_NOT_IMPLEMENTED;
}

static
BOOLEAN
ConMgrIsPrefix(
    _In_ PCSTR Prefix)
{
    return !strncmp(InputBuffer, Prefix, strlen(Prefix));
}

static
BOOLEAN
ConMgrIsWord(
    _In_ PCSTR Word)
{
    SIZE_T Length = strlen(Word);

    return ConMgrIsPrefix(Word) &&
           ((InputBuffer[Length] == ' ') || (InputBuffer[Length] == ANSI_NULL));
}

VOID
NTAPI
ConMgrProcessInputLine(VOID)
{
    BOOLEAN EnablePaging;
    NTSTATUS Status;

    SAC_DBG(SAC_DBG_INIT, "SAC Input Test: %s\n", InputBuffer);

    if (ConMgrIsPrefix("t"))
    {
        DoTlistCommand();
    }
    else if (ConMgrIsPrefix("?") || ConMgrIsPrefix("help"))
    {
        DoHelpCommand();
    }
    else if (ConMgrIsPrefix("f"))
    {
        DoFullInfoCommand();
    }
    else if (ConMgrIsPrefix("p"))
    {
        DoPagingCommand();
    }
    else if (ConMgrIsPrefix("id"))
    {
        DoMachineInformationCommand();
    }
    else if (ConMgrIsPrefix("crashdump"))
    {
        DoCrashCommand();
    }
    else if (ConMgrIsPrefix("lock"))
    {
        DoLockCommand();
    }
    else if (ConMgrIsPrefix("shutdown"))
    {
        ExecutePostConsumerCommand = Shutdown;
    }
    else if (ConMgrIsPrefix("restart"))
    {
        ExecutePostConsumerCommand = Restart;
    }
    else if (ConMgrIsPrefix("d"))
    {
        EnablePaging = GlobalPagingNeeded;
        Status = HeadlessDispatch(HeadlessCmdDisplayLog, &EnablePaging, sizeof(EnablePaging), NULL, NULL);
        if (!NT_SUCCESS(Status))
        {
            SAC_DBG(SAC_DBG_INIT, "SAC Display Log failed.\n");
        }
    }
    else if (ConMgrIsPrefix("cmd"))
    {
        if (CommandConsoleLaunchingEnabled)
            DoCmdCommand(InputBuffer);
        else
            SacPutSimpleMessage(SACDRV_148);
    }
    else if (ConMgrIsWord("ch"))
    {
        DoChannelCommand(InputBuffer);
    }
    else if (ConMgrIsWord("k"))
    {
        DoKillCommand(InputBuffer);
    }
    else if (ConMgrIsWord("l"))
    {
        DoLowerPriorityCommand(InputBuffer);
    }
    else if (ConMgrIsWord("r"))
    {
        DoRaisePriorityCommand(InputBuffer);
    }
    else if (ConMgrIsWord("m"))
    {
        DoLimitMemoryCommand(InputBuffer);
    }
    else if (ConMgrIsWord("s"))
    {
        DoSetTimeCommand(InputBuffer);
    }
    else if (ConMgrIsWord("i"))
    {
        DoSetIpAddressCommand(InputBuffer);
    }
    else if ((InputBuffer[0] != '\n') && (InputBuffer[0] != ANSI_NULL))
    {
        SacPutSimpleMessage(SAC_UNKNOWN_COMMAND);
    }
}

static
VOID
ConMgrReadInputLine(VOID)
{
    CHAR End = ANSI_NULL;
    WCHAR LastChar;
    CHAR ReadBuffer[sizeof(WCHAR)] = { ANSI_NULL };
    ULONG ReadSize, i;

    do
    {
        LastChar = ChannelIReadLast(CurrentChannel);
    } while (((LastChar == UNICODE_NULL) || (LastChar == L' ') || (LastChar == L'\t')) &&
             ChannelIBufferLength(CurrentChannel));

    ReadBuffer[0] = (CHAR)LastChar;
    ChannelIWrite(CurrentChannel, ReadBuffer, sizeof(CHAR));
    ChannelIWrite(CurrentChannel, &End, sizeof(End));

    do
    {
        ChannelIRead(CurrentChannel, ReadBuffer, sizeof(ReadBuffer), &ReadSize);
    } while (ReadSize && ((ReadBuffer[0] == ' ') || (ReadBuffer[0] == '\t')));

    InputBuffer[0] = ReadBuffer[0];
    i = 1;
    do
    {
        ChannelIRead(CurrentChannel, ReadBuffer, sizeof(ReadBuffer), &ReadSize);
        ASSERT(i < RTL_NUMBER_OF(InputBuffer));
        InputBuffer[i++] = ReadBuffer[0];
    } while (ReadSize);

    for (i = 0; InputBuffer[i]; i++)
    {
        ASSERT(i < RTL_NUMBER_OF(InputBuffer));
        if ((InputBuffer[i] >= 'A') && (InputBuffer[i] <= 'Z'))
            InputBuffer[i] += 'a' - 'A';
    }
}

VOID
NTAPI
ConMgrSerialPortConsumer(VOID)
{
    NTSTATUS Status;
    CHAR Char, Escape = '\x1B';
    WCHAR Echo[3];

    SAC_DBG(SAC_DBG_MACHINE, "SAC ConMgrSerialPortConsumer: Entering.\n");

    SacAcquireMutexLock();
    ASSERT(CurrentChannel);

    while (NT_SUCCESS(SerialBufferGetChar(&Char)))
    {
        if ((Char == Escape) && !InputInEscape)
        {
            InputInEscTab = FALSE;
            InputInEscape = TRUE;
            continue;
        }

        if ((Char == '\t') && InputInEscape)
        {
            ASSERT(InputInEscTab == FALSE);

            InputInEscape = FALSE;
            Status = ConMgrAdvanceCurrentChannel();
            if (!NT_SUCCESS(Status))
                break;

            InputInEscTab = TRUE;
            continue;
        }

        if ((Char == '0') && InputInEscTab)
        {
            ASSERT(InputInEscape == FALSE);

            InputInEscTab = FALSE;
            if (!CurrentChannel->WriteEnabled)
            {
                Status = ConMgrResetCurrentChannel(FALSE);
                if (!NT_SUCCESS(Status))
                    break;
            }

            continue;
        }

        InputInEscTab = FALSE;
        if (!CurrentChannel->WriteEnabled)
        {
            InputInEscape = FALSE;
            Status = ConMgrDisplayCurrentChannel();
            if (!NT_SUCCESS(Status))
                break;

            continue;
        }

        if (InputInEscape && (CurrentChannel != SacChannel))
            ChannelIWrite(CurrentChannel, &Escape, sizeof(Escape));

        if (Char != Escape)
            InputInEscape = FALSE;

        ChannelIWrite(CurrentChannel, &Char, sizeof(Char));

        if (CurrentChannel != SacChannel)
            continue;

        if (ConMgrLastCharWasCR && (Char == '\n'))
        {
            ChannelIReadLast(CurrentChannel);
            ConMgrLastCharWasCR = FALSE;
            continue;
        }

        ConMgrLastCharWasCR = (Char == '\r');

        if ((Char == '\r') || (Char == '\n') || (Char == '\x03'))
        {
            if (Char != '\x03')
                SacPutString(L"\r\n");

            ChannelIReadLast(CurrentChannel);
            ConMgrReadInputLine();

            ASSERT(ExecutePostConsumerCommand == Nothing);
            ConMgrProcessInputLine();
            SacPutSimpleMessage(SAC_PROMPT);

            if (ExecutePostConsumerCommand != Nothing)
                break;

            continue;
        }

        if ((Char == '\b') || (Char == '\x7F'))
        {
            if (ChannelIBufferLength(CurrentChannel))
                ChannelIReadLast(CurrentChannel);

            if (ChannelIBufferLength(CurrentChannel))
            {
                SacPutString(L"\b \b");
                ChannelIReadLast(CurrentChannel);
            }

            continue;
        }

        if (Char == '\t')
        {
            ChannelIReadLast(CurrentChannel);
            SacPutString(L"\a");
            continue;
        }

        if (ChannelIBufferLength(CurrentChannel) == (SAC_VTUTF8_COL_WIDTH - 2))
        {
            _swprintf(Echo, L"\b%c", Char);
            SacPutString(Echo);

            ChannelIReadLast(CurrentChannel);
            ChannelIReadLast(CurrentChannel);
            ChannelIWrite(CurrentChannel, &Char, sizeof(Char));
            continue;
        }

        _swprintf(Echo, L"%c", Char);
        SacPutString(Echo);
    }

    SacReleaseMutexLock();
    SAC_DBG(SAC_DBG_MACHINE, "SAC ConMgrSerialPortConsumer: Exiting.\n");
}

VOID
NTAPI
ConMgrWorkerProcessEvents(
    _In_ PSAC_DEVICE_EXTENSION DeviceExtension)
{
    SAC_DBG(SAC_DBG_ENTRY_EXIT, "SAC WorkerProcessEvents: Entering.\n");

    /* TODO: set RundownEvent and leave when the device is torn down, FreeDeviceData waits for it */
    while (TRUE)
    {
        KeWaitForSingleObject(&DeviceExtension->Event, Executive, KernelMode, FALSE, NULL);

        ConMgrSerialPortConsumer();
        switch (ExecutePostConsumerCommand)
        {
            case Restart:
                DoRebootCommand(FALSE);
                break;

            case Close:
                ChanMgrCloseChannel(ExecutePostConsumerCommandData);
                ChanMgrReleaseChannel(ExecutePostConsumerCommandData);
                break;

            case Shutdown:
                DoRebootCommand(TRUE);
                break;
        }

        ExecutePostConsumerCommand = Nothing;
        ExecutePostConsumerCommandData = NULL;
    }
}

NTSTATUS
NTAPI
ConMgrGetChannelCloseMessage(
    _In_ PSAC_CHANNEL Channel,
    _In_ NTSTATUS CloseStatus,
    _Out_ PWCHAR OutputBuffer)
{
    /* TODO: format the message that says how the channel was closed */
    ASSERT(FALSE);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
ConMgrHandleEvent(
    _In_ ULONG EventCode,
    _In_ PSAC_CHANNEL Channel,
    _Out_ PVOID Data)
{
    /* TODO: report created and closed channels, channel output, command service changes and system shutdown */
    ASSERT(FALSE);
    return STATUS_NOT_IMPLEMENTED;
}
