/*
 * PROJECT:     LiberNT Network Kernel Debugger Transport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transport module entry points and the terminal channel of the built-in debugger
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "kdnet.h"

#define KDNET_ENTROPY_SAMPLES   1024
#ifdef REMOTE_ASSISTANCE
#define KDNET_LINK_LIMIT        (4 * KDNET_SECOND)
#define KDNET_ADDRESS_LIMIT     (12 * KDNET_SECOND)
#endif
#define KDNET_RECEIVE_BURST     32
#define KDNET_CLOCK_STALL_LIMIT 256
#define KDNET_CLOCK_STEP        50

KDNET_OPTIONS KdNetOptions;
volatile LONG KdNetReady;
BOOLEAN KdNetNative;
BOOLEAN KdNetBroadcasting;

static LARGE_INTEGER KdpFrequency;
static LONGLONG KdpLastCounter;
static ULONG64 KdpClockOffset;
static ULONG KdpClockStalled;
static BOOLEAN KdpInService;
static BOOLEAN KdpHostShown;
#ifdef REMOTE_ASSISTANCE
static ULONG64 KdpAdapterStart;
static BOOLEAN KdpNetworkAsked;
static ULONG64 KdpOnlineTime;
#endif

ULONG64
KdNetTime(VOID)
{
    LARGE_INTEGER Counter, Frequency;

    Counter = KeQueryPerformanceCounter(&Frequency);
    if (!KdpFrequency.QuadPart)
        KdpFrequency = Frequency;

    if (Counter.QuadPart != KdpLastCounter)
    {
        KdpLastCounter = Counter.QuadPart;
        KdpClockStalled = 0;
    }
    else if (KdpClockStalled < KDNET_CLOCK_STALL_LIMIT)
    {
        KdpClockStalled++;
    }
    else
    {
        KeStallExecutionProcessor(KDNET_CLOCK_STEP);
        KdpClockOffset += KDNET_CLOCK_STEP;
    }

    return (ULONG64)(Counter.QuadPart / KdpFrequency.QuadPart) * KDNET_SECOND +
           (ULONG64)(Counter.QuadPart % KdpFrequency.QuadPart) * KDNET_SECOND / KdpFrequency.QuadPart +
           KdpClockOffset;
}

static
BOOLEAN
KdpHostUnresolved(VOID)
{
#ifdef REMOTE_ASSISTANCE
    return KdNetOptions.HostName[0] && !KdNetOptions.HostIp;
#else
    return FALSE;
#endif
}

/* The adapter may be on another network now; the answer to a new lookup shows that it reaches the host */
static
VOID
KdpStartNetwork(VOID)
{
    KdIpInitialize();
#ifdef REMOTE_ASSISTANCE
    if (KdNetOptions.HostName[0])
        KdNetOptions.HostIp = 0;
#endif
}

static
BOOLEAN
KdpIsConnected(VOID)
{
    /* TODO: the relay acknowledges nothing, so reaching it means having an address and the relay's resolved name */
    return KdNetReady && KdIpAddress && !KdpHostUnresolved();
}

static
VOID
KdpShowHost(VOID)
{
    if (KdpHostShown || !KdpIsConnected() || !KdNetHost.ShowPrompt)
        return;

    KdpHostShown = TRUE;

    /* The host draws the key with every prompt, and the key is all a person needs to see */
    KdNetHost.ShowPrompt(NULL);
}

VOID
KdNetService(VOID)
{
    PUCHAR Frame;
    ULONG Length, Handle, Count;
    ULONG64 Now;

    if (KdpInService)
        return;

    KdpInService = TRUE;
#ifdef REMOTE_ASSISTANCE
    if (KdNicService())
        KdpStartNetwork();

    if (!KdNicLinkState || !KdIpAddress)
        KdpOnlineTime = KdNetTime();
#endif
    for (Count = 0; Count < KDNET_RECEIVE_BURST; Count++)
    {
        if (!KdNicReceive(&Frame, &Length, &Handle))
            break;

        if (!KdIpInput(Frame, Length))
            KdShareReceive(Frame, Length);
        KdNicRelease(Handle);
    }
    KdShareService();

    Now = KdNetTime();
    KdIpTimer(Now);
    if (KdNetNative)
        KdNativeTimer(Now);
    else
        KdSessionTimer(Now);
    KdpShowHost();
    KdpInService = FALSE;
}

