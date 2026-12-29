/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Valid bit and the four Information bytes of fixed sense data for the LBA the ATA port driver reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "scsi_sense.h"

static UCHAR SenseBuffer[32];

static VOID
InitFixedSense(_In_ PSCSI_REQUEST_BLOCK Srb, _In_ ULONG Length)
{
    SCSI_SENSE_CODE SenseCode;

    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    Srb->SenseInfoBuffer = SenseBuffer;
    Srb->SenseInfoBufferLength = Length;
    SenseCode.SrbStatus = SRB_STATUS_ERROR;
    SenseCode.SenseKey = SCSI_SENSE_MEDIUM_ERROR;
    SenseCode.AdditionalSenseCode = SCSI_ADSENSE_UNRECOVERED_ERROR;
    SenseCode.AdditionalSenseCodeQualifier = 0;
    AtaReqSetFixedSenseData(Srb, SenseCode);
}

static BOOLEAN
SenseValid(VOID)
{
    return ((PSENSE_DATA)SenseBuffer)->Valid;
}

static ULONG
SenseInformation(VOID)
{
    PSENSE_DATA Sense = (PSENSE_DATA)SenseBuffer;

    return ((ULONG)Sense->Information[0] << 24) |
           ((ULONG)Sense->Information[1] << 16) |
           ((ULONG)Sense->Information[2] << 8) |
           ((ULONG)Sense->Information[3] << 0);
}

int main(void)
{
    SCSI_REQUEST_BLOCK Srb;
    ULONG64 Lba;
    ULONG Index;

    /* An initializer without an address leaves the Information field invalid */
    InitFixedSense(&Srb, sizeof(SenseBuffer));
    HOST_CHECK_MSG(!SenseValid(), "a fixed sense buffer without an address has the Valid bit set");

    /* An LBA above 32 bits does not fit the four Information bytes and must not be marked valid */
    InitFixedSense(&Srb, sizeof(SenseBuffer));
    AtaReqSetLbaInformation(&Srb, 0x100000005ULL);
    HOST_CHECK_MSG(!SenseValid(), "LBA 0x100000005 is marked valid");
    HOST_CHECK_MSG(SenseInformation() == 0, "the Information bytes of LBA 0x100000005 are %#lx, not zero", (unsigned long)SenseInformation());

    /* An LBA that fits is stored big-endian and marked valid */
    InitFixedSense(&Srb, sizeof(SenseBuffer));
    AtaReqSetLbaInformation(&Srb, 5);
    HOST_CHECK_MSG(SenseValid(), "LBA 5 is not marked valid");
    HOST_CHECK_MSG(SenseInformation() == 5, "the Information bytes of LBA 5 are %#lx, not 5", (unsigned long)SenseInformation());

    InitFixedSense(&Srb, sizeof(SenseBuffer));
    AtaReqSetLbaInformation(&Srb, 0);
    HOST_CHECK(SenseValid());
    HOST_CHECK(SenseInformation() == 0);

    InitFixedSense(&Srb, sizeof(SenseBuffer));
    AtaReqSetLbaInformation(&Srb, 0xFFFFFFFFULL);
    HOST_CHECK_MSG(SenseValid(), "LBA 0xFFFFFFFF is not marked valid");
    HOST_CHECK_MSG(SenseInformation() == 0xFFFFFFFFUL, "the Information bytes of LBA 0xFFFFFFFF are %#lx",
                   (unsigned long)SenseInformation());

    /* One past the 32-bit limit */
    InitFixedSense(&Srb, sizeof(SenseBuffer));
    AtaReqSetLbaInformation(&Srb, 0x100000000ULL);
    HOST_CHECK_MSG(!SenseValid(), "LBA 0x100000000 is marked valid");
    HOST_CHECK(SenseInformation() == 0);

    /* A later LBA that does not fit clears the Valid bit of an earlier one */
    InitFixedSense(&Srb, sizeof(SenseBuffer));
    AtaReqSetLbaInformation(&Srb, 5);
    HOST_CHECK(SenseValid());
    AtaReqSetLbaInformation(&Srb, 0x100000005ULL);
    HOST_CHECK_MSG(!SenseValid(), "LBA 0x100000005 after LBA 5 keeps the Valid bit set");

    /* A sense buffer without room for the Information field is not marked valid */
    InitFixedSense(&Srb, FIELD_OFFSET(SENSE_DATA, Information));
    AtaReqSetLbaInformation(&Srb, 5);
    HOST_CHECK_MSG(!SenseValid(), "a sense buffer without an Information field is marked valid");

    /* A sense buffer without the address field: the initializer leaves it invalid and the setter does nothing */
    InitFixedSense(&Srb, FIELD_OFFSET(SENSE_DATA, Information) + sizeof(((PSENSE_DATA)0)->Information) - 1);
    AtaReqSetLbaInformation(&Srb, 5);
    HOST_CHECK_MSG(!SenseValid(), "a sense buffer one byte short of the Information field is marked valid");

    /* No sense buffer: both calls return without touching anything */
    RtlZeroMemory(&Srb, sizeof(Srb));
    AtaReqSetLbaInformation(&Srb, 0x100000005ULL);

    /* Every 32-bit LBA around the boundary */
    for (Index = 0; Index < 8; Index++)
    {
        static const ULONG64 Lbas[] = { 0xFFFFFFF8ULL, 0xFFFFFFF9ULL, 0xFFFFFFFAULL, 0xFFFFFFFBULL,
                                        0xFFFFFFFCULL, 0xFFFFFFFDULL, 0xFFFFFFFEULL, 0xFFFFFFFFULL };
        static const ULONG64 Above[] = { 0x100000000ULL, 0x100000001ULL, 0x100000002ULL, 0x100000003ULL,
                                         0x100000004ULL, 0x100000005ULL, 0x100000006ULL, 0xFFFFFFFFFFFFFFFFULL };

        Lba = Lbas[Index];
        InitFixedSense(&Srb, sizeof(SenseBuffer));
        AtaReqSetLbaInformation(&Srb, Lba);
        HOST_CHECK(SenseValid() && SenseInformation() == (ULONG)Lba);

        Lba = Above[Index];
        InitFixedSense(&Srb, sizeof(SenseBuffer));
        AtaReqSetLbaInformation(&Srb, Lba);
        HOST_CHECK(!SenseValid());
    }

    return HOST_CHECK_DONE();
}
