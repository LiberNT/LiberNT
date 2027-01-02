/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Putting the debug output on the screen
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <drivers/bootvid/display.h>
#include "kd.h"
#include "kdterminal.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

PKDP_EARLY_SCREEN_ROUTINE KdpEarlyScreenRoutine;

/*
 * Whether the screen provider is allowed to write at all. Between the moment
 * a graphics driver takes the display and the moment the machine stops, the
 * boot video driver must not touch it.
 */
static BOOLEAN KdpScreenInitialised = FALSE;

static BOOLEAN KdpScreenJoinedForStop = FALSE;

static BOOLEAN KdpScreenJoinedEarly = FALSE;

/* Between KdpScreenEnterStop() and KdpScreenRelease(): what is printed is drawn at once */
static BOOLEAN KdpScreenStopped = FALSE;

/* The stop has not waited for anyone yet, so the display is still with its owner */
static BOOLEAN KdpScreenPending = FALSE;

#define KDP_SCREEN_TEXT_SIZE 8192

/*
 * What the running machine printed. Drawing it where it is printed would keep
 * the processor at HIGH_LEVEL with interrupts off for a whole repaint, so a DPC
 * draws it instead, all that has piled up in one go.
 */
static KSPIN_LOCK KdpScreenQueueLock;
static CHAR KdpScreenQueue[KDP_SCREEN_TEXT_SIZE];
static ULONG KdpScreenQueued;
static KDPC KdpScreenDpc;
static LONG KdpScreenDpcReady = FALSE;
static LONG KdpScreenDrawing;
static CHAR KdpScreenDpcText[KDP_SCREEN_TEXT_SIZE + 1];

static PEX_TIMER KdpScreenTimer;
static LONG64 KdpScreenFrameStart;

#define KDP_SCREEN_RATE 60

/* What a stopped machine draws, collected while the debugger runs a command */
static CHAR KdpScreenStopText[KDP_SCREEN_TEXT_SIZE + 1];
static ULONG KdpScreenStopLength;
static BOOLEAN KdpScreenHeld = FALSE;
static LARGE_INTEGER KdpScreenHeldSince;

#define KDP_SCREEN_HOLD_MS 50

#define KDP_SCREEN_ROW_SIZE 1024

/* The row being drawn, after a leading '\r' that sends the boot video driver back to its start */
static CHAR KdpScreenRow[KDP_SCREEN_ROW_SIZE + 2] = "\r";
static ULONG KdpScreenRowLength;
static ULONG KdpScreenColumns;

/* The part of the screen the console was laid out on */
static ULONG KdpScreenWidth;
static ULONG KdpScreenHeight;

/* PRIVATE FUNCTIONS **********************************************************/

static
VOID
NTAPI
KdpScreenPrint(
    _In_ PCCH String,
    _In_ ULONG Length);

static
VOID
KdpScreenFlushStop(VOID);

static
VOID
KdpScreenAddStop(
    _In_reads_bytes_(Length) PCCH String,
    _In_ ULONG Length);

#define KDP_SCREEN_REPLAY_SIZE  4096
#define KDP_SCREEN_REPLAY_LINES 24

static CHAR KdpScreenReplay[KDP_SCREEN_REPLAY_SIZE];

#define KDP_SCREEN_BOOT_TEXT_SIZE 16384

static CHAR KdpScreenBootText[KDP_SCREEN_BOOT_TEXT_SIZE + 1];