#ifdef REMOTE_ASSISTANCE
BOOLEAN
KdNetWantsAdapter(VOID)
{
    if (!KdNetReady || KdNetOptions.Broadcast)
        return FALSE;

    if (!KdNicLinkState || !KdIpAddress)
        return TRUE;

    /* An address is not yet a way to the host, but the lookup needs its time */
    return KdpHostUnresolved() && KdNetTime() - KdpOnlineTime >= KDNET_LINK_LIMIT;
}

/* The machine has crashed: its log stays on the cable, and remote assistance joins on the same adapter */
static
VOID
KdpStartCrashRelay(VOID)
{

    ASSERT(KdNetReady && KdNetBroadcasting && KdNetOptions.Broadcast && !KdNetNative);
    KdNetOptions.CrashRelay = FALSE;
    if (!KdNetOptions.HostIp && !KdNetOptions.HostName[0])
        RtlCopyMemory(KdNetOptions.HostName, KDNET_DEFAULT_HOST, sizeof(KDNET_DEFAULT_HOST));

    /* TODO: a network without DHCP; the address the system used on the adapter is not known here */
    KdNetOptions.Broadcast = FALSE;
    KdSessionInitialize();
}

/* Nothing but the debugger runs any more, so every adapter is free to try until one reaches a network */
static
VOID
KdpFindCrashNetwork(VOID)
{
    ULONG64 Now = KdNetTime(), Limit = KDNET_LINK_LIMIT;

    if (!KdpAdapterStart)
        KdpAdapterStart = Now;

    if (KdNicLinkState)
    {
        /* The cable debugger may be listening on an adapter that has a link and no address */
        if (KdNetBroadcasting || (KdIpAddress && !KdpHostUnresolved()))
        {
            KdpAdapterStart = Now;
            return;
        }

        Limit = KDNET_ADDRESS_LIMIT;
    }

    if (KdNicStarted() && Now - KdpAdapterStart < Limit)
        return;

    if (!KdpNetworkAsked && KdNetHost.ShowPrompt)
    {
        KdpNetworkAsked = TRUE;
        KdNetHost.ShowPrompt("Remote assistance: connect a network cable, or a phone with USB tethering on");
    }

    KdNicTakeNext();
    KdpStartNetwork();
    KdpAdapterStart = KdNetTime();
}

static
VOID
KdpServeCrash(VOID)
{
    if (!KdNetHost.QueryState || !(KdNetHost.QueryState() & KD_TERMINAL_STATE_CRASHED))
        return;

    if (KdNetOptions.CrashRelay)
        KdpStartCrashRelay();

    if (!KdNetOptions.Broadcast)
        KdpFindCrashNetwork();
}
#endif

static
PCSTR
KdpFindOption(
    _In_ PCSTR Options,
    _In_ PCSTR Name)
{
    SIZE_T Length = strlen(Name);
    PCSTR Cursor = Options;

    while ((Cursor = strstr(Cursor, Name)) != NULL)
    {
        if ((Cursor == Options || Cursor[-1] == ' ' || Cursor[-1] == '/') && Cursor[Length] == '=')
            return Cursor + Length + 1;

        Cursor += Length;
    }

    return NULL;
}

static
BOOLEAN
KdpParseNumbers(
    _In_ PCSTR Text,
    _In_ CHAR Separator,
    _Out_writes_(Count) PULONG Values,
    _In_ ULONG Count)
{
    ULONG i, Value;

    for (i = 0; i < Count; i++)
    {
        if (*Text < '0' || *Text > '9')
            return FALSE;

        Value = 0;
        while (*Text >= '0' && *Text <= '9')
        {
            Value = Value * 10 + (*Text++ - '0');
            if (Value > 0xFFFF)
                return FALSE;
        }

        Values[i] = Value;
        if (i + 1 < Count && *Text++ != Separator)
            return FALSE;
    }

    return *Text == ANSI_NULL || *Text == ' ';
}

