# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Pin vc4kmt's capability checks for V3D 4.2 adapters
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
parser.add_argument("--mesa", action="store_true")
args = parser.parse_args()
source = (args.root / "sdk/lib/vc4kmt/vc4kmt.c").read_text()
required = re.search(r"#define VC4KMT_REQUIRED_CAPS \\\n(?:.*\\\n)*.*\n", source).group(0)
validate = source[source.index("static NTSTATUS\nVc4KmtValidateInfo("):
                  source.index("\n}\n", source.index("static NTSTATUS\nVc4KmtValidateInfo(")) + 3]
gpuva = source[source.index("NTSTATUS\nvc4kmt_primary_gpuva("):]
gate = gpuva[gpuva.index("    if (Device == NULL || GpuVaOut == NULL"):gpuva.index("    Vc4KmtClosePrimary(Device);")]
tfu = source[source.index("NTSTATUS\nvc4kmt_submit_tfu_resources("):source.index("NTSTATUS\nvc4kmt_submit_tfu(")]
shared_gate = ""
if args.mesa:
    mesa = (args.root / "submodules/mesa/src/gallium/winsys/v3d/d3dkmt/v3d_d3dkmt_winsys.c").read_text()
    shared = mesa[mesa.index("v3d_d3dkmt_create_shared_texture("):]
    shared_gate = shared[shared.index("   if (global_share)"):shared.index("   memset(&data, 0, sizeof(data));")]

fixture = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
typedef uint32_t ULONG, UINT, DWORD, D3DKMT_HANDLE;
typedef uint64_t ULONGLONG, UINT64;
typedef uintptr_t ULONG_PTR;
typedef int32_t NTSTATUS, LONG;
typedef int BOOL;
typedef void VOID, *HANDLE;
typedef struct { int32_t left, top, right, bottom; } RECT;
#define _WINDEF_
#define C_ASSERT(e) _Static_assert((e), #e)
#define FIELD_OFFSET offsetof
#include <libernt/rpi5vc4_umd.h>
#include <libernt/v3d_dma.h>
#define _In_
#define _In_opt_
#define _Out_
#define _In_reads_opt_(n)
#define MAXUINT UINT32_MAX
#define STATUS_SUCCESS 0
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory memcpy
#define VC4KMT_DMA_PACKET_MAGIC RPI5VC4_DMA_PACKET_MAGIC
#define VC4KMT_DMA_OP_TFU_JOB RPI5VC4_DMA_OP_TFU_JOB
typedef RPI5VC4_DMA_PACKET VC4KMT_DMA_PACKET;
typedef struct { D3DKMT_HANDLE hAllocation; ULONG Flags; } VC4KMT_RESOURCE;
typedef struct { D3DKMT_HANDLE hSyncObject; UINT64 Value; volatile const UINT64 *CpuValue; } VC4KMT_FENCE;
typedef struct { ULONG Regs[12]; } VC4KMT_TFU_SUBMIT;
typedef struct {
    RPI5VC4_ESCAPE_INFO Info;
    BOOL Fake;
    ULONG PrimaryGpuVa;
    UINT PrimaryWidth, PrimaryHeight, PrimaryPitch;
} VC4KMT_DEVICE;
static unsigned submits;
static VC4KMT_DMA_PACKET submitted;
static NTSTATUS Vc4KmtSubmitPacket(VC4KMT_DEVICE *Device, const VC4KMT_DMA_PACKET *Packet,
                                   const VC4KMT_RESOURCE *Resources, UINT ResourceCount, VC4KMT_FENCE *FenceOut)
{
    (void)Device; (void)Resources; (void)ResourceCount; (void)FenceOut;
    submitted = *Packet;
    ++submits;
    return STATUS_SUCCESS;
}
""" + required + validate + r"""
static NTSTATUS PrimaryGate(VC4KMT_DEVICE *Device, UINT Width, UINT Height, UINT Pitch, ULONG *GpuVaOut)
{
""" + gate + r"""
    return STATUS_PENDING;
}
""" + tfu

fixture += r"""
#ifdef TEST_MESA_SHARED
enum { PIPE_TEXTURE_2D = 2, PIPE_FORMAT_B8G8R8A8_UNORM = 1, PIPE_FORMAT_B8G8R8X8_UNORM = 2 };
enum { PIPE_BIND_LINEAR = 1, PIPE_BIND_SCANOUT = 2, PIPE_BIND_CURSOR = 4 };
struct pipe_screen { int fd; };
struct pipe_resource {
    unsigned target, format, last_level, array_size, depth0, nr_samples, width0, height0, bind;
};
static struct { uint32_t caps; } mesa_info;
static struct v3d_d3dkmt_device { const typeof(mesa_info) *info; } mesa_device = {&mesa_info};
#define v3d_screen(screen) (screen)
static struct v3d_d3dkmt_device *v3d_d3dkmt_device_lookup(int fd) {
    return fd == 7 ? &mesa_device : NULL;
}
static struct pipe_resource accepted_resource;
static unsigned shared_creates;
static struct pipe_resource *SharedTextureGate(struct pipe_screen *screen,
    const struct pipe_resource *templ, bool scanout, uint32_t *global_share) {
    struct v3d_d3dkmt_device *device;
""" + shared_gate + r"""
    ++shared_creates;
    return &accepted_resource;
}
#endif
"""

cases = r"""
static RPI5VC4_ESCAPE_INFO Info(ULONG Version, ULONG Caps)
{
    RPI5VC4_ESCAPE_INFO Info = {0};
    Info.Magic = RPI5VC4_ESCAPE_MAGIC;
    Info.AbiVersion = RPI5VC4_ESCAPE_INFO_ABI_VERSION;
    Info.V3dVersion = Version;
    Info.V3dReady = 1;
    Info.Caps = Caps;
    Info.SlabSize = 1u << 20;
    Info.AllocationAlignment = 4096;
    Info.NodeCount = RPI5VC4_NODE_TFU + 1;
    return Info;
}