static
VOID
KdpScreenSetConsole(
    _In_ BOOLEAN Clear)
{
    VID_DISPLAY_INFO DisplayInfo;
    ULONG Width = SCREEN_WIDTH;
    ULONG Height = SCREEN_HEIGHT;
    ULONG Right = SCREEN_WIDTH - 1;
    ULONG Columns = 0;

    InbvUseCompactFont();

    if (InbvQueryDisplayInfo(&DisplayInfo) &&
        (DisplayInfo.Width >= SCREEN_WIDTH) &&
        (DisplayInfo.Height >= SCREEN_HEIGHT) &&
        (DisplayInfo.CharacterWidth != 0))
    {
        Width = DisplayInfo.Width;
        Height = DisplayInfo.Height;
        Right = Width - (Width % DisplayInfo.CharacterWidth) - 1;
        Columns = (Right + 1) / DisplayInfo.CharacterWidth;
    }

    /* FIXME: rows wider than KDP_SCREEN_ROW_SIZE or of unknown width are not tracked, so a backspace erases nothing there */
    KdpScreenColumns = (Columns <= KDP_SCREEN_ROW_SIZE) ? Columns : 0;

    /* The display driver may show less of the screen than the console was laid out for */
    if ((Width != KdpScreenWidth) || (Height != KdpScreenHeight))
        Clear = TRUE;

    KdpScreenWidth = Width;
    KdpScreenHeight = Height;

    if (Clear)
    {
        InbvResetDisplay();
        InbvSolidColorFill(0, 0, Width - 1, Height - 1, BV_COLOR_BLACK);
        InbvSetScrollRegion(0, 0, Right, Height - 1);
    }

    if (Clear || (KdpScreenRowLength >= KdpScreenColumns))
        KdpScreenRowLength = 0;

    InbvSetTextColor(BV_COLOR_WHITE);
    InbvInstallDisplayStringFilter(NULL);
    InbvEnableDisplayString(TRUE);
}

static
ULONG
KdpScreenFirstVisible(
    _In_reads_(Length) PCCH Text,
    _In_ ULONG Length)
{
    VID_DISPLAY_INFO DisplayInfo;
    ULONG Rows, Lines = 0, Index;

    ASSERT((Text != NULL) || (Length == 0));

    if (!InbvQueryDisplayInfo(&DisplayInfo) || (DisplayInfo.CharacterHeight == 0))
        return 0;

    Rows = DisplayInfo.Height / DisplayInfo.CharacterHeight;
    if (Rows == 0)
        return 0;

    for (Index = Length; Index != 0; Index--)
    {
        if ((Text[Index - 1] == '\n') && (++Lines > Rows))
        {
            ASSERT(Index <= Length);
            return Index;
        }
    }

    return 0;
}

static
VOID
KdpScreenJoin(VOID)
{
    PKDP_PROVIDER Table = &KdpProviderTable[KdScreen];

    if (KdpScreenInitialised)
        return;

    Table->Print = KdpScreenPrint;
    if (!KdpScreenJoinedEarly)
        InsertTailList(&KdProviders, &Table->Link);
    KdpScreenInitialised = TRUE;
}

static
VOID
NTAPI
KdpScreenPrintCallback(
    _In_ PSTRING Output,
    _In_ ULONG ComponentId,
    _In_ ULONG Level)
{
    UNREFERENCED_PARAMETER(ComponentId);
    UNREFERENCED_PARAMETER(Level);

    KdpScreenPrint(Output->Buffer, Output->Length);
}

/*
 * Takes the display and makes it fit to read text on. Returns TRUE when it had
 * to be taken from somebody.
 */
BOOLEAN
KdpScreenAcquire(VOID)
{
    if (!InbvIsBootDriverInstalled())
        return FALSE;

    /* Already ours: nothing was taken, so nothing has to be given back */
    if (InbvCheckDisplayOwnership())
        return FALSE;

    InbvAcquireDisplayOwnership();
    KdpScreenSetConsole(TRUE);

    return TRUE;
}

static
VOID
KdpScreenReplayTail(VOID)
{
    ULONG Length, Start, Lines = 0;

    Length = KdpCopyPrintBufferTail(KdpScreenReplay, sizeof(KdpScreenReplay));
    for (Start = Length; Start > 0; Start--)
    {
        if ((KdpScreenReplay[Start - 1] == '\n') && (Start != Length) && (++Lines >= KDP_SCREEN_REPLAY_LINES))
            break;
    }

    while ((Start < Length) && (KdpScreenReplay[Start] == ANSI_NULL))
        Start++;

    if (Start < Length)
        KdpScreenAddStop(KdpScreenReplay + Start, Length - Start);
}

/* The console that takes over from the early screen continues the log instead of starting blank */
static
VOID
KdpScreenReplayBoot(VOID)
{
    ULONG Length, Start = 0, End;

    Length = KdpCopyPrintBufferTail(KdpScreenBootText, KDP_SCREEN_BOOT_TEXT_SIZE);
    ASSERT(Length <= KDP_SCREEN_BOOT_TEXT_SIZE);

    while ((Start < Length) && (KdpScreenBootText[Start] == ANSI_NULL))
        Start++;

    if (Length == KDP_SCREEN_BOOT_TEXT_SIZE)
    {
        while ((Start < Length) && (KdpScreenBootText[Start] != '\n'))
            Start++;
        if (Start < Length)
            Start++;
    }

    KdpScreenBootText[Length] = ANSI_NULL;
    for (End = Start; (End < Length) && (KdpScreenBootText[End] != ANSI_NULL); End++)
        NOTHING;

    Start += KdpScreenFirstVisible(KdpScreenBootText + Start, End - Start);
    ASSERT(Start <= End);

    if (Start < End)
        InbvDisplayString(KdpScreenBootText + Start);
}