static
VOID
KdpParseOptions(
    _Inout_opt_z_ PCHAR Options)
{
    ULONG Values[4], i;
    PCSTR Text;
    PCHAR Secret;
#if DBG && defined(REMOTE_ASSISTANCE)
    BOOLEAN NoHost;
#endif

    RtlZeroMemory(&KdNetOptions, sizeof(KdNetOptions));
    KdNetOptions.HostPort = KDNET_DEFAULT_PORT;
#if !DBG
    /* DHCP, a host address and the relay serve remote assistance, so a release build debugs over a cable only */
    KdNetOptions.Broadcast = TRUE;
    KdNetBroadcasting = TRUE;
#endif
    if (!Options)
        return;

#if DBG
    Text = KdpFindOption(Options, "LOCAL_BROADCAST");
    KdNetOptions.Broadcast = Text && *Text == '1';
    KdNetBroadcasting = KdNetOptions.Broadcast;
#ifdef REMOTE_ASSISTANCE
    Text = KdpFindOption(Options, "CRASH_RELAY");
    KdNetOptions.CrashRelay = KdNetOptions.Broadcast && Text && *Text == '1';
    NoHost = !KdpFindOption(Options, "HOST_IP") && !KdpFindOption(Options, "HOST_NAME");
    if (NoHost && !KdNetOptions.Broadcast)
        RtlCopyMemory(KdNetOptions.HostName, KDNET_DEFAULT_HOST, sizeof(KDNET_DEFAULT_HOST));
#endif

#endif

    Text = KdpFindOption(Options, "HOST_IP");
    if ((DBG || KdNetNative) && Text && KdpParseNumbers(Text, '.', Values, 4) &&
        Values[0] < 256 && Values[1] < 256 && Values[2] < 256 && Values[3] < 256)
    {
        KdNetOptions.HostIp = KDNET_IP(Values[0], Values[1], Values[2], Values[3]);
    }

#ifdef REMOTE_ASSISTANCE
    Text = KdpFindOption(Options, "HOST_NAME");
    if (Text && !KdNetOptions.HostIp)
    {
        for (i = 0; i < sizeof(KdNetOptions.HostName) - 1 && Text[i] && Text[i] != ' '; i++)
            KdNetOptions.HostName[i] = Text[i];

        KdNetOptions.HostName[i] = ANSI_NULL;
    }
#endif

    Text = KdpFindOption(Options, "HOST_PORT");
    if (Text && KdpParseNumbers(Text, ANSI_NULL, Values, 1) && Values[0])
        KdNetOptions.HostPort = (USHORT)Values[0];

    Text = KdpFindOption(Options, "BUSPARAMS");
    if (Text && KdpParseNumbers(Text, '.', Values, 3) &&
        Values[0] < 256 && Values[1] < PCI_MAX_DEVICES && Values[2] < PCI_MAX_FUNCTION)
    {
        KdNetOptions.HaveLocation = TRUE;
        KdNetOptions.Bus = Values[0];
        KdNetOptions.Device = Values[1];
        KdNetOptions.Function = Values[2];
    }

    Text = KdpFindOption(Options, "ENCRYPTION_KEY");
    if (Text)
    {
        for (i = 0; i < sizeof(KdNetOptions.Key) - 1 && Text[i] && Text[i] != ' '; i++)
            KdNetOptions.Key[i] = Text[i];

        KdNetOptions.Key[i] = ANSI_NULL;
        KdNetOptions.HaveKey = i != 0;
        for (Secret = Options + (Text - Options); *Secret && *Secret != ' '; Secret++)
            *Secret = '*';
    }
}

static
VOID
KdpGatherEntropy(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    LARGE_INTEGER Samples[16], Time;
    ULONG i, Value;

    for (i = 0; i < KDNET_ENTROPY_SAMPLES; i++)
    {
        Samples[i % RTL_NUMBER_OF(Samples)] = KeQueryPerformanceCounter(NULL);
        KeStallExecutionProcessor(1);
        if (i % RTL_NUMBER_OF(Samples) == RTL_NUMBER_OF(Samples) - 1)
            KdCryptoAddEntropy(Samples, sizeof(Samples));
    }

    for (i = 0; i < 64 && KdNetArchRandom(&Value); i++)
        KdCryptoAddEntropy(&Value, sizeof(Value));

    KeQuerySystemTime(&Time);
    KdCryptoAddEntropy(&Time, sizeof(Time));
    Time.QuadPart = KeQueryInterruptTime();
    KdCryptoAddEntropy(&Time, sizeof(Time));
    KdCryptoAddEntropy(&LoaderBlock, sizeof(LoaderBlock));
    if (LoaderBlock->Extension &&
        LoaderBlock->Extension->Size >= RTL_SIZEOF_THROUGH_FIELD(LOADER_PARAMETER_EXTENSION, BootEntropyResult))
    {
        KdCryptoAddEntropy(&LoaderBlock->Extension->BootEntropyResult,
                           sizeof(LoaderBlock->Extension->BootEntropyResult));
    }
}

