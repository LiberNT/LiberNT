/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The OS loader gives the network adapters their address on every start, not only when it uses the network
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/winload/main.c"

#undef printf
int printf(const char *, ...);

static int Prepared, Opened, PreparedBeforeDisk;
static BM_ENTRY Selected;
static const WCHAR *StartOptions;

BOOLEAN FwDebugEnabled = TRUE, FwDebugScreen;

VOID FwPrepareNetworkAdapters(VOID) { Prepared++; }
VOID FwDebugPrint(PCSTR Text) { }
VOID FwPrint(PCWSTR Format, ...) { }
VOID AppendBootTimeOptions(PSTR Options, SIZE_T Size, PBM_STARTUP Startup) { }
PCWSTR FwGetLoadOptions(PULONG Chars) { *Chars = 0; return NULL; }
PVOID BcdReadStoreFile(PVOID Device, PCWSTR Path, PULONG Size) { *Size = 1; return &Selected; }
BOOLEAN BcdOpenStore(PVOID Base, ULONG Size) { return TRUE; }
ULONG BmEnumerateEntries(PBM_ENTRY Entries, ULONG Max, PULONG Default) { *Default = 0; return 1; }

BOOLEAN OslNarrow(PSTR Narrow, ULONG Size, PCWSTR Wide)
{
    while (Size-- && (*Narrow++ = (CHAR)*Wide++))
        ;
    return TRUE;
}

BOOLEAN OslGetParameters(PBM_ENTRY Entry, POSL_PARAMETERS Parameters)
{
    ULONG i;

    RtlZeroMemory(Parameters, sizeof(*Parameters));
    Parameters->SystemRoot[0] = '\\';
    for (i = 0; StartOptions[i]; i++)
        Parameters->LoadOptions[i] = StartOptions[i];
    return TRUE;
}

BOOLEAN DkOpenBcdDevice(PBCD_DEVICE Device, PDK_DEVICE Result)
{
    Opened++;
    PreparedBeforeDisk = Prepared;
    return FALSE;
}

int main(void)
{
    static const WCHAR *const Options[] = { L"", L"KDWATCHDOG=0", L"NODEBUG" };
    int Failures = 0;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Options); i++)
    {
        Prepared = Opened = PreparedBeforeDisk = 0;
        StartOptions = Options[i];
        OslMain();
        if (Opened != 1 || Prepared != 1 || PreparedBeforeDisk != 1)
        {
            Failures++;
            printf("start %u: disk opened %d times, adapters prepared %d times\n", (unsigned)i, Opened, Prepared);
        }
    }
    printf("%u starts, %d failures\n", (unsigned)RTL_NUMBER_OF(Options), Failures);
    return Failures != 0;
}