/*
 * The machine has stopped and something wants the screen to show why, whether
 * or not the screen was one of the places the output was going. The commands of
 * a breakpoint may let the machine go on by themselves, and a display driver
 * loses its picture each time, so the display is only taken once the debugger
 * waits for someone. Returns TRUE when it belongs to somebody, which is what
 * KdpScreenRelease() needs to know.
 */
BOOLEAN
KdpScreenEnterStop(
    _In_ BOOLEAN Requested)
{
    if (!Requested && !KdpDebugMode.Screen)
        return FALSE;

    KdpScreenStopped = TRUE;
    KdpScreenPending = InbvIsBootDriverInstalled() && !InbvCheckDisplayOwnership();

    if (!KdpScreenInitialised && InbvIsBootDriverInstalled())
    {
        KdpScreenJoin();
        KdpScreenJoinedForStop = TRUE;
    }

    if (KdpScreenPending)
        KdpScreenReplayTail();

    return KdpScreenPending;
}

/*
 * Gives the display back to whoever had it.
 */
VOID
KdpScreenRelease(
    _In_ BOOLEAN DisplayAcquired)
{
    BOOLEAN Taken = DisplayAcquired && !KdpScreenPending;

    KdpScreenHeld = FALSE;
    if (KdpScreenPending)
        KdpScreenStopLength = 0;
    KdpScreenPending = FALSE;
    KdpScreenFlushStop();
    KdpScreenStopped = FALSE;

    if (KdpScreenJoinedForStop)
    {
        if (!KdpScreenJoinedEarly)
            RemoveEntryList(&KdpProviderTable[KdScreen].Link);
        KdpScreenInitialised = FALSE;
        KdpScreenJoinedForStop = FALSE;
    }

    if (!Taken)
        return;

    InbvNotifyDisplayOwnershipChange(FALSE);
}

VOID
KdpScreenEnterBugCheck(
    _In_ BOOLEAN FollowPrints)
{
    if (!InbvIsBootDriverInstalled())
        return;

    KdpScreenPending = FALSE;
    KdpScreenStopped = TRUE;

    if (!KdpScreenInitialised ||
        (InbvGetDisplayState() != INBV_DISPLAY_STATE_OWNED))
    {
        InbvAcquireDisplayOwnership();
        KdpScreenSetConsole(TRUE);
    }
    else
    {
        KdpScreenSetConsole(FALSE);
    }

    KdpNetDisplayStatus();

    KdpScreenJoin();
    KdpScreenJoinedForStop = FALSE;

    if (FollowPrints)
        DbgSetDebugPrintCallback(KdpScreenPrintCallback, TRUE);
}

static
BOOLEAN
KdpScreenMachineStopped(VOID)
{
    return KdpScreenStopped || KdEnteredDebugger || KeBugCheckActive;
}

static
BOOLEAN
KdpScreenCanDraw(VOID)
{
    return KdpScreenInitialised && InbvIsBootDriverInstalled() && InbvCheckDisplayOwnership();
}

static
BOOLEAN
KdpScreenLockQueue(
    _Out_ PKIRQL OldIrql)
{
    KeRaiseIrql(HIGH_LEVEL, OldIrql);

    while (!KeTryToAcquireSpinLockAtDpcLevel(&KdpScreenQueueLock))
    {
        /* A stopped machine may have frozen the processor that holds it */
        if (KdpScreenMachineStopped())
        {
            KeLowerIrql(*OldIrql);
            return FALSE;
        }

        YieldProcessor();
    }

    return TRUE;
}

static
VOID
KdpScreenUnlockQueue(
    _In_ KIRQL OldIrql)
{
    KeReleaseSpinLockFromDpcLevel(&KdpScreenQueueLock);
    KeLowerIrql(OldIrql);
}

