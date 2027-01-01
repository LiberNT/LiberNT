/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Verify non-alpha tray icons receive opaque alpha from their mask and existing alpha is preserved
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include "base/shell/explorer/trayiconalpha.h"
#include <hostcheck.h>

int main(void)
{
    ULONG NonAlphaColor[4] = { 0, 0x000071E0, 0x00FFFFFF, 0 };
    ULONG NonAlphaMask[4]  = { 0x00FFFFFF, 0x00000000, 0x00000000, 0x00FFFFFF };
    ULONG XorColor[2] = { 0x000071E0, 0x00FFFFFF };
    ULONG XorMask[2] = { 0, 0x00FFFFFF };

    HOST_CHECK_MSG(!TrayIconBufferHasAlpha(NonAlphaColor, 4), "non-alpha buffer should report no alpha");
    HOST_CHECK_MSG(TrayIconApplyMaskToAlpha(NonAlphaColor, NonAlphaMask, 4), "plain mask must be representable as alpha");
    HOST_CHECK_MSG(NonAlphaColor[0] == 0x00000000, "masked-out border pixel must become transparent 0x00000000");
    HOST_CHECK_MSG(NonAlphaColor[1] == 0xFF0071E0, "opaque blue pixel must receive 0xFF alpha");
    HOST_CHECK_MSG(NonAlphaColor[2] == 0xFFFFFFFF, "opaque white text pixel must receive 0xFF alpha");
    HOST_CHECK_MSG(NonAlphaColor[3] == 0x00000000, "masked-out corner pixel must become transparent 0x00000000");

    ULONG AlphaColor[2] = { 0x80123456, 0x00000000 };
    ULONG AlphaMask[2]  = { 0x00000000, 0x00000000 };

    HOST_CHECK_MSG(TrayIconBufferHasAlpha(AlphaColor, 2), "alpha buffer should report alpha");
    HOST_CHECK_MSG(TrayIconApplyMaskToAlpha(AlphaColor, AlphaMask, 2), "existing alpha must be accepted");
    HOST_CHECK_MSG(AlphaColor[0] == 0x80123456, "semi-transparent alpha pixel must be preserved");
    HOST_CHECK_MSG(AlphaColor[1] == 0x00000000, "transparent pixel in alpha icon must stay transparent");

    HOST_CHECK_MSG(!TrayIconApplyMaskToAlpha(XorColor, XorMask, 2), "inversion must use the original icon");
    HOST_CHECK_MSG(XorColor[0] == 0x000071E0, "an icon with XOR pixels must keep its full mask");
    HOST_CHECK_MSG(XorColor[1] == 0x00FFFFFF, "inverting pixel must keep its XOR color");

    return HOST_CHECK_DONE();
}
