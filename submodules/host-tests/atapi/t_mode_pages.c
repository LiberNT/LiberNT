/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The mode pages that the ATA port driver builds for a disk
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>

#define FILLER 0xA5

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR Local[ATA_LOCAL_BUFFER_SIZE], Data[ATA_LOCAL_BUFFER_SIZE];

/* The lengths of SPC-5 and SBC-4 */
static const struct { UCHAR Code, SubCode; USHORT Bytes; } Pages[] =
{
    { MODE_PAGE_CONTROL, 0, 12 },
    { MODE_PAGE_CONTROL, 1, 32 },
    { MODE_PAGE_ERROR_RECOVERY, 0, 12 },
    { MODE_PAGE_CACHING, 0, 20 },
    { MODE_PAGE_FAULT_REPORTING, 0, 12 },
};

static ULONG ModeSense(BOOLEAN Six, UCHAR Code, UCHAR SubCode, BOOLEAN NoDescriptor, ULONG Length, PUCHAR SrbStatus)
{
    ATA_DEVICE_REQUEST Request = { 0 };
    SCSI_REQUEST_BLOCK Srb = { 0 };
    PCDB Cdb = (PCDB)Srb.Cdb;
    IRP Irp = { 0 };
    MDL Mdl = { 0 };

    memset(Data, FILLER, sizeof(Data));
    Cdb->AsByte[0] = Six ? SCSIOP_MODE_SENSE : SCSIOP_MODE_SENSE10;
    Cdb->MODE_SENSE.Dbd = NoDescriptor;
    Cdb->MODE_SENSE.PageCode = Code;
    Cdb->MODE_SENSE.SubPageCode = SubCode;
    Srb.DataBuffer = Data;
    Srb.DataTransferLength = Length;
    Mdl.StartVa = PAGE_ALIGN(Data);
    Mdl.ByteOffset = BYTE_OFFSET(Data);
    Mdl.ByteCount = Length;
    Mdl.MappedSystemVa = Data;
    Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Irp.MdlAddress = &Mdl;
    Request.Srb = &Srb;
    Request.Irp = &Irp;
    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;
    HOST_CHECK(AtaReqCompleteModeSense(&Request) == COMPLETE_IRP);
    *SrbStatus = Request.SrbStatus;
    return Request.DataTransferLength;
}

/* The bytes of the page behind the header and the block descriptor, or NULL */
static PUCHAR CheckPage(ULONG Index, BOOLEAN Six, BOOLEAN NoDescriptor)
{
    ULONG Front = (Six ? 4 : 8) + (NoDescriptor ? 0 : 8), Total = Front + Pages[Index].Bytes, Header, Size, Bytes;
    PUCHAR Page = Data + Front;
    UCHAR SrbStatus;

    Bytes = ModeSense(Six, Pages[Index].Code, Pages[Index].SubCode, NoDescriptor, sizeof(Data), &SrbStatus);
    HOST_CHECK_MSG(Bytes == Total, "page %02x/%u, six %u: %lu bytes, not %lu", Pages[Index].Code, Pages[Index].SubCode, Six, (unsigned long)Bytes, (unsigned long)Total);
    HOST_CHECK(SrbStatus == SRB_STATUS_DATA_OVERRUN);
    HOST_CHECK(Data[Bytes] == FILLER);
    Size = Six ? Data[0] + 1 : ((Data[0] << 8) | Data[1]) + 2;
    HOST_CHECK_MSG(Size == Total, "page %02x/%u, six %u: the header says %lu bytes, not %lu", Pages[Index].Code, Pages[Index].SubCode, Six, (unsigned long)Size, (unsigned long)Total);
    HOST_CHECK((Six ? Data[3] : (Data[6] << 8) | Data[7]) == (NoDescriptor ? 0 : 8));
    HOST_CHECK(NoDescriptor || (Data[Front - 3] == 0 && Data[Front - 2] == 2 && Data[Front - 1] == 0));
    HOST_CHECK((Page[0] & 0x3F) == Pages[Index].Code);
    HOST_CHECK(!!(Page[0] & 0x40) == !!Pages[Index].SubCode);
    HOST_CHECK_MSG(!Pages[Index].SubCode || Page[1] == Pages[Index].SubCode, "page %02x/%u: subpage %u", Pages[Index].Code, Pages[Index].SubCode, Page[1]);
    Header = Pages[Index].SubCode ? 4 : 2;
    Size = Pages[Index].SubCode ? (Page[2] << 8) | Page[3] : Page[1];
    HOST_CHECK_MSG(Size == Pages[Index].Bytes - Header, "page %02x/%u: length %lu, not %lu", Pages[Index].Code, Pages[Index].SubCode,
                   (unsigned long)Size, (unsigned long)Pages[Index].Bytes - Header);
    return Page;
}