static
VOID
KdpScreenQueueText(
    _In_reads_bytes_(Length) PCCH String,
    _In_ ULONG Length)
{
    KIRQL OldIrql;

    if (!KdpScreenLockQueue(&OldIrql))
        return;

    /* A screen shows the end of the log, so the oldest text is what gives way */
    if (Length >= sizeof(KdpScreenQueue))
    {
        String += Length - sizeof(KdpScreenQueue);
        Length = sizeof(KdpScreenQueue);
        KdpScreenQueued = 0;
    }
    else if (KdpScreenQueued + Length > sizeof(KdpScreenQueue))
    {
        ULONG Drop = KdpScreenQueued + Length - sizeof(KdpScreenQueue);

        RtlMoveMemory(KdpScreenQueue, KdpScreenQueue + Drop, KdpScreenQueued - Drop);
        KdpScreenQueued -= Drop;
    }

    RtlCopyMemory(KdpScreenQueue + KdpScreenQueued, String, Length);
    KdpScreenQueued += Length;

    KdpScreenUnlockQueue(OldIrql);
}

static
ULONG
KdpScreenTakeQueued(
    _Out_writes_bytes_(KDP_SCREEN_TEXT_SIZE) PCHAR Text)
{
    KIRQL OldIrql;
    ULONG Length;

    if (!KdpScreenLockQueue(&OldIrql))
        return 0;

    Length = KdpScreenQueued;
    RtlCopyMemory(Text, KdpScreenQueue, Length);
    KdpScreenQueued = 0;

    KdpScreenUnlockQueue(OldIrql);
    return Length;
}

static
BOOLEAN
KdpScreenHasQueued(VOID)
{
    KIRQL OldIrql;
    BOOLEAN Queued;

    if (!KdpScreenLockQueue(&OldIrql))
        return FALSE;

    Queued = (KdpScreenQueued != 0);

    KdpScreenUnlockQueue(OldIrql);
    return Queued;
}

static
VOID
KdpScreenTrackChar(
    _In_ CHAR Char)
{
    ASSERT(KdpScreenColumns <= KDP_SCREEN_ROW_SIZE);

    if ((Char == '\n') || (Char == '\r'))
    {
        KdpScreenRowLength = 0;
        return;
    }

    if (KdpScreenColumns == 0)
        return;

    ASSERT(KdpScreenRowLength < KdpScreenColumns);

    KdpScreenRow[KdpScreenRowLength + 1] = Char;
    KdpScreenRowLength++;

    if (KdpScreenRowLength == KdpScreenColumns)
        KdpScreenRowLength = 0;
}

static
VOID
KdpScreenEraseChar(VOID)
{
    ASSERT(KdpScreenColumns <= KDP_SCREEN_ROW_SIZE);
    ASSERT(KdpScreenRow[0] == '\r');

    if ((KdpScreenColumns == 0) || (KdpScreenRowLength == 0))
        return;

    ASSERT(KdpScreenRowLength < KdpScreenColumns);

    KdpScreenRowLength--;

    if (KdpScreenRowLength == 0)
    {
        InbvDisplayString("\r \r");
        return;
    }

    KdpScreenRow[KdpScreenRowLength + 1] = ANSI_NULL;
    InbvDisplayString(KdpScreenRow);
}

/*
 * Draws what the providers printed. The boot video driver draws a backspace as
 * a glyph, so the row is drawn again without its last character instead.
 */
static
VOID
KdpScreenDisplay(
    _Inout_updates_z_(Length + 1) PCHAR Text,
    _In_ ULONG Length)
{
    ULONG Start;
    ULONG Index;
    ULONG End;

    ASSERT(Text != NULL);
    ASSERT(Text[Length] == ANSI_NULL);

    for (End = 0; (End < Length) && (Text[End] != ANSI_NULL); End++)
        NOTHING;

    Start = KdpScreenFirstVisible(Text, End);
    ASSERT(Start <= End);
    ASSERT((Start == 0) || (Text[Start - 1] == '\n'));

    /* What was skipped ends with a new line, which starts a new row */
    if (Start != 0)
        KdpScreenRowLength = 0;

    for (Index = Start; Index < End; Index++)
    {
        if (Text[Index] != '\b')
        {
            KdpScreenTrackChar(Text[Index]);
            continue;
        }

        Text[Index] = ANSI_NULL;
        if (Start < Index)
            InbvDisplayString(Text + Start);

        Start = Index + 1;
        KdpScreenEraseChar();
    }

    ASSERT(Text[Index] == ANSI_NULL);

    if (Start < Index)
        InbvDisplayString(Text + Start);
}