static
VOID
NTAPI
KdpTerminalConfigure(
    _Inout_opt_z_ PCHAR LoadOptions)
{
    KdpParseOptions(LoadOptions);
}

static
NTSTATUS
NTAPI
KdpTerminalInitialize(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    NTSTATUS Status;

    if (KdNetReady)
        return STATUS_SUCCESS;

    Status = KdCryptoInitialize();
    if (!NT_SUCCESS(Status))
        return Status;

    KdpGatherEntropy(LoaderBlock);
    Status = KdNicInitialize(LoaderBlock);
    if (!NT_SUCCESS(Status))
        return Status;

    KdCryptoAddEntropy(KdNicAddress, sizeof(KdNicAddress));
    KdIpInitialize();

    if (KdNetNative)
        KdNativeStart();
    else
        KdSessionInitialize();
#ifdef REMOTE_ASSISTANCE
    if (KdNicStarted() || KdNicMayAppear())
#endif
        KdShareInitialize();
    WriteRelease(&KdNetReady, TRUE);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
KdpTerminalWrite(
    _In_reads_bytes_(Length) const CHAR *Buffer,
    _In_ ULONG Length)
{
    KdSessionWrite(Buffer, Length);
    if (KdNetReady)
        KdNetService();
}

static
BOOLEAN
NTAPI
KdpTerminalRead(
    _Out_ PUCHAR Byte)
{
    if (!KdNetReady)
        return FALSE;

    KdNetStopped = TRUE;
#ifdef REMOTE_ASSISTANCE
    KdpServeCrash();
#endif
    if (KdSessionRead(Byte))
        return TRUE;

    KdNetService();
    return KdSessionRead(Byte);
}

static
BOOLEAN
NTAPI
KdpTerminalPoll(VOID)
{
    if (!KdNetReady)
        return FALSE;

    KdNetStopped = FALSE;
    KdNetService();
    return KdSessionTakeBreak();
}

static
BOOLEAN
NTAPI
KdpTerminalQueryAttached(
    _Out_opt_ PULONG Columns,
    _Out_opt_ PULONG Rows)
{
    return KdNetReady && KdSessionAttached(Columns, Rows);
}

static
ULONG
NTAPI
KdpTerminalQueryStatus(
    _Out_writes_z_(Size) PCHAR Buffer,
    _In_ ULONG Size)
{
    ULONG Host = KdNetOptions.HostIp;
    int Length;

    /* Each conversion is cast so its type matches its specifier in every build */

    if (!Size)
        return 0;

    if (!KdNetReady || !KdNicStarted())
    {
        Length = _snprintf(Buffer, Size, "Network debugger: no usable network card");
    }
    else if (KdNetOptions.Broadcast)
    {
        Length = _snprintf(Buffer, Size,
                           "Network debugger: %02x-%02x-%02x-%02x-%02x-%02x broadcasts to UDP port %u%s",
                           KdNicAddress[0], KdNicAddress[1], KdNicAddress[2],
                           KdNicAddress[3], KdNicAddress[4], KdNicAddress[5], KDNET_BROADCAST_OUTPUT_PORT,
                           KdNicLinkState ? "" : ", no link yet");
    }
    else if (!KdIpAddress)
    {
        Length = _snprintf(Buffer, Size,
                           "Network debugger: %02x-%02x-%02x-%02x-%02x-%02x has no address yet",
                           KdNicAddress[0], KdNicAddress[1], KdNicAddress[2],
                           KdNicAddress[3], KdNicAddress[4], KdNicAddress[5]);
    }
#ifdef REMOTE_ASSISTANCE
    else if (KdpHostUnresolved())
    {
        Length = _snprintf(Buffer, Size,
                           "Network debugger: %lu.%lu.%lu.%lu cannot resolve %s yet",
                           (unsigned long)KdIpAddress >> 24, (unsigned long)(KdIpAddress >> 16) & 255,
                           (unsigned long)(KdIpAddress >> 8) & 255, (unsigned long)KdIpAddress & 255,
                           KdNetOptions.HostName);
    }
#endif
    else if (Host)
    {
        Length = _snprintf(Buffer, Size,
                           "Network debugger: %lu.%lu.%lu.%lu to %lu.%lu.%lu.%lu port %u%s",
                           (unsigned long)KdIpAddress >> 24, (unsigned long)(KdIpAddress >> 16) & 255,
                           (unsigned long)(KdIpAddress >> 8) & 255, (unsigned long)KdIpAddress & 255,
                           (unsigned long)Host >> 24, (unsigned long)(Host >> 16) & 255,
                           (unsigned long)(Host >> 8) & 255, (unsigned long)Host & 255,
                           (unsigned int)KdNetOptions.HostPort,
                           KdSessionAttached(NULL, NULL) ? ", attached" : "");
    }
    else
    {
        Length = _snprintf(Buffer, Size,
                           "Network debugger: %lu.%lu.%lu.%lu port %u%s",
                           (unsigned long)KdIpAddress >> 24, (unsigned long)(KdIpAddress >> 16) & 255,
                           (unsigned long)(KdIpAddress >> 8) & 255, (unsigned long)KdIpAddress & 255,
                           (unsigned int)KdNetOptions.HostPort,
                           KdSessionAttached(NULL, NULL) ? ", attached" : "");
    }

    if (Length < 0 || (ULONG)Length >= Size)
        Length = Size - 1;

    Buffer[Length] = ANSI_NULL;
    return Length;
}

static
ULONG
NTAPI
KdpTerminalQueryKey(
    _Out_writes_z_(Size) PCHAR Buffer,
    _In_ ULONG Size)
{
    int Length;

    if (!Size)
        return 0;

    *Buffer = ANSI_NULL;
    if (!KdpIsConnected() || KdNetOptions.HaveKey)
        return 0;

    Length = _snprintf(Buffer, Size, "%s", KdSessionKeyText);
    if (Length < 0 || (ULONG)Length >= Size)
        Length = Size - 1;

    Buffer[Length] = ANSI_NULL;
    return Length;
}

/* The kernel holds the debugger port around both */
static
VOID
NTAPI
KdpTerminalSave(VOID)
{
    if (KdNetReady)
        KdNicSave();
}

static
VOID
NTAPI
KdpTerminalRestore(VOID)
{
    if (!KdNetReady)
        return;

    KdNicRestore();
    KdpStartNetwork();
}

static
VOID
NTAPI
KdpTerminalSetHost(
    _In_ const KD_TERMINAL_HOST *Host)
{
    KdNetHost = *Host;
}

NTSTATUS
NTAPI
KdQueryTerminalInterface(
    _Out_ PKD_TERMINAL_INTERFACE Interface)
{
    Interface->Version = KD_TERMINAL_INTERFACE_VERSION;
    Interface->Configure = KdpTerminalConfigure;
    Interface->Initialize = KdpTerminalInitialize;
    Interface->Write = KdpTerminalWrite;
    Interface->Read = KdpTerminalRead;
    Interface->Poll = KdpTerminalPoll;
    Interface->QueryAttached = KdpTerminalQueryAttached;
    Interface->QueryStatus = KdpTerminalQueryStatus;
    Interface->QueryKey = KdpTerminalQueryKey;
    Interface->SetHost = KdpTerminalSetHost;
    Interface->Save = KdpTerminalSave;
    Interface->Restore = KdpTerminalRestore;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KdDebuggerInitialize0(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    KdNetNative = TRUE;
    if (!LoaderBlock || !LoaderBlock->LoadOptions)
        return STATUS_INVALID_PARAMETER;
    KdpParseOptions(LoaderBlock->LoadOptions);
    KdNetOptions.Broadcast = FALSE;
    KdNetBroadcasting = FALSE;
#ifdef REMOTE_ASSISTANCE
    KdNetOptions.HostName[0] = ANSI_NULL;
#endif
    return KdNativeConfigure();
}

NTSTATUS
NTAPI
KdDebuggerInitialize1(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    return KdpTerminalInitialize(LoaderBlock);
}

NTSTATUS
NTAPI
KdD0Transition(VOID)
{
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KdD3Transition(VOID)
{
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KdSave(
    _In_ BOOLEAN SleepTransition)
{
    UNREFERENCED_PARAMETER(SleepTransition);

    KdpTerminalSave();
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KdRestore(
    _In_ BOOLEAN SleepTransition)
{
    UNREFERENCED_PARAMETER(SleepTransition);

    KdpTerminalRestore();
    return STATUS_SUCCESS;
}
