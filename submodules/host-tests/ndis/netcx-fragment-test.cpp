/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check RX fragment validation and MDL return ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

struct MDL
{
    void *Next;
};
struct Wrapper
{
    MDL Mdl;
    int OsOwnedReferenceCount;
};
#define IsSubrangeValid(...) valid
#define IoBuildPartialMdl(...)                                                                     \
    do                                                                                             \
    {                                                                                              \
        assert(nxMemoryMdl);                                                                       \
        calls++;                                                                                   \
    } while (0)
#define NT_ASSERT assert
int main()
{
    for (int i = 0; i < 16; i++)
    {
        bool present = i & 1, valid = i & 2, verifying = i & 4, initial = i & 8;
        bool isFragmentValid = initial;
        struct
        {
            bool DriverIsVerifying;
        } m_adapterProperties{verifying};
        Wrapper w{};
        w.OsOwnedReferenceCount = 3;
        Wrapper *nxMemoryMdl = present ? &w : nullptr;
        struct
        {
            MDL Mdl;
            struct
            {
                int RxBufferReturnContext;
            } MdlContext;
            Wrapper *NetMemoryMdl;
        } ex{}, *mdlEx = &ex;
        struct
        {
            int Handle;
        } rc{9}, *ReturnContext = &rc;
        auto Mdl = &ex.Mdl;
        int calls = 0;
#include "receive.inc"
        assert(isFragmentValid == (initial && present && (valid || verifying)));
        assert(calls == isFragmentValid && ex.MdlContext.RxBufferReturnContext == 9);
        assert(w.OsOwnedReferenceCount == 3 + present);
        struct
        {
            int Handle;
        } result{}, *netMemoryReturnContextOut = &result;
#include "return.inc"
        assert(result.Handle == 9);
        assert(w.OsOwnedReferenceCount == 3);
    }
}
