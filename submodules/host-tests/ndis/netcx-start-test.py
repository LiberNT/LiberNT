# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise the production NetAdapterCx RX capability verifier
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "drivers/network/netadaptercx/netcx/adapter/verifier.cpp").read_text()
match = re.search(
    r"^void\nVerifier_VerifyNetAdapterRxCapabilities\(.*?^\}", source, re.M | re.S,
)
if match is None:
    raise ValueError("Cannot locate RX capability verifier")
fixture = r"""
#include <cassert>
#include <cstdint>
#define _In_
#define NETCX_KMDF 1
#define WDF_NO_HANDLE nullptr
using ULONG_PTR = uintptr_t;
struct NX_PRIVATE_GLOBALS {};
enum Allocation { NetRxFragmentBufferAllocationModeSystem,
    NetRxFragmentBufferAllocationModeDriver, NetRxFragmentBufferAllocationModeDriverV2 };
enum Attachment { NetRxFragmentBufferAttachmentModeSystem,
    NetRxFragmentBufferAttachmentModeDriver };
enum NET_MEMORY_MAPPING_REQUIREMENT { NetMemoryMappingRequirementNone,
    NetMemoryMappingRequirementDmaMapped };
struct Operations { void (*GetDmaAdapterInfo)(); };
struct Adapter { Operations *DmaOperations; };
using PDMA_ADAPTER = Adapter *;
struct Dma { Adapter *DmaEnabler; };
struct NET_ADAPTER_RX_CAPABILITIES {
    Allocation AllocationMode;
    Attachment AttachmentMode;
    union {
        void (*EvtAdapterReturnRxBuffer)();
        void *MemoryCollection;
        struct {
            NET_MEMORY_MAPPING_REQUIREMENT MappingRequirement;
            uintptr_t FragmentBufferAlignment;
            Dma *DmaCapabilities;
        };
    };
};
enum { VerifierAction_BugcheckAlways, FailureCode_InvalidAdapterRxCapabilities,
       WdfDmaDirectionReadFromDevice };
static unsigned queries;
static void Callback() {}
static void Verifier_ReportViolation(const NX_PRIVATE_GLOBALS *, int, int,
                                     ULONG_PTR, int) { assert(false); }
static Adapter *WdfDmaEnablerWdmGetDmaAdapter(Adapter *adapter, int)
{ ++queries; return adapter; }
static void Verifier_VerifyNetAdapterRxCapabilitiesNonDmaFields(
    const NX_PRIVATE_GLOBALS *, const NET_ADAPTER_RX_CAPABILITIES *) {}
"""
checks = r"""
int main()
{
    NET_ADAPTER_RX_CAPABILITIES rx{};
    rx.AllocationMode = NetRxFragmentBufferAllocationModeDriver;
    rx.AttachmentMode = NetRxFragmentBufferAttachmentModeDriver;
    rx.EvtAdapterReturnRxBuffer = Callback;
    Verifier_VerifyNetAdapterRxCapabilities(nullptr, &rx);
    rx.AllocationMode = NetRxFragmentBufferAllocationModeDriverV2;
    rx.MemoryCollection = &queries;
    Verifier_VerifyNetAdapterRxCapabilities(nullptr, &rx);
    rx = {};
    rx.AllocationMode = NetRxFragmentBufferAllocationModeSystem;
    rx.MappingRequirement = NetMemoryMappingRequirementNone;
    Verifier_VerifyNetAdapterRxCapabilities(nullptr, &rx);
    assert(queries == 0);
    Operations operations{Callback};
    Adapter adapter{&operations};
    Dma dma{&adapter};
    rx.MappingRequirement = NetMemoryMappingRequirementDmaMapped;
    rx.DmaCapabilities = &dma;
    Verifier_VerifyNetAdapterRxCapabilities(nullptr, &rx);
    assert(queries == 1);
}
"""
with tempfile.TemporaryDirectory() as temporary:
    path = Path(temporary)
    test = path / "test.cpp"
    test.write_text(fixture + match.group() + checks)
    binary = path / "test"
    subprocess.run(
        [args.cc, "-x", "c++", "-std=gnu++17", "-fsanitize=undefined,enum",
         "-fno-sanitize-recover=all", str(test), "-lstdc++", "-o", str(binary)],
        check=True,
    )
    subprocess.run([str(binary)], check=True)
print("NetAdapterCx driver-owned and system-owned RX capability checks passed")
