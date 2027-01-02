/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The OS loader takes the frame buffer boot video on UEFI even when the firmware left no screen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "bootloader/winload/main.c"

#undef printf
int printf(const char *, ...);

BOOLEAN FwDebugEnabled, FwDebugScreen;
PCM_FRAMEBUF_DEVICE_DATA FrameBufferData;

VOID FwPrepareNetworkAdapters(VOID) { }
VOID FwDebugPrint(PCSTR Text) { }
VOID FwPrint(PCWSTR Format, ...) { }
VOID AppendBootTimeOptions(PSTR Options, SIZE_T Size, PBM_STARTUP Startup) { }
PCWSTR FwGetLoadOptions(PULONG Chars) { *Chars = 0; return NULL; }
PVOID BcdReadStoreFile(PVOID Device, PCWSTR Path, PULONG Size) { return NULL; }
BOOLEAN BcdOpenStore(PVOID Base, ULONG Size) { return FALSE; }
ULONG BmEnumerateEntries(PBM_ENTRY Entries, ULONG Max, PULONG Default) { *Default = 0; return 0; }
BOOLEAN OslNarrow(PSTR Narrow, ULONG Size, PCWSTR Wide) { return FALSE; }
BOOLEAN OslGetParameters(PBM_ENTRY Entry, POSL_PARAMETERS Parameters) { return FALSE; }
BOOLEAN DkOpenBcdDevice(PBCD_DEVICE Device, PDK_DEVICE Result) { return FALSE; }

static int Checks, Failures;

static void Check(BOOLEAN Uefi, BOOLEAN Screen, BOOLEAN Expected, const char *What)
{
    static CM_FRAMEBUF_DEVICE_DATA Data;
    LOADER_PARAMETER_BLOCK LoaderBlock;

    RtlZeroMemory(&LoaderBlock, sizeof(LoaderBlock));
    LoaderBlock.FirmwareInformation.FirmwareTypeEfi = Uefi;
    FrameBufferData = Screen ? &Data : NULL;
    Checks++;
    if (OslUsesFrameBufferVideo(&LoaderBlock) != Expected)
    {
        Failures++;
        printf("FAIL: %s\n", What);
    }
}

int main(void)
{
    Check(TRUE, TRUE, TRUE, "UEFI with a firmware screen takes the frame buffer boot video");
    Check(TRUE, FALSE, TRUE, "UEFI without a firmware screen still takes the frame buffer boot video");
    Check(FALSE, TRUE, TRUE, "BIOS with a VESA frame buffer takes the frame buffer boot video");
    Check(FALSE, FALSE, FALSE, "BIOS without a frame buffer keeps the VGA boot video");
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