int main(void)
{
    const ULONG full = VC4KMT_REQUIRED_CAPS | RPI5VC4_CAP_CL_SUBMIT;
    RPI5VC4_ESCAPE_INFO info;

#ifdef TEST_MESA_SHARED
    {
        struct pipe_screen screen = {7};
        struct pipe_resource resource = {
            .target = PIPE_TEXTURE_2D, .format = PIPE_FORMAT_B8G8R8A8_UNORM,
            .array_size = 1, .depth0 = 1, .width0 = 640, .height0 = 480
        };
        uint32_t share = 17;
        mesa_info.caps = RPI5VC4_CAP_CL_SUBMIT;
        assert(!SharedTextureGate(&screen, &resource, true, &share));
        assert(!share && !shared_creates);
        assert(SharedTextureGate(&screen, &resource, false, &share) == &accepted_resource);
        assert(shared_creates == 1);
        mesa_info.caps |= RPI5VC4_CAP_LINEAR_SCANOUT;
        assert(SharedTextureGate(&screen, &resource, true, &share) == &accepted_resource);
        assert(shared_creates == 2);
    }
#endif

    info = Info(71, full);
    assert(Vc4KmtValidateInfo(&info) == STATUS_SUCCESS);
    info = Info(71, full & ~RPI5VC4_CAP_ALLOCATION_RELOCATION);
    assert(Vc4KmtValidateInfo(&info) == STATUS_NOT_SUPPORTED);
    info = Info(42, full & ~RPI5VC4_CAP_ALLOCATION_RELOCATION);
    assert(Vc4KmtValidateInfo(&info) == STATUS_SUCCESS);
    info = Info(42, full & ~(RPI5VC4_CAP_ALLOCATION_RELOCATION | RPI5VC4_CAP_MONITORED_FENCE));
    assert(Vc4KmtValidateInfo(&info) == STATUS_NOT_SUPPORTED);

    {
        const ULONG present = RPI5VC4_CAP_GPUVA_MAP | RPI5VC4_CAP_WIN32_PRESENT | RPI5VC4_CAP_LINEAR_SCANOUT;
        VC4KMT_DEVICE device = {0};
        ULONG va = 7;
        device.Info.Caps = present;
        assert(PrimaryGate(&device, 64, 32, 256, &va) == STATUS_PENDING && va == 0);
        device.Info.Caps = (present & ~RPI5VC4_CAP_GPUVA_MAP) | RPI5VC4_CAP_TFU_SUBMIT;
        assert(PrimaryGate(&device, 64, 32, 256, &va) == STATUS_NOT_SUPPORTED);
        device.Info.Caps = present;
        device.Fake = 1;
        assert(PrimaryGate(&device, 64, 32, 256, &va) == STATUS_NOT_SUPPORTED);
        device.Fake = 0;
        assert(PrimaryGate(&device, 64, 32, 255, &va) == STATUS_INVALID_PARAMETER);
    }

    {
        VC4KMT_DEVICE device = {0};
        VC4KMT_TFU_SUBMIT submit = {0};
        VC4KMT_FENCE fence;
        for (UINT index = 0; index < 12; ++index) submit.Regs[index] = 0x100 + index;
        device.Info = Info(42, full | RPI5VC4_CAP_TFU_SUBMIT);
        submits = 0;
        assert(vc4kmt_submit_tfu_resources(&device, &submit, NULL, 0, &fence) == STATUS_NOT_SUPPORTED && !submits);
        submit.Regs[5] = 0;
        assert(vc4kmt_submit_tfu_resources(&device, &submit, NULL, 0, &fence) == STATUS_SUCCESS && submits == 1);
        assert(submitted.Magic == RPI5VC4_DMA_PACKET_MAGIC && submitted.Op == RPI5VC4_DMA_OP_TFU_JOB &&
               submitted.Length == sizeof(submitted) && submitted.TfuJob.Regs[11] == 0x10b && !submitted.TfuJob.Regs[5]);
        submit.Regs[5] = 1;
        device.Info.V3dVersion = 71;
        assert(vc4kmt_submit_tfu_resources(&device, &submit, NULL, 0, &fence) == STATUS_SUCCESS && submits == 2);
        device.Info.Caps &= ~RPI5VC4_CAP_TFU_SUBMIT;
        assert(vc4kmt_submit_tfu_resources(&device, &submit, NULL, 0, &fence) == STATUS_NOT_SUPPORTED && submits == 2);
    }
    return 0;
}
"""
if args.mesa:
    fixture = "#define TEST_MESA_SHARED\n" + fixture

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "vc4kmt-caps-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
                    "-Wno-missing-field-initializers", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g",
                    "-I", str(args.root / "sdk/include"), "-x", "c", "-", "-o", str(exe)],
                   input=fixture + cases, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("v3d42 vc4kmt caps: pass")
