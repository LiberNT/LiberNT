/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An OHCI endpoint halted in a split transfer resumes at the first descriptor after the whole transfer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbohci/usbohci.c"
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

static OHCI_HCD_TD Tds[5];
static USBPORT_TRANSFER_PARAMETERS Urb[2];
static OHCI_TRANSFER Transfers[4];

static PVOID NTAPI MapAddress(ULONG Address, PVOID Extension, PVOID Endpoint)
{
    return &Tds[Address / 0x100 - 1];
}

static VOID NTAPI CompleteTransfer(PVOID Extension, PVOID Endpoint, PVOID Transfer, USBD_STATUS Status, ULONG Length)
{
}

static int Scenario(int Parts, int Others)
{
    static OHCI_EXTENSION Extension;
    static OHCI_HCD_ED ED;
    static OHCI_ENDPOINT Endpoint;
    int i, Count = Parts + Others;
    POHCI_HCD_TD Resume = &Tds[Parts];

    RegPacket.UsbPortGetMappedVirtualAddress = MapAddress;
    RegPacket.UsbPortCompleteTransfer = CompleteTransfer;
    Endpoint.HcdED = &ED;
    for (i = 0; i <= Count; i++)
    {
        Tds[i].PhysicalAddress = 0x100 * (i + 1);
        Tds[i].NextTDVa = i < Count ? &Tds[i + 1] : NULL;
        Tds[i].HwTD.gTD.Control.ConditionCode = OHCI_TD_CONDITION_NOT_ACCESSED;
        Tds[i].OhciTransfer = i < Count ? &Transfers[i] : NULL;
    }
    for (i = 0; i < Count; i++)
    {
        Transfers[i].Flags = OHCI_TRANSFER_FLAGS_SHORT_TRANSFER_OK;
        Transfers[i].TransferParameters = &Urb[i < Parts ? 0 : 1];
        Transfers[i].NextTD = &Tds[i + 1];
        Transfers[i].OhciEndpoint = &Endpoint;
        Transfers[i].PendingTDs = 1;
    }
    Urb[0].IsTransferSplited = TRUE;
    Urb[0].TransferCounter = 7;
    Urb[1].TransferCounter = 8;
    Tds[0].HwTD.gTD.Control.ConditionCode = OHCI_TD_CONDITION_DATA_UNDERRUN;
    ED.HwED.HeadPointer = Tds[1].PhysicalAddress | OHCI_ED_HEAD_POINTER_HALT;
    ED.Flags = OHCI_HCD_ED_FLAG_RESET_ON_HALT;
    Endpoint.HcdHeadP = &Tds[0];
    InitializeListHead(&Endpoint.TDList);
    OHCI_PollAsyncEndpoint(&Extension, &Endpoint);
    if ((ED.HwED.HeadPointer & OHCI_ED_HEAD_POINTER_MASK) != Resume->PhysicalAddress || Endpoint.HcdHeadP != Resume)
        return 2;
    for (i = 1; i < Parts; i++)
    {
        if (!(Tds[i].Flags & OHCI_HCD_TD_FLAG_DONE))
            return 3;
    }
    if (Resume->Flags & OHCI_HCD_TD_FLAG_DONE)
        return 4;
    return 0;
}

static VOID Check(const char *Name, int Parts, int Others)
{
    pid_t Child = fork();
    int Status, Code;

    if (!Child)
        _exit(Scenario(Parts, Others));
    waitpid(Child, &Status, 0);
    Code = WIFEXITED(Status) ? WEXITSTATUS(Status) : -1;
    HOST_CHECK_MSG(Code != -1, "%s: the poll crashed", Name);
    HOST_CHECK_MSG(Code != 2, "%s: the endpoint does not resume at the first descriptor after the split transfer", Name);
    HOST_CHECK_MSG(Code != 3, "%s: a later part of the split transfer was not retired", Name);
    HOST_CHECK_MSG(Code != 4, "%s: the descriptor of the next request was retired with the split transfer", Name);
}

int main(void)
{
    Check("short packet in the last part queued", 1, 0);
    Check("short packet in the first of two parts, nothing after them", 2, 0);
    Check("short packet in the first of two parts, another request after them", 2, 1);
    return HOST_CHECK_DONE();
}