static
VOID
KdpScreenDrawQueued(VOID)
{
    LARGE_INTEGER Start, End, Frequency, DueTime;
    LONGLONG Remaining;
    BOOLEAN WasSet;
    ULONG Length;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(ReadNoFence(&KdpScreenDrawing) == 1);

    Start = KeQueryPerformanceCounter(NULL);
    WriteNoFence64(&KdpScreenFrameStart, Start.QuadPart);
    Length = KdpScreenTakeQueued(KdpScreenDpcText);
    ASSERT(Length <= KDP_SCREEN_TEXT_SIZE);

    /* The boot video driver only draws terminated strings */
    if ((Length != 0) && KdpScreenCanDraw())
    {
        KdpScreenDpcText[Length] = ANSI_NULL;
        KdpScreenDisplay(KdpScreenDpcText, Length);
    }

    End = KeQueryPerformanceCounter(&Frequency);
    ASSERT(Frequency.QuadPart >= KDP_SCREEN_RATE);
    ASSERT(End.QuadPart >= Start.QuadPart);

    Remaining = (Frequency.QuadPart / KDP_SCREEN_RATE) - (End.QuadPart - Start.QuadPart);
    DueTime.QuadPart = (Remaining > 0) ? -((Remaining * 10000000) / Frequency.QuadPart) - 1 : -1;
    ASSERT(DueTime.QuadPart < 0);
    WasSet = ExSetTimer(KdpScreenTimer, DueTime.QuadPart, 0, NULL);
    ASSERT(!WasSet);
}

static
VOID
NTAPI
KdpScreenDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    LARGE_INTEGER Now, Frequency;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (InterlockedCompareExchange(&KdpScreenDrawing, 1, 0) == 0)
    {
        KdpScreenDrawQueued();
        return;
    }

    /* The holder's timer draws this text, unless a frame is already due: cancelling the timer hands the screen over */
    Now = KeQueryPerformanceCounter(&Frequency);
    ASSERT(Frequency.QuadPart >= KDP_SCREEN_RATE);
    if (((Now.QuadPart - ReadNoFence64(&KdpScreenFrameStart)) >= (Frequency.QuadPart / KDP_SCREEN_RATE)) &&
        ExCancelTimer(KdpScreenTimer, NULL))
    {
        KdpScreenDrawQueued();
    }
}

static
VOID
NTAPI
KdpScreenTimerRoutine(
    _In_ PEX_TIMER Timer,
    _In_opt_ PVOID Context)
{
    LONG Previous;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(Timer == KdpScreenTimer);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(ReadNoFence(&KdpScreenDrawing) == 1);

    if (KdpScreenHasQueued())
    {
        KdpScreenDrawQueued();
        return;
    }

    Previous = InterlockedExchange(&KdpScreenDrawing, 0);
    ASSERT(Previous == 1);

    /* Text queued after the check above found its DPC still holding the screen */
    if (KdpScreenHasQueued() && (InterlockedCompareExchange(&KdpScreenDrawing, 1, 0) == 0))
        KdpScreenDrawQueued();
}

static
VOID
KdpScreenFlushStop(VOID)
{
    ULONG Length;

    if (KdpScreenStopLength == 0)
        return;

    Length = KdpScreenStopLength;
    KdpScreenStopText[Length] = ANSI_NULL;
    KdpScreenStopLength = 0;

    if (KdpScreenCanDraw())
        KdpScreenDisplay(KdpScreenStopText, Length);
}

static
VOID
KdpScreenStartStopText(VOID)
{
    /* What the running machine left for the DPC comes first */
    KdpScreenStopLength = KdpScreenTakeQueued(KdpScreenStopText);
    KdpScreenHeldSince = KeQueryPerformanceCounter(NULL);
}

