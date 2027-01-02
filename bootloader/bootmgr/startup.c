/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Startup settings chosen from the boot menu
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>
#include <gui.h>

#define BM_PROFILE_DEBUGGING          1
#ifdef REMOTE_ASSISTANCE
#define BM_PROFILE_REMOTE_DEBUGGING   2
#endif
#define BM_PROFILE_ISOLATED_DEBUGGING 3

static PCSTR BmStartupNames[] =
{
    "Safe mode",
    "Safe mode with networking",
    "Debugging",
    "Debugging (isolated)",
#ifdef REMOTE_ASSISTANCE
    "Remote assistance"
#endif
};

static PCSTR BmStartupDescriptions[] =
{
    "Starts LiberNT with only the drivers it needs to reach the desktop. Use it when LiberNT "
    "stops starting after a driver was installed, then remove or disable that driver.",
    "Like Safe mode, with the network drivers and services as well.",
    "Starts LiberNT with the kernel debugger. The log shows on the screen and goes to a log file, "
    "the serial port and the network cable without encryption. A debugger at the other end can "
    "read it and break in. LiberNT maintainers have one.",
    "Like Debugging but LiberNT only opens the disk it starts from. Other disks stay offline and "
    "read-only even if you plug them in later. Nothing on them can be read or changed. When "
    "LiberNT runs from memory it opens no disk at all.",
#ifdef REMOTE_ASSISTANCE
    "Lets a LiberNT maintainer connect to this computer to help you. The debugger joins the "
    "network and opens an encrypted session. The key to join it shows on the screen. Anyone "
    "with the key controls this PC. Give it only to a maintainer."
#endif
};

static const ULONG BmStartupProfiles[] =
{
    BM_PROFILE_SAFE_MODE,
    BM_PROFILE_SAFE_MODE_NETWORK,
    BM_PROFILE_DEBUGGING,
    BM_PROFILE_ISOLATED_DEBUGGING,
#ifdef REMOTE_ASSISTANCE
    BM_PROFILE_REMOTE_DEBUGGING
#endif
};

C_ASSERT(RTL_NUMBER_OF(BmStartupNames) == RTL_NUMBER_OF(BmStartupProfiles));
C_ASSERT(RTL_NUMBER_OF(BmStartupDescriptions) == RTL_NUMBER_OF(BmStartupProfiles));

PCSTR
BmStartupName(
    _In_ ULONG Profile)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(BmStartupProfiles); i++)
    {
        if (BmStartupProfiles[i] == Profile)
            return BmStartupNames[i];
    }

    return NULL;
}

BOOLEAN
BmEditBootOptions(
    _In_ BOOLEAN Graphical,
    _Inout_ PBM_ENTRY Entry,
    _Out_writes_z_(BM_LOAD_OPTIONS_CHARS) PWSTR EditedOptions)
{
    OSL_PARAMETERS Parameters;
    CHAR Text[BM_LOAD_OPTIONS_CHARS];
    CHAR Prompt[BM_DESCRIPTION_CHARS + 80];

    if (Entry->FirmwareDevice)
        return FALSE;

    if (!OslGetParameters(Entry, &Parameters) ||
        !OslNarrow(Text, RTL_NUMBER_OF(Text), Parameters.LoadOptions))
    {
        if (Graphical)
            UiMessageBox("The load options for this entry could not be read.");
        else
        {
            FwPrint(L"The load options for this entry could not be read. Press any key to return.\r\n");
            if (FwReadKey() == KEY_EXTENDED)
                FwReadKey();
        }
        return FALSE;
    }

    if (Graphical)
    {
        RtlStringCbPrintfA(Prompt, sizeof(Prompt), "Edit boot options for %ls\nEnter starts this boot. Esc cancels.",
                           Entry->Description);
        if (!GuiEditText(Prompt, Text, RTL_NUMBER_OF(Text)))
            return FALSE;
    }
    else if (!BmUiEditOptions(Entry->Description, Text, RTL_NUMBER_OF(Text)))
    {
        return FALSE;
    }

    if (!NT_SUCCESS(RtlStringCchPrintfW(EditedOptions, BM_LOAD_OPTIONS_CHARS, L"%hs", Text)))
        return FALSE;

    Entry->EditedOptions = EditedOptions;
    return TRUE;
}

BOOLEAN
BmChooseStartupSettings(
    _In_ BOOLEAN Graphical,
    _In_reads_(ToolCount) PCSTR* ToolNames,
    _In_ ULONG ToolCount,
    _Out_ PBM_STARTUP Startup,
    _Out_ PULONG Tool)
{
    PCSTR Names[RTL_NUMBER_OF(BmStartupProfiles) + BM_MAX_TOOLS + 1];
    PCSTR Descriptions[RTL_NUMBER_OF(BmStartupProfiles) + BM_MAX_TOOLS + 1] = { NULL };
    ULONG Choice = 0, Count = 0, i;

    RtlZeroMemory(Startup, sizeof(*Startup));
    *Tool = MAXULONG;

    for (i = 0; i < RTL_NUMBER_OF(BmStartupProfiles); i++)
    {
        Descriptions[Count] = BmStartupDescriptions[i];
        Names[Count++] = BmStartupNames[i];
    }

    for (i = 0; i < ToolCount && i < BM_MAX_TOOLS; i++)
        Names[Count++] = ToolNames[i];

    Names[Count] = "Back";

    if (Graphical)
    {
        GUI_MENU Menu = {0};

        Menu.Title = "Startup options";
        Menu.Names = Names;
        Menu.Descriptions = Descriptions;
        Menu.Count = Count + 1;
        Menu.TimeOut = -1;
        Menu.CanLeave = TRUE;
        if (!GuiRunMenu(&Menu))
            return FALSE;
        Choice = Menu.Selected;
    }
    else if (!BmUiStartupSettings(Names, Descriptions, Count, &Choice))
    {
        return FALSE;
    }

    if (Choice < RTL_NUMBER_OF(BmStartupProfiles))
    {
        Startup->Profile = BmStartupProfiles[Choice];
        return TRUE;
    }

    if (Choice >= Count)
        return FALSE;

    *Tool = Choice - RTL_NUMBER_OF(BmStartupProfiles);
    return TRUE;
}
