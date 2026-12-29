<!--
PROJECT:     LiberNT boot loader
LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
PURPOSE:     Build and verify the LoongArch64 firmware handoff
COPYRIGHT:   Copyright 2026 LiberNT
-->

# LoongArch64 kernel bring-up

The LoongArch64 target boots a GPT disk in QEMU with a single LA464 CPU.
The boot manager, winload, HAL and kernel run an early boot path. A native
PE test runs in user mode and returns to the kernel. NVS maps the actual
Session Manager image and checks its sections. The kernel then idles.

The default image tests a limited set of native services. It maps
`smss.exe` without resolving all imports or starting a desktop session.
The experimental `LA64_REGULAR_BUILD` configuration selects the common
executive and module tree. It requires separate image assembly. Neither
SMP nor a full desktop boot is covered by `check_boot`.

Install [RosBE](../../../README.md) and set `LLVM_ROOT` to an external
LiberNT LLVM installation with LoongArch64 Windows COFF support. The
tested toolchain is a locally modified LLVM 23.1.8 build. The compiler
changes are outside this repository. A stock LoongArch ELF toolchain
cannot build these targets. Use matching Clang, LLD, lld-link,
llvm-readobj, llvm-dlltool, llvm-rc, llvm-link and opt binaries.

```sh
./configure.sh -a loongarch64 -DREACTOS_CLANG_LLVM_MINGW_ROOT="$LLVM_ROOT"
CCACHE_DISABLE=1 ninja -C output-Clang-loongarch64-debug liberntimg host_tests
CCACHE_DISABLE=1 ninja -C output-Clang-loongarch64-debug check_executive check_boot
```

`check_executive` links the common kernel and HAL against imports generated
from the bootvid and kdcom specifications. It checks the link only.
`check_boot` boots the smaller test kernel in `LiberNT.img`.

The build also needs Python 3, mtools and a native 64-bit Clang with
AddressSanitizer and UndefinedBehaviorSanitizer. The host tests exercise
registry hive handling, simulated EFI services, NVS memory planning, page
tables, access permissions, boot allocation, stack growth, scalar frame
unwinding and time conversion. The NVS machine model exercises the actual
LoongArch64 descriptor, process root and PTE encoding. It models memory
access on the host. The QEMU tests exercise the refill instructions.
For a separate sanitizer run of the NVS suites, use

```sh
host=output-Clang-loongarch64-debug/host-tests
CCACHE_DISABLE=1 ninja -C "$host" mm_loongarch64_asan
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir "$host" -R '^mm_loongarch64_asan[.]' --output-on-failure
```

The build also checks the syntax of all LoongArch64 C translation units with
release flags and debug assertions disabled. The disk checks compare all seven PE images,
the SYSTEM hive and the three language files with the build inputs. They
also verify the native kernel, HAL and Session Manager import tables.

The `smss` target uses the shared Session Manager sources, native startup,
SM client and version resource. WIDL generates 64-bit SDK headers. RPC
stub generation still needs a verified LoongArch64 calling convention.
The linker uses the import library from the full NTDLL specification.
The disk checker compares those imports with the boot DLL exports and
reports the remaining gap. The boot DLL supplies 64 of the 115 names in the current image.
Several exports implement only the cases exercised below. The native
test and `smss.exe` link the same [startup object](../../../sdk/lib/nt/entry_point.c).
The test executes that object, its own `_main` and the real
`SmpCreateSecurityDescriptors(TRUE)` from [sminit.c](../../../base/system/smss/sminit.c).
It checks heap ownership on descriptor creation and on duplicate, replaced
and cleared registry values, including allocation failure. The single-threaded
[configuration test](tests/smconfig.c) supplies a private environment with
`SystemRoot=C:\LiberNT`. It runs both passes of `SmpConfigureEnvironment`,
checks the expanded path, runs `SmpConfigureSubSystems` and checks the
required, optional and kernel subsystem lists. It also checks the automatic
crash dump policy without a recorded last crash time. The same test runs the
real `SmpParseCommandLine` from [smutil.c](../../../base/system/smss/smutil.c)
against files on the boot volume. It covers a program found on PATH, an
absolute path, keyword flags, a missing program, an empty command and an
allocation failure. Each case checks the full path, directory, arguments,
flags and the Session Manager heap block count. `RtlDosSearchPath_U` reaches
the boot volume through `NtQueryAttributesFile`.

The [boot registry services](tests/hive.c) open, query, enumerate and close
read-only keys in Winload's flat SYSTEM hive. The test owns a small handle
table for these keys. Access checks, writes and general object handles
still need the executive. The native image can fault in its import table
one page at a time, including when it spans several pages.
The kernel maps the complete Session Manager image with unbound imports.
Its `_main` needs process and thread information services, priority control,
the object manager, registry, file I/O and ALPC, among other services.

The `check_native_objects` target builds the common NTDLL loader sources,
the RTL heap, function table lookup and Session Manager for LoongArch64. It checks the machine
type and selected function definitions and verifies the exception handler
relocations in the loader, heap and Session Manager. These objects test
code generation. The boot DLL contains a subset of the native APIs.
The runtime check covers same-frame C exception handling in both images.