static
VOID
KdpScreenAddStop(
    _In_reads_bytes_(Length) PCCH String,
    _In_ ULONG Length)
{
    LARGE_INTEGER Frequency;

    if (KdpScreenStopLength == 0)
        KdpScreenStartStopText();

    while (Length != 0)
    {
        ULONG Chunk = KDP_SCREEN_TEXT_SIZE - KdpScreenStopLength;

        if ((Chunk == 0) && KdpScreenPending)
        {
            /* The end of the text is what will be on the screen */
            KdpScreenStopLength = KDP_SCREEN_TEXT_SIZE / 2;
            RtlMoveMemory(KdpScreenStopText, KdpScreenStopText + KDP_SCREEN_TEXT_SIZE - KdpScreenStopLength, KdpScreenStopLength);
            continue;
        }

        if (Chunk == 0)
        {
            KdpScreenFlushStop();
            KdpScreenStartStopText();
            continue;
        }

        if (Chunk > Length)
            Chunk = Length;

        RtlCopyMemory(KdpScreenStopText + KdpScreenStopLength, String, Chunk);
        KdpScreenStopLength += Chunk;
        String += Chunk;
        Length -= Chunk;
    }

    if (KdpScreenPending)
        return;

    if (!KdpScreenHeld)
    {
        KdpScreenFlushStop();
        return;
    }

    /* A long command still shows how far it has got */
    if ((KeQueryPerformanceCounter(&Frequency).QuadPart - KdpScreenHeldSince.QuadPart) * 1000 >=
        Frequency.QuadPart * KDP_SCREEN_HOLD_MS)
    {
        KdpScreenFlushStop();
    }
}

/*
 * One string on the screen. A stopped machine draws it here, since nothing
 * else will run to do it; a running one leaves it to the DPC.
 */
static
VOID
NTAPI
KdpScreenPrint(
    _In_ PCCH String,
    _In_ ULONG Length)
{
    PKDP_EARLY_SCREEN_ROUTINE EarlyScreen = KdpEarlyScreenRoutine;

    if ((Length != 0) && !KdpScreenInitialised && (EarlyScreen != NULL))
    {
        EarlyScreen(String, Length);
        return;
    }

    if ((!KdpScreenPending && !KdpScreenCanDraw()) || (Length == 0))
        return;

    if (KdpScreenMachineStopped() || !ReadAcquire(&KdpScreenDpcReady))
    {
        KdpScreenAddStop(String, Length);
        return;
    }

    KdpScreenQueueText(String, Length);
    KeInsertQueueDpc(&KdpScreenDpc, NULL, NULL);
}

/*
 * The debugger holds what it prints while a command runs, so a listing is
 * drawn in one go instead of one repaint per line. Letting go draws it, and is
 * what the debugger does before it waits for a key.
 */
VOID
KdpScreenHoldOutput(
    _In_ BOOLEAN Hold)
{
    KdpScreenHeld = Hold;

    if (Hold)
        return;

    if (KdpScreenPending)
    {
        KdpScreenPending = FALSE;
        KdpScreenAcquire();
    }

    KdpScreenFlushStop();
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
KdpScreenInit(
    _In_ PKDP_PROVIDER Provider,
    _In_ ULONG BootPhase)
{
    if (KdpDebugMode.Screen == 0 || (BootPhase == 1 && !InbvIsBootDriverInstalled()))
    {
        if (BootPhase == 1)
            KdpEarlyScreenRoutine = NULL;
        return STATUS_PORT_DISCONNECTED;
    }

    switch (BootPhase)
    {
        /* Until the boot video driver is there, only the early screen console can draw */
        case 0:
            ASSERT(!KdpScreenInitialised);
            ASSERT(!KdpScreenJoinedEarly);
            Provider->Print = KdpScreenPrint;

            KdpScreenJoinedEarly = (KdpEarlyScreenRoutine != NULL);
            if (KdpScreenJoinedEarly)
                InsertTailList(&KdProviders, &Provider->Link);
            break;

        case 1:
            KdpEarlyScreenRoutine = NULL;

            KeInitializeSpinLock(&KdpScreenQueueLock);
            KeInitializeDpc(&KdpScreenDpc, KdpScreenDpcRoutine, NULL);
            KdpScreenTimer = ExAllocateTimer(KdpScreenTimerRoutine, NULL, EX_TIMER_HIGH_RESOLUTION);
            if (KdpScreenTimer != NULL)
                WriteRelease(&KdpScreenDpcReady, TRUE);

            if (!KdpScreenAcquire())
                KdpScreenSetConsole(TRUE);
            KdpScreenReplayBoot();
            KdpScreenInitialised = TRUE;

            if (!KdpScreenJoinedEarly)
                InsertTailList(&KdProviders, &Provider->Link);
            break;
    }

    return STATUS_SUCCESS;
}

/* EOF */