/* A reply with more than one page: the pages behind each other, each one found with the length of the one in front of it */
static void CheckList(UCHAR Code, UCHAR SubCode, BOOLEAN Six, ULONG Total)
{
    ULONG Index, Offset = Six ? 4 : 8, Bytes, SubPage;
    UCHAR SrbStatus;

    Bytes = ModeSense(Six, Code, SubCode, TRUE, sizeof(Data), &SrbStatus);
    HOST_CHECK_MSG(Bytes == Offset + Total, "pages %02x/%02x, six %u: %lu bytes", Code, SubCode, Six, (unsigned long)Bytes);
    HOST_CHECK((Six ? Data[0] + 1 : ((Data[0] << 8) | Data[1]) + 2) == Bytes);
    for (Index = 0; Index < ARRAYSIZE(Pages) && Offset + 4 <= Bytes; Index++)
    {
        if ((Code != MODE_SENSE_RETURN_ALL && Code != Pages[Index].Code) || (SubCode != 0xFF && SubCode != Pages[Index].SubCode))
            continue;
        SubPage = Data[Offset] & 0x40 ? Data[Offset + 1] : 0;
        HOST_CHECK_MSG((Data[Offset] & 0x3F) == Pages[Index].Code && SubPage == Pages[Index].SubCode, "pages %02x/%02x, six %u: at %lu is %02x/%lu, not %02x/%u",
                       Code, SubCode, Six, (unsigned long)Offset, Data[Offset] & 0x3F, (unsigned long)SubPage, Pages[Index].Code, Pages[Index].SubCode);
        Offset += Data[Offset] & 0x40 ? ((Data[Offset + 2] << 8) | Data[Offset + 3]) + 4 : Data[Offset + 1] + 2;
    }
    HOST_CHECK(Offset == Bytes);
}

int main(void)
{
    ULONG Index, Length, Cache, Bytes;
    UCHAR Whole[128], SrbStatus;
    PUCHAR Page;

    Extension.Device.LocalBuffer = Local;
    Extension.Device.SectorSize = 512;
    Extension.IdentifyDeviceData.CommandSetSupport.WordValid = 1;
    Extension.IdentifyDeviceData.CommandSetSupport.WriteCache = 1;
    Extension.IdentifyDeviceData.CommandSetSupport.LookAhead = 1;

    for (Index = 0; Index < 4 * ARRAYSIZE(Pages); Index++)
        CheckPage(Index / 4, Index & 1, !!(Index & 2));

    /* Bit 2 of byte 2: the write cache is on. Bit 5 of byte 12: reading ahead is off (SAT-6) */
    for (Cache = 0; Cache < 4; Cache++)
    {
        Extension.IdentifyDeviceData.CommandSetActive.WriteCache = Cache & 1;
        Extension.IdentifyDeviceData.CommandSetActive.LookAhead = Cache >> 1;
        Page = CheckPage(3, TRUE, FALSE);
        HOST_CHECK_MSG(Page[2] == (Cache & 1 ? 0x04 : 0), "write cache %lu: byte 2 is %02x", (unsigned long)Cache & 1, Page[2]);
        HOST_CHECK_MSG(Page[12] == (Cache >> 1 ? 0 : 0x20), "reading ahead %lu: byte 12 is %02x", (unsigned long)Cache >> 1, Page[12]);
    }

    /* A short buffer gets the start of the same data, and the header still says how much there is */
    Bytes = ModeSense(TRUE, MODE_PAGE_CACHING, 0, FALSE, sizeof(Data), &SrbStatus);
    HOST_CHECK(Bytes == 32);
    memcpy(Whole, Data, sizeof(Whole));
    for (Length = 1; Length <= 32; Length++)
    {
        HOST_CHECK(ModeSense(TRUE, MODE_PAGE_CACHING, 0, FALSE, Length, &SrbStatus) == Length);
        HOST_CHECK_MSG(SrbStatus == SRB_STATUS_SUCCESS, "%lu bytes: SRB status %02x", (unsigned long)Length, SrbStatus);
        HOST_CHECK(!memcmp(Data, Whole, Length) && Data[Length] == FILLER);
    }

    /* Subpage FFh asks for the subpages too, subpage 0 does not (SPC-5) */
    for (Index = 0; Index < 2; Index++)
    {
        CheckList(MODE_SENSE_RETURN_ALL, 0xFF, Index, 88);
        CheckList(MODE_SENSE_RETURN_ALL, 0, Index, 56);
        CheckList(MODE_PAGE_CONTROL, 0xFF, Index, 44);
    }

    return HOST_CHECK_DONE();
}
