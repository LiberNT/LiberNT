/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IOCTL_INTERNAL_GRAPHICSPOWER_REGISTER request validation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include "sharedpower_core.h"

static DXGK_SHAREDPOWER_REGISTER_REQUEST
ValidRequest(ULONG Version, ULONG InputLength)
{
    DXGK_SHAREDPOWER_REGISTER_REQUEST Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.InputLength = InputLength;
    Request.InputPresent = TRUE;
    Request.Version = Version;
    Request.PrivateHandlePresent = TRUE;
    Request.RemovalCallbackPresent = TRUE;
    Request.OutputLength = DXGK_SHAREDPOWER_OUTPUT_SIZE;
    Request.OutputPresent = TRUE;
    return Request;
}

static VOID TestEveryRevisionAtItsOwnSize(VOID)
{
    DXGK_SHAREDPOWER_REGISTER_REQUEST Request;

    Request = ValidRequest(0x1000, DXGK_SHAREDPOWER_INPUT_SIZE_1_0);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_SUCCESS);
    Request = ValidRequest(0x1001, DXGK_SHAREDPOWER_INPUT_SIZE_1_1);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_SUCCESS);
    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_SUCCESS);

    Request = ValidRequest(0x1000, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_1);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
    Request = ValidRequest(0x1001, DXGK_SHAREDPOWER_INPUT_SIZE_1_0);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
}

static VOID TestUnknownRevision(VOID)
{
    DXGK_SHAREDPOWER_REGISTER_REQUEST Request;

    Request = ValidRequest(0x1003, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_NOINTERFACE);
    Request = ValidRequest(0x0FFF, DXGK_SHAREDPOWER_INPUT_SIZE_1_0);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_NOINTERFACE);
}

static VOID TestShortOrMissingInput(VOID)
{
    DXGK_SHAREDPOWER_REGISTER_REQUEST Request;

    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_0 - 1);
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    Request.InputPresent = FALSE;
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
}

static VOID TestRequiredFields(VOID)
{
    DXGK_SHAREDPOWER_REGISTER_REQUEST Request;

    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    Request.PrivateHandlePresent = FALSE;
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_INVALID_PARAMETER);
    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    Request.RemovalCallbackPresent = FALSE;
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_INVALID_PARAMETER);
}

static VOID TestOutputBuffer(VOID)
{
    DXGK_SHAREDPOWER_REGISTER_REQUEST Request;

    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    Request.OutputLength = DXGK_SHAREDPOWER_OUTPUT_SIZE - 1;
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    Request.OutputLength = DXGK_SHAREDPOWER_OUTPUT_SIZE + 1;
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
    Request = ValidRequest(0x1002, DXGK_SHAREDPOWER_INPUT_SIZE_1_2);
    Request.OutputPresent = FALSE;
    ok_eq_hex(DxgkSharedPowerValidateRegister(&Request), STATUS_BUFFER_TOO_SMALL);
}

static VOID TestLayoutSizes(VOID)
{
    ok_eq_size(DXGK_SHAREDPOWER_INPUT_SIZE_1_0, sizeof(PVOID) == 8 ? 0x20 : 0x10);
    ok_eq_size(DXGK_SHAREDPOWER_INPUT_SIZE_1_1, sizeof(PVOID) == 8 ? 0x28 : 0x14);
    ok_eq_size(DXGK_SHAREDPOWER_INPUT_SIZE_1_2, sizeof(PVOID) == 8 ? 0x30 : 0x18);
    ok_eq_size(DXGK_SHAREDPOWER_OUTPUT_SIZE, sizeof(PVOID) == 8 ? 0x20 : 0x10);
}

START_TEST(DxgkSharedPower)
{
    TestLayoutSizes();
    TestEveryRevisionAtItsOwnSize();
    TestUnknownRevision();
    TestShortOrMissingInput();
    TestRequiredFields();
    TestOutputBuffer();
}