The freestanding intrinsic header follows Clang's hosted guard for
`setjmp.h`. The loader can use interlocked operations and bit scans while
the hosted jump-buffer ABI is unresolved. The host checks inspect the
optimized LLVM IR for both Windows target modes. They verify the order of
acquire and release fences, volatile accesses and register barriers.
The scalar [unsigned shift](https://learn.microsoft.com/en-us/cpp/intrinsics/ull-rshift)
uses the documented 64-bit count mask.

The [Microsoft PE specification](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format#machine-types)
and [UEFI image types](https://uefi.org/specs/UEFI/2.11/02_Overview.html)
assign LoongArch64 machine ID `0x6264`. The loader uses the 16-byte stack
alignment in the [EDK II processor binding](https://github.com/tianocore/edk2/blob/master/MdePkg/Include/LoongArch64/ProcessorBind.h).

`check_boot` needs the LoongArch64-capable host monitor in
`~/reactos-scripts/vm_monitor.py` or `ROS_VM_MONITOR`, and
`qemu-system-loongarch64` on PATH. Set `ROS_QEMU_LOONGARCH64_FIRMWARE` to
the directory containing `edk2-loongarch64-code.fd` and
`edk2-loongarch64-vars.fd` if they are outside QEMU's `share/qemu`.
The monitor runs one virtual CPU with networking disabled. First,
`check_sdk` boots the standalone test payload in `images/apps.img` to
exercise bit operations, interlocked return values, acquire and release
accessors and register buffers. For MSVC and MinGW, it also checks that
including `ioaccess.h` after `ntddk.h` preserves HAL imports for all six
port accessors. The register tests use RAM. Device ordering and SMP
interleavings require separate validation. The register accessors
follow the Windows SDK 10.0.16299.0 `km/wdm.h` register-buffer contract
and use the [LoongArch synchronization instructions](https://loongson.github.io/LoongArch-Documentation/LoongArch-Vol1-EN.html#barrier-instructions).
Then `check_boot` boots `LiberNT.img`. Both runs reuse `serial.log`.

Firmware starts `EFI/BOOT/BOOTLOONGARCH64.EFI` using the
[UEFI removable-media boot path](https://uefi.org/specs/UEFI/2.11/03_Boot_Manager.html).
The manager uses [UEFI Boot Services](https://uefi.org/specs/UEFI/2.11/07_Services_Boot_Services.html)
to load `EFI/LiberNT/Boot/winload.efi` from the same device. Winload
locates the serial console through [ACPI SPCR](https://learn.microsoft.com/en-us/windows-hardware/drivers/serports/serial-port-console-redirection-table),
loads SYSTEM and the NLS files it selects, then resolves the imports between
`ntoskrnl.exe` and `hal.dll`. The loader exits boot services, installs the
upper page-table root and transfers control to the relocated kernel.

The kernel first builds the boot processor's control region. It then
checks the loader block, timer interrupts and framebuffer readback, sets
`SharedUserData->NtSystemRoot` from the loader's boot path and initializes
the RTL language tables. The native process receives `\SystemRoot\System32\`
as its current directory and `\SystemRoot\System32` as its DLL path, as
the executive gives its first process. NVS adopts Winload's
page tables, reserves the session range, populates the kernel directories
and initializes the system PTE allocator. It creates a guarded kernel
stack and a 4 MiB resident nonpaged pool. A small monotonic arena supplies
metadata until the heap starts. Before the scheduler starts, the single
boot thread acquires the address space and segment locks without raising
IRQL. Contention fails the test. The PFN spin lock still raises IRQL.
Synchronous file reads must run at PASSIVE_LEVEL.

A [LoongArch TLB entry](https://loongson.github.io/LoongArch-Documentation/LoongArch-Vol1-EN.html#tlb-entry)
covers two pages. A refill for the first page can cache the second page
as invalid. NVS flushes the local TLB when installing valid entries.
Remote invalidation and finer-grained shootdowns remain open.

The NVS process manager adopts the loader's shared data page. A prototype
fault maps it read-only at the user address. The kernel writes through a
separate system PTE. After switching stacks, the kernel reads the
[UEFI runtime clock](https://uefi.org/specs/UEFI/2.11/08_Services_Runtime_Services.html)
through the HAL. These tests require QEMU RAMFB, four-level 4 KiB paging,
48-bit virtual addresses and an SPCR for a byte-addressed 16550 UART.

The privilege test enters PLV3 and checks syscall, page modification,
non-executable, privilege and invalid-store exceptions. On LA464, PRCFG2
advertises 1 MiB translations. A 2 MiB directory entry uses a pair of
these translations. The test stores through both ends of each half,
checks the physical backing and makes both halves read-only. Another
store in each half must raise a page modification exception. A global
kernel mapping must retain the same physical address and data across
the protection change. NVS
disables large pages when the processor lacks the required page size.

### Disk and native images

After firmware exits, the [boot disk test](tests/storage.c) walks the
XSDT and MCFG for the first PCI root bus. It uses the memory BARs assigned
by firmware on the [QEMU virt machine](https://github.com/qemu/qemu/blob/v11.0.0/hw/loongarch/virt.c).
The PCI and MCFG layouts follow WDK 10.0.16299.0 `km/wdm.h` and
`km/acpitabl.h`. The test supplies the subset of StorPort operations
needed by [vioblk](../../../drivers/storage/port/vioblk). It polls one
[VirtIO block](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html)
read at a time through the modern PCI interface. Three contiguous pages
hold the split queue, request extension and data buffer. The device must
complete reset before the kernel releases those pages.

The [volume test](tests/volume.c) verifies the primary
[GPT](https://uefi.org/specs/UEFI/2.11/05_GUID_Partition_Table_Format.html)
header and partition array checksums, matches the disk GUID against
Winload's record and mounts the basic data system volume through FatFs.
This fixture uses 512-byte sectors and 128 entries of 128 bytes each. The
block interface rejects writes and accesses beyond the partition.

The image follows the Windows layout. Partition 1 is the basic data
volume (`ebd0a0a2-b9e5-4433-87c0-68b6b72699c7`) holding `\LiberNT`.
Partition 2 is the EFI system partition (`c12a7328-f81f-11d2-ba4b-00a0c93ec93b`)
holding the boot manager and Winload. Winload locates the system volume
by its GPT partition type on the disk it was started from
([UEFI 2.11 §5.3](https://uefi.org/specs/UEFI/2.11/05_GUID_Partition_Table_Format.html)).
It reports that volume as `ArcBootDeviceName` and the ESP as
`ArcHalDeviceName`. The mount manager never assigns a drive letter to an
ESP, so a system on the ESP would have no `C:`. `test.py` checks both
partition types and extents.

### Regular executive boot

The regular tree (`LA64_REGULAR_BUILD`) builds the common executive. As on
ARM64, the HAL is part of the kernel. Its sources live in
`ntos/hal/loongarch64` and link into ntoskrnl with `_NTHALDLL_`.
`hal.dll` only forwards the HAL exports to ntoskrnl
(`hal/halloongarch64/halloongarch64.spec`).

| Area | Source |
|---|---|
| Firmware tables | The RSDP comes from the loader's ACPI BIOS node. MCFG gives the ECAM window. The MADT `EIO_PIC` (type 0x14) and `BIO_PIC` (type 0x16) structures follow ACPI 6.5 as declared in `bringup/edk2-Acpi65.h`. |
| Extended I/O interrupts | 3A5000 user manual §11.2: `EXT_INT_en` in IOCSR 0x420, the per-core status at 0x1800 (§11.2.2), the enable, bounce, node type, pin map and core map registers. QEMU decodes the map registers as 32-bit words, so the HAL writes whole little-endian words. The manual does not state how the status bit clears. The HAL writes one to clear it. |
| Interrupt acknowledge | The status bit latches each request. The HAL clears it when it claims the vector, before the device ISR runs. A device that raises its line again during the ISR then latches a new request. Clearing after the ISR erased such a request while the level line stayed high, and the request was never delivered. |
| PCH interrupt controller | 7A1000 user manual chapter 5: mask, HT message enable, edge, clear, route, vector and polarity registers. `INT_ID[23:16]` gives the input count. Inputs map to GSIs above the MADT `GsiBase`. |
| DMA coherency | 3A5000 user manual CPUCFG word 3 bit 0 (`CCDMA`) reports hardware cache-coherent DMA. The HAL then calls `KeSetDmaIoCoherency`. |
| Page table roots | Vol1 §7.5.5 and §7.5.6: PGDL serves the lower half and PGDH the upper half. Winload sets only PGDH, so MM writes PGDL when it clears the boot user half (`MiArchBootClearUserHalf`). |
| Processor list | The MADT `CORE_PIC` structures (type 0x11 in `bringup/edk2-Acpi65.h`) give each core's physical ID. The HAL starts the enabled ones in table order and skips the boot core, whose ID comes from CSR `CPUID` (0x20). |
| Processor start | PC/Server system architecture V4.3 §11: the boot core writes the start address to the woken core's `MailBox0` and sends it IPI vector 0. The woken core starts at PLV0 with interrupts off. 3A5000 user manual §10.2: `Mail_Send` (IOCSR 0x1048) writes one 32-bit half of a mailbox, so the HAL writes the high half, then the low half, then sends `IPI_Send` (0x1040). |
| Start page | The woken core runs in direct address mode (Vol1 §5.2). The start code runs from a page below 4 GiB with a parameter block 0x400 bytes in. It opens a temporary direct map window `DMW0` for physical addresses with VSEG 0 (Vol1 §5.2.1, §7.5.18). It then loads the boot core's page walk, TLB refill, root, `ASID`, `EENTRY` and `SAVE0` values, enables paging and jumps to the kernel, which closes the window before anything else. |
| Interprocessor requests | 3A5000 user manual §10.2: each core reads its own `IPI_Status` (0x1000), enables vectors in `IPI_Enable` (0x1004) and clears them in `IPI_Clear` (0x100C). Its `INT` line raises `ESTAT` bit 12. Runtime requests use vector 1. The handler clears the status before it reads the requests, so a request sent while it runs raises the line again. |
| Lost interprocessor interrupts under QEMU | Vol1 §7.4.6 makes `ESTAT` IS[12:2] read-only, so the kernel sets and clears the software bits IS[1:0] with `csrxchg`. QEMU 11.0 TCG handles that write (`helper_csrwr_estat`, `target/loongarch/tcg/csr_helper.c`) and the line update from another vCPU's `IPI_Send` (`loongarch_cpu_set_irq`, `target/loongarch/cpu.c`) as two plain read-modify-writes of the same field. When they overlap, bit 12 is lost while the IPI device keeps the request, so the line never rises again. A two-CPU boot then hung in a TLB shootdown, about once in twelve boots. The interrupt dispatcher therefore treats a non-empty `RequestSummary` as a pending IPI on every interrupt, so a lost IPI costs at most one clock tick. A flush request posted to CPU 1 without its IPI, with CPU 0 at `SYNCH_LEVEL`, was still pending after 1 s before this change and was served within 15 ms after it. |
| TLB shootdown | A TLB entry holds an even and an odd page and can keep an invalid half (Vol1 §5.4.2, page invalid exceptions in §5.4.3.1). A PTE that becomes valid would otherwise fault on every core that still holds the invalid half. On a fault in the kernel's exception entry, that would be fatal. Every such write therefore invalidates the TLB of every active core, and the writer waits for each one. |

#### User mode on the MSVC environment

LoongArch64 code compiles for `loongarch64-pc-windows-msvc` and links
through the MinGW driver. That environment differs from the other
LiberNT targets in four ways that the build accounts for.

- `__STDC__` is undefined, so the CRT declares the POSIX names with a
  deprecation. `clang.cmake` defines `_CRT_NONSTDC_NO_DEPRECATE` and
  `_CRT_NONSTDC_NO_WARNINGS`, as an MSVC build accepts them.
- Objects carry `#pragma comment(lib)` directives. The link passes
  `-nodefaultlib`, as `msvc.cmake` passes `/NODEFAULTLIB`, so every module
  names its imports. `-fno-auto-import` belongs to the MinGW environment
  and is not passed.
- `_MSC_VER` is defined and `__GNUC__` is not, so Wine's `__ASM_GLOBAL_FUNC`,
  `__ASM_DEFINE_FUNC` and `__ASM_VTABLE` expand to nothing. LoongArch64
  assembly lives in separate files: `dll/win32/rpcrt4/loongarch64.S` and
  `dll/win32/msvcrt/loongarch64/cpp_vtables.s`. CMake's `MSVC` is false,
  so these are listed outside the MSVC-only blocks.
- Fork clang 23 warns about K&R definitions and about a `dllexport`
  redeclaration of a `dllimport` name, which the RosBE clang of the other
  targets accepts. Both warnings are disabled for LoongArch64.

The SDK declares LiberNT's own `DISPATCHER_CONTEXT`, `SCOPE_TABLE`,
`PEXCEPTION_FILTER` and `PTERMINATION_HANDLER` for msvcrt. The scope
record has the four 32-bit fields that `sdk/lib/rtl/loongarch64/dispatch.h`
validates. msvcrt's FPU control word maps to FCSR0 (Vol1 §3.1.3.3, Table 6):
Enables at bits 4:0, RM at bits 9:8 with RNE, RZ, RP and RM as 0 to 3, and
Flags at bits 20:16 in V, Z, O, U, I order. C++ catch blocks and unwind
funclets end the process with `__fastfail` until the dispatcher reports
unwound frames.

#### RPC on the psABI

widl and the typelib marshaller place stubless arguments by psABI v2.50
§8.3 (`abi/la-abi-v2.50.txt`). Fixed `float` and `double` scalars take
`fa0` to `fa7`, then general registers, then the stack. Other values take
`a0` to `a7` one 64-bit slot at a time and then the stack. A value up to
16 bytes may split between `a7` and the stack. Larger aggregates pass by
reference. The format string encodes general register *n* as `0x80 + n`
and floating register *n* as `0x88 + n`. widl rejects a by-value aggregate
with floating-point members, because §8.3 can place its members in
floating registers. The typelib marshaller does not detect that case yet,
as on ARM64.

`dll/win32/rpcrt4/loongarch64.S` holds the stubless entry, the proxy
forwarders and the server call. A variadic callee spills `a2` to `a7`
directly below its incoming stack arguments, so the stubless entry
stores `a0` to `a7` in the same order below the caller's stack and passes
one contiguous argument image to `ndr_stubless_client_call`. The C
variadic `NdrClientCall2`, `NdrAsyncClientCall`, `NdrClientCall3` and
`Ndr64AsyncClientCall` rely on the same layout through `va_list`.

#### Win32k services and user-mode callbacks

A first call into the win32k service table from a thread that is not yet a
GUI thread leaves the dispatcher with a request to convert. The trap path
then moves the thread to a large kernel stack (`KiLaMoveToLargeStack`):
only the service trap frame is live at that point, so it is copied to the
new stack and the per-CPU initial stack follows. `PsConvertToGuiThread`
runs next and the call is dispatched again. Win32k's thread setup already
calls back into user mode, and the callout writes its own arguments into
`a0` to `a2` of the caller's trap frame, so `KiLaConvertToGuiThread` keeps
`a0` to `a7` and restores them before the second dispatch.

Callbacks use the shared `ntos/ke/callout.c`. `KiCallUserMode` saves `s0`
to `s8`, `fp`, `ra` and `fs0` to `fs7` in a `KCALLOUT_FRAME`, and records
the output pointers. psABI v2.50 §8.1 names `$s0` to `$s9` (`$s9` is `fp`)
and `$fs0` to `$fs7` as preserved across a call.
The frame becomes the thread's initial stack, so a trap from the callback
builds its frame below it. The callback enters `KiUserCallbackDispatcher`
with the API number, buffer and length in `a0` to `a2`.
`NtCallbackReturn` restores the stack and trap frame links and
`KiCallbackReturn` reloads the saved registers from the frame.

gdi32 queues drawing commands in the TEB batch and calls win32k only when
the batch is full. The dispatcher therefore flushes a pending batch before
every user-mode win32k service, as the shared callout does before a
callback. Without it, queued commands reach win32k only when the batch
fills, after later services that depend on them.

#### Page protections

A valid PTE carries no NR bit (Vol1 §7.5.3 lists NR at bit 61 of
TLBELO, NX at bit 62). The
common fault path treats a present PTE as readable, as the other targets
do, and SMSS hashes KnownDlls through views mapped `PAGE_EXECUTE`. An
execute-only leaf with NR set raised the same read fault on every retry.
`PAGE_EXECUTE` therefore stays readable and NX alone separates execute
from no-execute.

#### Display

QEMU's `ramfb` reaches the kernel as the firmware GOP framebuffer.
dxgkrnl starts `BasicDisplay.sys`, the root-enumerated display-only driver,
on that framebuffer, and win32k binds to dxgkrnl's display bridge. A
`D3DKMDT_MODE_PREFERENCE` bit-field is signed under the MSVC ABI, so
storing `D3DKMDT_MP_NOTPREFERRED` (2) draws a truncation warning. The
stored bits are the ones a miniport reads, and dxgkrnl only compares the
field with `D3DKMDT_MP_PREFERRED`, so the warning is disabled for dxgkrnl
on LoongArch64.

#### C++ runtime and ATL

Clang does not support Microsoft C++ exception handling on this target,
so STLport and libc++ cannot be built yet. C++ modules use the in-tree
headers in `sdk/include/c++`. `cpprt` adds the nothrow `new` and `delete`
forms in `sdk/lib/cpprt/loongarch64/nothrow.cpp`, which forward to the
module's own `operator new` and `operator delete`; msvcrt's `operator new`
returns `NULL` on failure. C++ code is compiled with
`-fno-threadsafe-statics`, as MSVC builds pass `/Zc:threadSafeInit-`.

Modules that ask for C++ exceptions fail to compile on this target.
`iernonce` has no `try` or `catch` of its own and only needs exceptions
for `AtlThrow`, so on LoongArch64 it builds without them. ATL then raises
`STATUS_NO_MEMORY` or `EXCEPTION_ILLEGAL_INSTRUCTION` as a noncontinuable
structured exception. The others (`lnttheme`, `lunasvg`, SystemSettings,
devmgr, mspaint, zipfldr, cabview, the versioned C++ runtimes) wait for
exception support in the compiler. Explorer runs without `lnttheme`.

The ATL window thunk loads `this` into `a0` and jumps to the window
procedure: `pcaddi $t0, 0`, `ld.d $a0, $t0, 16`, `ld.d $t1, $t0, 24`,
`jr $t1`, followed by the two 64-bit words (Vol1 §2.2.1.7 for PCADDI,
§2.2.5.1 for LD.D and §2.2.4.5 for JIRL). `FlushInstructionCache` reaches
`KeSweepICache`, which issues `dbar 0` and `ibar 0` (§2.2.8.1 and §2.2.8.2).

`NtCurrentTeb` stays an ntdll export, as `test.py` requires of the public
headers. The CRT startup and host-check objects call it, so every
user-mode module type links ntdll's import library after its own imports.

#### Architecture names

Windows defines no LoongArch processor name, so LiberNT uses `loongarch64`,
the build's `WINARCH`, wherever one is needed. Activation contexts resolve
`processorArchitecture="*"` to it, and the manifest parser accepts it. The
side-by-side folders under `winsxs` take the same prefix
(`loongarch64_microsoft.windows.common-controls_...` and the gdiplus
assemblies). The print spooler's native environment is the private
`LiberNT LoongArch64`, with the processor directory `loongarch64` that
SetupAPI uses for `DIRID_PRINTPROCESSOR`.
`image/data/hivesys_loongarch64.inf` registers it. The setup library reads
the `AddReg.NT.loongarch64` sections of the setup INF files.

#### Entropy

`ksecdd.sys` mixes in the stable counter, read with `rdtime.d` (Vol1
§2.2.10.4). Without `\Device\KsecDD`, `RtlGenRandom` fails, `UuidCreate`
returns `RPC_S_INTERNAL_ERROR` and every RPC server that returns a
context handle faults.

NVS reads all three user images from the volume. It maps `native.exe`
at its preferred address and deliberately shifts `ntdll.dll` by one
allocation granularity to exercise base relocations. The kernel faults
in the export directory, bounds lookups to those pages and binds the
executable's imports on demand. The host independently applies DIR64
fixups and resolves every name from the [PE files](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format).
It checks the import table and the DLL header and immutable sections
against the guest's CRC-32 values after execution.

NVS reserves and commits the user stack and allocates the PEB, TEB and
process parameter block. The test enters user mode with relative string
offsets. NTDLL normalizes them twice and the executable checks the image
path, command line and terminators using the RTL Unicode routines.
The loader's ANSI, OEM and Unicode tables are mapped read-only into the
process. NTDLL initializes its language state and the test checks a
non-ASCII case conversion.
Each receives a private copy of its writable section on the first store.
The kernel checks the page permissions and accounts for every resident
page. Discardable relocation pages stay outside the user working set.
The first instruction fetches in both modules, the import table read and
the first stack store fault in their pages from PLV3. The processor
retries each instruction after NVS resolves the fault. The test checks
that a write to shared data still fails with `STATUS_ACCESS_VIOLATION`.

A one-shot timer interrupts PLV3 and updates the shared page. The boot
target uses a [15.625 ms clock interval](https://learn.microsoft.com/en-us/windows/win32/api/realtimeapiset/nf-realtimeapiset-queryinterrupttimeprecise).
It rounds the count down to a multiple of four hardware ticks and checks
that it fits the timer width in PRCFG1. The boot processor waits in
`IDLE` with the timer enabled in ECFG and global interrupts disabled.
Entering PLV3 enables delivery of the pending interrupt. The log
checker independently converts the HAL counter samples to 100 ns units
for [interrupt time](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kequeryinterrupttime)
and [system time](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kequerysystemtime).
The executable reads the updated clock and calls the existing NTDLL
implementations of `RtlGetCurrentPeb` and `RtlGetNtVersionNumbers`. The
checker compares fault addresses and the first syscall PC with the PE
images and verifies the unknown-service result, stack limits and version.
The clock services pin the caller's buffers with NVS memory descriptors.
The tests cover optional frequency output, invalid pointers and read-only
destinations.

The user heap and Session Manager both query
[`SystemBasicInformation`](https://learn.microsoft.com/en-us/windows/win32/api/winternl/nf-winternl-ntquerysysteminformation).
The probe uses the executive's basic information routine and the NVS
loader descriptor accounting. It checks the returned length, memory
limits, allocation granularity, processor count and affinity against
the single-CPU setup. It also checks the physical page count against
shared data and the [time increment](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kequerytimeincrement)
against the programmed timer period. The additional fields follow the
[Wine native declarations](https://github.com/wine-mirror/wine/blob/master/include/winternl.h).
Other system information classes are unavailable in the probe.

The same probe exercises private memory in the current process through
[allocation](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-zwallocatevirtualmemory),
protection, [region queries](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-zwqueryvirtualmemory)
and [decommit and release](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-zwfreevirtualmemory).
It checks page rounding, read-only output rejection, zero fill after
recommit and the absence of both translations after release. These
services use NVS protection conversion and basic region reporting.
The user stack starts with the PE commit size and the existing 64-bit
LiberNT guard range. A one-page step followed by a two-page step
exercises [guard consumption](https://learn.microsoft.com/en-us/windows/win32/memory/creating-guard-pages),
stack extension, the skipped page and the new limit in the TEB.

The probe uses a [DLL process attach](https://learn.microsoft.com/en-us/windows/win32/dlls/dllmain)
to initialize the PEB lock and the RTL heap manager. It takes the
[heap reservation and initial commitment](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-rtlcreateheap)
from the executable. The PEB and TEB allocation addresses act as distinct
process and thread IDs for the lifetime of the test. The tests check
critical section ownership and recursion, heap enumeration, zero fill,
growth and destruction of a secondary heap. The kernel checks the
process heap's committed and reserved regions and releases it on exit.

The native entry calls `NtProcessStartup` with the PEB. The test checks
both arguments, the inherited environment, Unicode conversion and the
call stack. It creates a private environment, changes and expands a
variable, creates child process parameters and checks that their copy
survives deletion of the variable in the source. It also walks the
heap before and after Session Manager creates its security descriptors.
Only five ACL allocations should survive. The [mandatory label ACE](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-system_mandatory_label_ace)
holds a copy of the label SID. The test checks for a redundant allocation
and validates the ACE counts and masks. The single-thread probe exits
through `NtTerminateProcess` on its current-process handle. The host checks
the exported syscall address, the caller's unwind range and the exit code.

The boot CPU enables scalar floating point for the user test and saves
and restores the register bank, condition codes and control register at
each transition. The executable sets all 32 floating-point registers,
makes a system call and calls
[`RtlCaptureContext`](https://learn.microsoft.com/en-us/windows/win32/api/winnt/nf-winnt-rtlcapturecontext).
The kernel checks the scalar state, caller PC, stack and thread pointer
against the test inputs. The executable also uses
[`RtlVirtualUnwind2`](https://learn.microsoft.com/en-us/windows/win32/devnotes/rtlvirtualunwind2)
on a live compiler-generated frame. The host checks the recovered
caller against the call instruction and the PE exception directory.
The unwinder supports unpacked scalar records. The native executable
uses the image search from
[`RtlLookupFunctionEntry`](https://learn.microsoft.com/en-us/windows/win32/api/winnt/nf-winnt-rtllookupfunctionentry)
and checks that its assembly caller has no function record. The full
runtime resolves an image through `RtlPcToFileHeader` and falls back
to registered function tables. The host test supplies the module and
registration fixtures. These loader and registration paths still need a
runtime test in the full NTDLL. LSX and LASX are disabled
for the probe. A debug RTL assertion traps into the boot test.

The probe implements scalar `NtContinue` with a pinned copy of the
supplied context. It tests invalid PC and SP values, an unsupported
vector state and a successful return to PLV3 with the requested register
state. Two hardware access violations then exercise the user dispatcher.
An invalid SID read must return `FALSE` from `RtlValidSid`. A write to the
shared clock frequency must raise `STATUS_ACCESS_VIOLATION` and leave
the value unchanged. The kernel builds an [exception record](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-exception_record)
and scalar context on the user stack, clearing unused vector slots.
It transfers control to NTDLL's `KiUserExceptionDispatcher` in PLV3.
The dispatcher looks up the image and calls the language handler from
the PE unwind record. The host checks each fault PC and continuation
against LLVM's C scope table. The handler supports unconditional
`__except` in the faulting frame. Filters, termination handlers, cross-frame
unwinding, C++ exceptions and second-chance debugging remain open.

The native process opens `\SystemRoot\System32\smss.exe` twice using
[NtOpenFile](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-ntopenfile).
The [file services](tests/fileio.c) support synchronous read-only access
to a limited set of ASCII paths under the boot system root. They use
per-open FatFs handles in a private table, separate from the registry
keys. The test checks [file size and position](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-ntqueryinformationfile),
[explicit and implicit offsets](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-ntreadfile),
short reads, EOF, invalid buffers, and independent file positions. The
host checks the byte count and checksum of the entire read sequence.
WDK 10.0.16299.0 `km/wdm.h` supplies the file information structures
and `FILE_USE_FILE_POINTER_POSITION`. The attribute service also accepts
`\??\C:\` names and maps them to the mounted boot volume. It returns
[FILE_BASIC_INFORMATION](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_file_basic_information)
with the rules of Microsoft's published
[fastfat sample](https://github.com/microsoft/Windows-driver-samples/tree/main/filesys/fastfat),
read for behaviour only: a zero change time, the FAT attribute byte or
`FILE_ATTRIBUTE_NORMAL`, and January 1, 1980 for an absent creation or
access date. FatFs reports neither the last access date nor the creation
hundredths, so the service reads them from the file's directory entry and
checks that entry against FatFs. Directories still report January 1, 1980
for their access time. The host recomputes the times from the disk image.
General namespace resolution, access checks, writes and asynchronous I/O
still need the executive.

After the native process exits, NVS maps `smss.exe` from disk. A forced
short header read must return `STATUS_IN_PAGE_ERROR`, leave the page
unmapped and recover the physical frame. On retry the test faults in each page, checks execute permissions, rejects a write to
the entry point and verifies a private frame for each writable page.
The host independently reconstructs the virtual image from the PE file
and compares CRC-32 values. The kernel checks the start and last
instruction of every runtime function in the mapped image, gaps between
functions, the startup routine and the executable handler address. The
host decodes the linker thunk and verifies its reference to the
`__C_specific_handler` import. The SMSS import table remains unbound.
Teardown checks pool and physical page use,
commit charges, page tables and the remaining user mapping.

Finally, two additional processes each link to a separate NVS session.
The boot CPU switches between them four times. Each process must see its
own values at identical user and session addresses and share the original
read-only data page. The kernel restores the initial PGDL and PGDH,
unlinks both sessions, deletes the temporary processes and checks pool
usage, page tables, commit charges and available pages. The original boot
process retains the shared page and its three levels of user page tables.

## ABI evidence and limits

The [SDK checks](tests/intrinsics.c) pin the 16-byte alignment and
0x520-byte size of `CONTEXT`, selected register offsets and the eight-byte
`RUNTIME_FUNCTION`. The context flag 0x00800000 follows the .NET PAL.
LiberNT also uses that value for RISC-V64, so consumers of cross-target
data must identify the machine independently. These definitions do not
establish compatibility with a Windows LoongArch64 kernel.

| Area | Evidence and scope |
|---|---|
| PE and COFF | Microsoft specifies the PE machine ID and the image base relocation `IMAGE_REL_BASED_LOONGARCH64_MARK_LA`. The LLVM fork assigns its own COFF object relocation numbers in `llvm/include/llvm/BinaryFormat/COFF.h`. Use matching assembler and linker builds. |
| Context and unwind | The [.NET PAL](https://github.com/dotnet/runtime/blob/03c9a6ffb99f91a337e475836fce22f7077a2e4e/src/coreclr/pal/inc/pal.h#L1177-L1263), its [LoongArch64 assembly offsets](https://github.com/dotnet/runtime/blob/main/src/coreclr/pal/src/arch/loongarch64/asmconstants.h) and the [.NET LoongArch64 unwinder](https://github.com/dotnet/runtime/blob/main/src/coreclr/unwinder/loongarch64/unwinder.cpp) supply the register layout and unpacked unwind format. Windows kernel exception dispatch remains unverified. |
| Shared data | Winload and the kernel use the 64-bit kernel alias shared by the AMD64 and ARM64 definitions in WDK 10.0.16299.0 `km/wdm.h`. The field checks follow `km/ntddk.h`. The user address comes from NVS. This remains a LiberNT boot mapping. The processor architecture field reports `PROCESSOR_ARCHITECTURE_UNKNOWN`. |
| Process and thread fields | The test uses `NT_TIB` and the TEB's PEB pointer from the SDK and checks the [Windows 11 24H2 x64 TEB](https://www.vergiliusproject.com/kernels/x64/windows-11/24h2/_TEB), [PEB](https://www.vergiliusproject.com/kernels/x64/windows-11/24h2/_PEB) and [process parameter](https://www.vergiliusproject.com/kernels/x64/windows-11/24h2/_RTL_USER_PROCESS_PARAMETERS) offsets it consumes. These checks cover selected 64-bit fields only. |
| Floating point | The [.NET PAL](https://github.com/dotnet/runtime/blob/main/src/coreclr/pal/src/thread/context.cpp) uses the LoongArch scalar context layout with 8-byte register slots. [QEMU](https://github.com/qemu/qemu/blob/master/target/loongarch/gdbstub.c) packs one condition code per byte. The ISA manual defines CPUCFG2, EUEN and FCSR0. |
| Translation and interrupt controls | The [LoongArch reference manual](https://loongson.github.io/LoongArch-Documentation/LoongArch-Vol1-EN.html) defines PGDL, PGDH, INVTLB, ERTN, timer controls and exception codes. The test saves registers privately on the kernel stack. It does not define a Windows trap frame. |
| Thread pointer | The [LoongArch psABI](https://loongson.github.io/LoongArch-Documentation/LoongArch-ELF-ABI-EN.html) designates `$r2` as `$tp`. The test DLL binds it to the TEB in `tests/teb.c`. The LLVM fork also assumes this binding for implicit Windows TLS. The public SDK leaves `NtCurrentTeb` to the runtime. |
| Processor control region | LiberNT defines its own `KPCR` and `KPRCB` in `sdk/include/ndk/loongarch64/ketypes.h`, derived from the ISA. Vol1 §7.4.16 guarantees only one data save register, so `SAVE0` holds the region address. The psABI reserves `$r21` and the compiler never allocates it, so kernel code reads the region through `$r21`. Each exception entry reloads it from `SAVE0`, because PLV3 code may change `$r21`, and returns the interrupted value only to PLV3. IRQL and the processor number live in the region. They are read with one `$r21`-based load and changed with interrupts masked. |
| Service entry | The [ISA](https://loongson.github.io/LoongArch-Documentation/LoongArch-Vol1-EN.html) permits an argument in the SYSCALL instruction. The boot probe and regular service stubs put the service number in that field. Both trap paths read it from BADI. Vol1 §7.4.9 lets every synchronous exception, including a TLB refill, rewrite BADI. The entry therefore reads BADI before its first memory access, which needs `SAVE1` as scratch. The kernel requires two data save registers in `PRCFG1.SAVENum`. The probe’s `tests/syscalls.inc` assembles `ntos/ntdll.S` against `ntos/include/sysfuncs.h`. The boot probe follows this LLVM build’s call sequence. For `NtReadFile` the object code passes eight arguments in `$a0` through `$a7` and stores the ninth at `0($sp)`. This private convention has no verified Windows LoongArch64 counterpart. |

For C handlers, the LoongArch64 [Microsoft cross-target declarations](https://github.com/dotnet/runtime/blob/03c9a6ffb99f91a337e475836fce22f7077a2e4e/src/coreclr/inc/crosscomp.h#L402-L533)
and [native PAL declarations](https://github.com/dotnet/runtime/blob/03c9a6ffb99f91a337e475836fce22f7077a2e4e/src/coreclr/pal/inc/rt/palrt.h#L857-L873)
agree on the prefix through `HistoryTable`. They disagree on the width
of `ScopeIndex` and the remaining layout. The public SDK therefore declares
LiberNT's own `DISPATCHER_CONTEXT`: the shared prefix, then a 32-bit
`ScopeIndex` and a reserved word. That is exactly the record the RTL passes
to language handlers, and `sdk/lib/rtl/loongarch64/except.h` asserts that
both have the same size and offsets. It makes no claim about a Windows
LoongArch64 layout.

No Windows LoongArch64 exists, so its kernel layouts come from the
[ISA manual](https://loongson.github.io/LoongArch-Documentation/LoongArch-Vol1-EN.html)
for what the hardware saves and the
[psABI](https://loongson.github.io/LoongArch-Documentation/LoongArch-ELF-ABI-EN.html)
for what calls preserve.
The control region was the first of these layouts. The regular tree now
builds the common executive on LiberNT's own trap, exception, switch and
callout frames, `KPRCB` fields and debugger control records. The following
Microsoft headers were checked for LoongArch64 definitions of those
structures. None supplied them.

| Kit | Versions checked |
|---|---|
| Local SDK headers | 10.0.10240.0, 10.0.14393.0, 10.0.16299.0 |
| [Windows SDK C++](https://www.nuget.org/packages/Microsoft.Windows.SDK.CPP/) | 10.0.26100.9457, 10.0.28000.3231, 10.0.29648.1000-preview |
| Windows WDK for [x64](https://www.nuget.org/packages/Microsoft.Windows.WDK.x64/) and [ARM64](https://www.nuget.org/packages/Microsoft.Windows.WDK.ARM64/) | 10.0.26100.6584, 10.0.28000.3231 |
