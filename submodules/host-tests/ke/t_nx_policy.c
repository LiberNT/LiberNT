/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The data execution prevention policy and feature bits each NOEXECUTE boot option selects on x86
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/ke/nxpolicy.c"
#include <hostrt.h>

static void Check(PCSTR Options, UCHAR Policy, ULONG Bits)
{
    ULONG Got = 0xFFFFFFFF;
    UCHAR Result = KiNxPolicyFromLoadOptions(Options, &Got);
    HOST_CHECK_MSG(Result == Policy && Got == Bits, "\"%s\": policy %u bits %#x, expected policy %u bits %#x",
                   Options ? Options : "(null)", Result, Got, Policy, Bits);
}

int main(void)
{
    Check(NULL, NX_SUPPORT_POLICY_OPTIN, 0);
    Check("", NX_SUPPORT_POLICY_OPTIN, 0);
    Check("DEBUG SOS", NX_SUPPORT_POLICY_OPTIN, 0);
    Check("NOEXECUTE=ALWAYSON", NX_SUPPORT_POLICY_ALWAYSON, KF_NX_ENABLED);
    Check("NOEXECUTE=OPTOUT", NX_SUPPORT_POLICY_OPTOUT, KF_NX_ENABLED);
    Check("NOEXECUTE=OPTIN", NX_SUPPORT_POLICY_OPTIN, KF_NX_ENABLED);
    Check("NOEXECUTE", NX_SUPPORT_POLICY_OPTIN, KF_NX_ENABLED);
    Check("NOEXECUTE=ALWAYSOFF", NX_SUPPORT_POLICY_ALWAYSOFF, KF_NX_DISABLED);
    Check("DEBUG NOEXECUTE=ALWAYSOFF SOS", NX_SUPPORT_POLICY_ALWAYSOFF, KF_NX_DISABLED);
    Check("EXECUTE", NX_SUPPORT_POLICY_ALWAYSOFF, KF_NX_DISABLED);
    return HOST_CHECK_DONE();
}
