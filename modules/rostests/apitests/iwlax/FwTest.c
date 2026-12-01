/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Unit tests for iwlax ucode TLV parsing and capability/version helpers
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "IwlaxTest.h"
#include "../../../../drivers/network/dd/iwlax/fw.c"

static
ULONG
AppendTlv(
    _Out_writes_bytes_(2048) PUCHAR Base,
    _In_ ULONG Offset,
    _In_ ULONG Type,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    PIWL_UCODE_TLV Tlv = (PIWL_UCODE_TLV)(Base + Offset);

    Tlv->Type = Type;
    Tlv->Length = Length;
    if (Length != 0)
        RtlCopyMemory(Tlv + 1, Data, Length);
    return Offset + sizeof(*Tlv) + ALIGN_UP_BY(Length, sizeof(ULONG));
}

START_TEST(Fw)
{
    static IWL_ADAPTER Adapter;
    UCHAR Image[1024];
    PIWL_UCODE_HEADER Hdr = (PIWL_UCODE_HEADER)Image;
    ULONG Offset;
    ULONG SecData[2] = { 0x2000, 0xCAFEBABE };
    ULONG Paging = IWL_PAGING_BLOCK_SIZE * 2;
    ULONG FwVer[3] = { 77, 0x3CDA2A2C, 0 };
    IWL_UCODE_API Capa = { 1, 1UL << 5 };
    IWL_UCODE_API Api = { 0, 1UL << 12 };
    IWL_FW_CMD_VERSION CmdVer = { IWL_MAC_PM_POWER_TABLE, IWL_LONG_GROUP, 1, 0 };

    TestResetHarness(&Adapter);
    RtlZeroMemory(Image, sizeof(Image));
    Hdr->Magic = IWL_UCODE_MAGIC;
    Hdr->Version = 77;
    Hdr->Build = 1;
    Offset = sizeof(*Hdr);

    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_SEC_RT, SecData, sizeof(SecData));
    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_PAGING, &Paging, sizeof(Paging));
    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_FW_VERSION, FwVer, sizeof(FwVer));
    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_ENABLED_CAPABILITIES, &Capa, sizeof(Capa));
    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_API_CHANGES_SET, &Api, sizeof(Api));
    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_CMD_VERSIONS, &CmdVer, sizeof(CmdVer));

    Adapter.Firmware.File = Image;
    Adapter.Firmware.FileLength = Offset;
    ok_ntstatus(IwlParseFirmware(&Adapter.Firmware), STATUS_SUCCESS);
    ok_int((int)Adapter.Firmware.SectionCount, 1);
    ok_int((int)Adapter.Firmware.PagingSize, (int)Paging);
    ok_int((int)Adapter.Firmware.FwVersion[0], 77);
    ok_int(IwlFirmwareCommandVersion(&Adapter, IWL_LONG_GROUP, IWL_MAC_PM_POWER_TABLE, FALSE, 9), 1);
    ok_int(IwlFirmwareCommandVersion(&Adapter, IWL_LEGACY_GROUP, 0xFE, FALSE, 7), 7);
    ok(IwlFirmwareHasCapability(&Adapter, 37) == TRUE, "Expected capability bit 37\n");
    ok(IwlFirmwareHasApi(&Adapter, 12) == TRUE, "Expected API bit 12\n");

    Paging = 123;
    RtlZeroMemory(&Adapter.Firmware, sizeof(Adapter.Firmware));
    Offset = sizeof(*Hdr);
    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_SEC_RT, SecData, sizeof(SecData));
    Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_PAGING, &Paging, sizeof(Paging));
    Adapter.Firmware.File = Image;
    Adapter.Firmware.FileLength = Offset;
    ok_ntstatus(IwlParseFirmware(&Adapter.Firmware), STATUS_INVALID_IMAGE_FORMAT);

    {
        IWL_FW_CMD_VERSION CmdVer2 = { IWL_SCAN_REQ_UMAC, IWL_LONG_GROUP, 15, 0 };
        UCHAR OddByte = 0x55;
        PCWSTR Name;

        RtlZeroMemory(&Adapter.Firmware, sizeof(Adapter.Firmware));
        Offset = sizeof(*Hdr);
        Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_SEC_RT, SecData, sizeof(SecData));
        Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_CMD_VERSIONS, &CmdVer, sizeof(CmdVer));
        Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_CMD_VERSIONS, &CmdVer2, sizeof(CmdVer2));
        Adapter.Firmware.File = Image;
        Adapter.Firmware.FileLength = Offset;
        ok_ntstatus(IwlParseFirmware(&Adapter.Firmware), STATUS_SUCCESS);
        ok_int((int)Adapter.Firmware.CmdVersionCount, 2);
        ok_int(IwlFirmwareCommandVersion(&Adapter, IWL_LONG_GROUP, IWL_MAC_PM_POWER_TABLE, FALSE, 0), 1);
        ok_int(IwlFirmwareCommandVersion(&Adapter, IWL_LONG_GROUP, IWL_SCAN_REQ_UMAC, FALSE, 0), 15);

        RtlZeroMemory(&Adapter.Firmware, sizeof(Adapter.Firmware));
        Adapter.Firmware.File = Image;
        Adapter.Firmware.FileLength = Offset + 3;
        ok_ntstatus(IwlParseFirmware(&Adapter.Firmware), STATUS_INVALID_IMAGE_FORMAT);

        RtlZeroMemory(&Adapter.Firmware, sizeof(Adapter.Firmware));
        Offset = sizeof(*Hdr);
        Offset = AppendTlv(Image, Offset, IWL_UCODE_TLV_SEC_RT, SecData, sizeof(SecData));
        AppendTlv(Image, Offset, 999, &OddByte, 1);
        Adapter.Firmware.File = Image;
        Adapter.Firmware.FileLength = Offset + sizeof(IWL_UCODE_TLV) + 1;
        ok_ntstatus(IwlParseFirmware(&Adapter.Firmware), STATUS_INVALID_IMAGE_FORMAT);

        Adapter.HwRev = (IWL_CFG_MAC_TYPE_QU << 4) | 1;
        Adapter.HwRfId = CSR_HW_RF_ID_TYPE_HR << 12;
        Name = IwlFirmwareName(&Adapter);
        ok(Name != NULL && wcscmp(Name, L"iwlwifi-Qu-b0-hr-b0-77.ucode") == 0, "Wrong B0 firmware name\n");

        Adapter.HwRev = (IWL_CFG_MAC_TYPE_QU << 4) | 2;
        Name = IwlFirmwareName(&Adapter);
        ok(Name != NULL && wcscmp(Name, L"iwlwifi-Qu-c0-hr-b0-77.ucode") == 0, "Wrong C0 firmware name\n");

        Adapter.HwRev = (IWL_CFG_MAC_TYPE_QU << 4) | 3;
        ok(IwlFirmwareName(&Adapter) == NULL, "Unsupported step should return NULL\n");
    }
}
