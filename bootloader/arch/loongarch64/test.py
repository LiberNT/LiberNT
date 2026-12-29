# PROJECT:     LiberNT boot loader
# LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
# PURPOSE:     Validate the LoongArch64 firmware images and boot sequence
# COPYRIGHT:   Copyright 2026 LiberNT

from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import datetime
import json
import re
import shlex
import struct
import subprocess
import sys
import tempfile
import uuid
import zlib


def check_widl(widl):
    with tempfile.TemporaryDirectory() as work:
        source = Path(work) / "target.idl"
        header = source.with_suffix(".h")
        source.write_text("typedef struct _HandlePair { void *First; void *Second; } HandlePair;\n")
        args = [widl, "-b", "loongarch64-x-y", "-nostdinc", "-h", "-o", header, source]
        subprocess.run(args, check=True)
        if "HandlePair" not in header.read_text():
            raise SystemExit("Missing LoongArch64 IDL declaration")
        result = subprocess.run([*args[:3], "--win32", *args[3:]], cwd=work, text=True, capture_output=True)
        if not result.returncode or "64-bit pointers" not in result.stderr:
            raise SystemExit(f"Unexpected WIDL result for --win32 {result.stderr}")
        rpc = Path(work) / "rpc.idl"
        stub = Path(work) / "rpc_c.c"
        for member, accepted in (("int", True), ("float", False)):
            rpc.write_text("[uuid(6f0f3d2e-61d4-4a43-9d1b-2b8f3c6a1e01), version(1.0)]\n"
                           "interface Target\n{\n"
                           f"    typedef struct _Pair {{ int First; {member} Second; }} Pair;\n"
                           "    void Send([in] handle_t Binding, [in] Pair Value);\n}\n")
            stub.unlink(missing_ok=True)
            result = subprocess.run([widl, "-b", "loongarch64-x-y", "-nostdinc", "-c", "-o", stub, rpc],
                                    cwd=work, text=True, capture_output=True)
            if accepted and (result.returncode or "NdrClientCall" not in stub.read_text()):
                raise SystemExit(f"Missing LoongArch64 client stub {result.stderr}")
            if not accepted and (not result.returncode or "floating-point members by value" not in result.stderr):
                raise SystemExit(f"Unexpected WIDL result for a floating-point aggregate {result.stderr}")
    print("PASS LoongArch64 IDL header, client stub and target checks")


def check_barriers(compiler, includes):
    source = """
        #include <libernt/msvctarget.h>
        #ifndef _M_LOONGARCH64
        #error Missing LoongArch64 compiler target
        #endif
        #include <ntddk.h>
        #include <ioaccess.h>
        VOID MaskInterrupts(void) { _disable(); }
        VOID UnmaskInterrupts(void) { _enable(); }
        UCHAR ReadBytePort(PUCHAR p) { return READ_PORT_UCHAR(p); }
        USHORT ReadHalfPort(PUSHORT p) { return READ_PORT_USHORT(p); }
        ULONG ReadWordPort(PULONG p) { return READ_PORT_ULONG(p); }
        VOID WriteBytePort(PUCHAR p, UCHAR v) { WRITE_PORT_UCHAR(p, v); }
        VOID WriteHalfPort(PUSHORT p, USHORT v) { WRITE_PORT_USHORT(p, v); }
        VOID WriteWordPort(PULONG p, ULONG v) { WRITE_PORT_ULONG(p, v); }
        ULONG ReadReg(volatile ULONG *p) { return READ_REGISTER_ULONG(p); }
        VOID WriteReg(volatile ULONG *p, ULONG v) { WRITE_REGISTER_ULONG(p, v); }
        ULONG ReadPlain(volatile ULONG *p) { return READ_REGISTER_NOFENCE_ULONG(p); }
        VOID WritePlain(volatile ULONG *p, ULONG v) { WRITE_REGISTER_NOFENCE_ULONG(p, v); }
        ULONG Acquire(volatile ULONG *p) { return ReadULongAcquire(p); }
        VOID Release(volatile ULONG *p, ULONG v) { WriteULongRelease(p, v); }
    """
    expected = {
        "ReadReg": ["dbar 0", "load volatile i32"],
        "WriteReg": ["dbar 0", "store volatile i32"],
        "ReadPlain": ["load volatile i32"],
        "WritePlain": ["store volatile i32"],
        "Acquire": ["load volatile i32", "fence acquire"],
        "Release": ["fence release", "store volatile i32"],
    }
    for triple in ("loongarch64-pc-windows-msvc", "loongarch64-w64-mingw32"):
        ir = subprocess.check_output(
            [compiler, f"--target={triple}", "-ffreestanding", "-fms-extensions", "-D__LIBERNT__", "-DNTDDI_VERSION=0x0A000010", "-O2",
             *(f"-I{path}" for path in includes), "-S", "-emit-llvm", "-x", "c", "-", "-o", "-"],
            input=source, text=True)
        # Weak COFF aliases for these intrinsics collide across kernel objects.
        if re.search(r"^define [^\n]*@_(?:enable|disable)\(", ir, re.M):
            raise SystemExit(f"{triple} emitted out-of-line interrupt intrinsics")
        for name in ("MaskInterrupts", "UnmaskInterrupts"):
            body = re.search(rf"^define [^\n]*@{name}\(.*?^}}", ir, re.M | re.S)
            if not body or "csrxchg" not in body[0] or "~{memory}" not in body[0]:
                raise SystemExit(f"{triple} missing ordered CRMD exchange in {name}")
        for operation in ("READ", "WRITE"):
            for width in ("UCHAR", "USHORT", "ULONG"):
                port = f"{operation}_PORT_{width}"
                if not re.search(rf"^declare [^\n]*dllimport [^\n]*@{port}\(", ir, re.M):
                    raise SystemExit(f"{triple} dropped the HAL import on {port}")
        for name, sequence in expected.items():
            body = re.search(rf"^define [^\n]*@{name}\(.*?^}}", ir, re.M | re.S)
            if not body:
                raise SystemExit(f"{triple} missing {name}")
            operations = re.findall(r"dbar \d+|fence \w+|(?:load|store) volatile i32",
                                    body[0].replace("atomic volatile", "volatile"))
            if operations != sequence:
                raise SystemExit(f"{triple} {name} produced {operations}, expected {sequence}")
        print(f"PASS {triple} memory ordering and HAL imports")


def check_release_sources(build):
    options = (build / "bootloader/release-flags.txt").read_text()
    release_flags = {module: flags for module, *flags in map(str.split, options.splitlines())}

    def compile_unit(entry):
        path = Path(entry["file"])
        _, separator, target = entry["output"].partition("bootloader/CMakeFiles/")
        if path.suffix != ".c" or not separator:
            return None
        args = shlex.split(entry["command"])
        flags = [arg for arg in args[:args.index("-o")] if arg not in ("-emit-llvm", "-Og", "-g", "-D_SEH_ENABLE_TRACE")]
        module = target.split("/", 1)[0]
        subprocess.run([*flags, "-UDBG", "-DDBG=0", "-DNDEBUG", *release_flags[module], "-fsyntax-only", path],
                       cwd=entry["directory"], check=True)
        return path

    with ThreadPoolExecutor(max_workers=4) as compiler:
        entries = json.loads((build / "compile_commands.json").read_text())
        checked = list(filter(None, compiler.map(compile_unit, entries)))
    required = {"kiinit.c", "boot.c", "process.c", "heapcore.c", "smss.c", "ldrinit.c", "heap.c", "parameters.c",
                "storage.c", "volume.c", "virtio.c", "scsi.c"}
    if not required <= {path.name for path in checked}:
        raise SystemExit("Missing kernel or native translation units in release checks")
    print(f"PASS {len(checked)} C translation units with debug assertions disabled")


def check_sdk(compiler, build):
    root = Path(__file__).resolve().parents[3]
    sdk = root / "sdk/include"
    generated = build / "sdk/include/psdk"
    winnt = (generated / "winnt.h").read_text()
    if not re.search(r"^#define\s+IMAGE_FILE_MACHINE_LOONGARCH64\s+0x6264\s*$", winnt, re.M):
        raise SystemExit("Generated winnt.h lacks the LoongArch64 PE machine ID")
    includes = [generated, build / "sdk/include/ddk", build / "sdk/include/libernt/mc", sdk, sdk / "ddk", sdk / "ndk",
                sdk / "libernt/edk2", sdk / "psdk", sdk / "crt", sdk / "vcruntime",
                root / "sdk/lib/pseh/include"]
    source = """
        #include <msvctarget.h>
        #include <ntdef.h>
        #include <bugcodes.h>
        #ifndef IRQL_NOT_LESS_OR_EQUAL
        #error Missing generated bug check codes
        #endif
        #include <ntimage.h>
        #include <ndk/rtltypes.h>
        #include <Uefi.h>
        #if IMAGE_FILE_MACHINE_NATIVE != 0x6264 || !EFI_IMAGE_MACHINE_TYPE_SUPPORTED(IMAGE_FILE_MACHINE_NATIVE)
        #error Native PE and UEFI machine selection must agree on LoongArch64
        #endif
    """
    subprocess.run([compiler, "--target=loongarch64-pc-windows-msvc", "-ffreestanding",
                    *(f"-I{path}" for path in includes), "-x", "c", "-E", "-"],
                   input=source, text=True, stdout=subprocess.DEVNULL, check=True)
    print("PASS LoongArch64 SDK and UEFI machine selection")
    check_barriers(compiler, includes)
    kernel = """
        #include <ntifs.h>
        #include <ndk/kefuncs.h>
        _Static_assert(KI_USER_SHARED_DATA == 0xFFFFF78000000000ULL, "Unexpected kernel alias");
        _Static_assert(__builtin_offsetof(KUSER_SHARED_DATA, InterruptTime) == 8, "Interrupt time");
        _Static_assert(__builtin_offsetof(KUSER_SHARED_DATA, SystemTime) == 0x14, "System time");
        ULONG64 ReadTime(void) { return SharedUserData->QpcFrequency; }
    """
    for triple in ("loongarch64-pc-windows-msvc", "loongarch64-w64-mingw32"):
        subprocess.run([compiler, f"--target={triple}", "-ffreestanding", "-fms-extensions", "-D_NTOSKRNL_",
                        "-D__LIBERNT__", "-DNTDDI_VERSION=0x0A000010", *(f"-isystem{path}" for path in includes),
                        "-x", "c", "-fsyntax-only", "-"], input=kernel, text=True, check=True)
        print(f"PASS {triple} kernel shared data and time headers")
    source = """
        #define WIN32_NO_STATUS
        #define NTOS_MODE_USER
        #include <windef.h>
        #include <ndk/mmfuncs.h>
        #include <ndk/psfuncs.h>
        #include <ndk/rtlfuncs.h>
        #include <libernt/dump.h>
        _Static_assert(PAGE_SHIFT == 12 && PAGE_SIZE == 4096, "Boot page size");
        _Static_assert(sizeof(DUMP_HEADER64) == 2 * PAGE_SIZE, "Native dump header");
        _Static_assert(sizeof(CONTEXT) == 0x520, "Invalid CONTEXT size");
        _Static_assert(__builtin_offsetof(CONTEXT, Tp) == 0x18, "Invalid thread pointer offset");
        _Static_assert(__builtin_offsetof(TEB, ThreadLocalStoragePointer) == 0x58, "Inconsistent TLS array offset");
        _Static_assert(__builtin_offsetof(TEB, ProcessEnvironmentBlock) == 0x60, "Inconsistent PEB offset");
        _Static_assert(__builtin_offsetof(PEB, ImageBaseAddress) == 0x10, "Inconsistent image base offset");
        _Static_assert(__builtin_offsetof(PEB, ProcessParameters) == 0x20, "Process parameters");
        _Static_assert(sizeof(RTL_USER_PROCESS_PARAMETERS) == 0x448, "Process parameter size");
        _Static_assert(__builtin_offsetof(RTL_USER_PROCESS_PARAMETERS, ImagePathName) == 0x60, "Image path");
        _Static_assert(__builtin_offsetof(RTL_USER_PROCESS_PARAMETERS, CommandLine) == 0x70, "Command line");
        void *Teb(void) { return NtCurrentTeb(); }
    """
    for triple in ("loongarch64-pc-windows-msvc", "loongarch64-w64-mingw32"):
        assembly = subprocess.check_output(
            [compiler, f"--target={triple}", "-ffreestanding", "-fms-extensions", "-O2",
             "-DNO_RTL_INLINES", "-D__LIBERNT__",
             "-DNTDDI_VERSION=0x0A000010", *(f"-isystem{path}" for path in includes),
             "-x", "c", "-S", "-", "-o", "-"], input=source, text=True)
        if "NtCurrentTeb" not in assembly or "$tp" in assembly:
            raise SystemExit(f"{triple} public headers must leave the TEB binding to the runtime")
        print(f"PASS {triple} user headers and external TEB lookup")


def check_native_objects(readobj, objects):
    expected = {"ldrinit.c": ("LdrpInit",), "ldrpe.c": ("LdrpSnapIAT",), "ldrapi.c": ("LdrGetProcedureAddress",),
                "heap.c": ("RtlCreateHeap", "RtlAllocateHeap", "RtlFreeHeap", "RtlGetUserInfoHeap"),
                "heapuser.c": ("RtlInitializeHeapManager", "RtlGetProcessHeaps"),
                "dynfntbl.c": ("RtlAddFunctionTable", "RtlDeleteFunctionTable", "RtlpLookupDynamicFunctionEntry"),
                "lookup.c": ("RtlLookupFunctionEntry", "RtlLookupFunctionTable"),
                "unwind.c": ("RtlpGetFunctionEndAddress", "RtlVirtualUnwind", "RtlVirtualUnwind2"),
                "dispatch.c": ("__C_specific_handler",), "entry_point.c": ("NtProcessStartup",),
                "smss.c": ("_main",), "smloop.c": ("SmpApiLoop",)}
    handlers = {"smss.c", "smloop.c", "ldrinit.c", "heap.c"}
    for obj in objects:
        path = Path(obj)
        name = path.stem
        fields = subprocess.check_output([readobj, "--file-headers", path], text=True)
        if "Machine: IMAGE_FILE_MACHINE_LOONGARCH64 (0x6264)" not in fields:
            raise SystemExit(f"Invalid native object machine in {path}")
        if name not in expected:
            continue
        symbols = subprocess.check_output([readobj, "--symbols", path], text=True)
        for symbol in expected.pop(name):
            if not re.search(rf"Name: {symbol}\n[^}}]*?Section: \.text", symbols):
                raise SystemExit(f"Missing native function {symbol} in {path}")
        if name in handlers:
            relocs = subprocess.check_output([readobj, "--relocations", path], text=True)
            if not re.search(r"\.xdata \{[^}]*?ADDR32NB __C_specific_handler ", relocs):
                raise SystemExit(f"Missing native SEH handler relocation in {path}")
    if expected:
        raise SystemExit(f"Missing native objects {sorted(expected)}")
    print(f"PASS {len(objects)} native loader, runtime, heap and Session Manager objects")


def check_partitions(disk):
    types = {"ebd0a0a2-b9e5-4433-87c0-68b6b72699c7": (2048, 65536), "c12a7328-f81f-11d2-ba4b-00a0c93ec93b": (67584, 32768)}
    with disk.open("rb") as image:
        image.seek(512)
        header = image.read(92)
        table, count, size = struct.unpack_from("<QII", header, 72)
        image.seek(table * 512)
        entries = [image.read(size) for _ in range(count)]
    found = [(str(uuid.UUID(bytes_le=e[:16])), struct.unpack_from("<QQ", e, 32)) for e in entries if any(e[:16])]
    if header[:8] != b"EFI PART" or [(t, (f, l - f + 1)) for t, (f, l) in found] != list(types.items()):
        raise SystemExit(f"Expected a basic data system volume then an EFI system partition, found {found}")
    print("PASS basic data system volume and EFI system partition")


def check_disk(readobj, disk, mtype):
    check_partitions(disk)
    for name, path, subsystem in (
            ("bootmgr.efi", "EFI/BOOT/BOOTLOONGARCH64.EFI", "EFI_APPLICATION"),
            ("winload.efi", "EFI/LiberNT/Boot/winload.efi", "EFI_APPLICATION"),
            ("ntoskrnl.exe", "LiberNT/System32/ntoskrnl.exe", "NATIVE"),
            ("hal.dll", "LiberNT/System32/hal.dll", "NATIVE"),
            ("smss.exe", "LiberNT/System32/smss.exe", "NATIVE")):
        binary = disk.with_name(name)
        offset = 34603008 if path.startswith("EFI/") else 1048576
        stored = subprocess.check_output([mtype, "-i", f"{disk}@@{offset}", "::/" + path])
        if stored != binary.read_bytes():
            raise SystemExit(f"{path} differs from the built image")
        headers = subprocess.check_output([readobj, "--file-headers", binary], text=True)
        for field in ("Machine: IMAGE_FILE_MACHINE_LOONGARCH64 (0x6264)", "Magic: 0x20B",
                      f"Subsystem: IMAGE_SUBSYSTEM_{subsystem} "):
            if field not in headers:
                raise SystemExit(f"{path} missing {field}")
        fields = ["ExceptionTableSize", "BaseRelocationTableSize"]
        if name == "smss.exe":
            fields.append("ResourceTableSize")
            imports = subprocess.check_output([readobj, "--coff-imports", binary], text=True)
            smss_symbols = set(re.findall(r"Symbol: (\S+)", imports))
            required = {"NtAlpcCreatePort", "NtAlpcSendWaitReceivePort", "RtlCreateUserProcess",
                        "NtTerminateProcess", "RtlAddMandatoryAce", "__C_specific_handler"}
            if ("IMAGE_FILE_DLL" in headers or imports.count("Import {") != 1 or
                    "Name: ntdll.dll" not in imports or not required <= smss_symbols):
                raise SystemExit(f"Invalid Session Manager image or imports, missing {required - smss_symbols}")
            print(f"PASS Session Manager links {len(smss_symbols)} native imports")
        if name != "hal.dll":
            fields.append("AddressOfEntryPoint")
        elif "IMAGE_FILE_DLL" not in headers or "AddressOfEntryPoint: 0x0" not in headers:
            raise SystemExit("Expected a no-entry HAL DLL")
        for field in fields:
            value = re.search(rf"{field}: (0x[0-9A-Fa-f]+)", headers)
            if not value or int(value[1], 16) == 0:
                raise SystemExit(f"{path} missing {field}")
        print(f"PASS {path}")
    for name, path in (("system", "config/SYSTEM"), ("c_1252.nls", "c_1252.nls"),
                       ("c_437.nls", "c_437.nls"), ("l_intl.nls", "l_intl.nls")):
        built = disk.parent / "bootloader" / name
        if name == "l_intl.nls":
            built = Path(__file__).resolve().parents[3] / "media" / "nls" / name
        stored = subprocess.check_output([mtype, "-i", f"{disk}@@1048576", "::/LiberNT/System32/" + path])
        if not stored or stored != built.read_bytes():
            raise SystemExit(f"Invalid SYSTEM or NLS file {path}")
        if name == "system":
            if stored[:4] != b"regf" or stored[4:8] != stored[8:12] or stored[4096:4100] != b"hbin":
                raise SystemExit("Invalid SYSTEM base block or dirty hive")
        elif name.startswith("c_") and struct.unpack_from("<H", stored, 2)[0] != int(name[2:-4]):
            raise SystemExit(f"Incorrect NLS code page in {name}")
        print(f"PASS {path}")
    native = disk.with_name("native.exe")
    stored = subprocess.check_output([mtype, "-i", f"{disk}@@1048576", "::/LiberNT/System32/native.exe"])
    if stored != native.read_bytes():
        raise SystemExit("Incorrect user-mode executable on disk")
    fields = subprocess.check_output([readobj, "--file-headers", "--sections", "--coff-imports", native], text=True)
    for field in ("Machine: IMAGE_FILE_MACHINE_LOONGARCH64 (0x6264)", "Magic: 0x20B",
                  "Subsystem: IMAGE_SUBSYSTEM_NATIVE ", "IMAGE_SCN_MEM_EXECUTE", "IMAGE_SCN_MEM_READ"):
        if field not in fields:
            raise SystemExit(f"User image missing {field}")
    routines = ("NtGetCurrentProcessorNumber", "NtQuerySystemTime", "NtQueryPerformanceCounter", "NtQuerySystemInformation",
                "NtAllocateVirtualMemory", "NtQueryVirtualMemory", "NtProtectVirtualMemory", "NtFreeVirtualMemory", "NtContinue",
                "RtlGetCurrentPeb", "RtlGetNtVersionNumbers", "RtlWalkFrameChain", "RtlWalkHeap", "RtlQueryHeapInformation", "NtTerminateProcess",
                "RtlAddAccessAllowedAce", "RtlAddMandatoryAce", "RtlAllocateAndInitializeSid", "RtlFreeSid",
                "RtlValidAcl", "RtlCreateUnicodeString", "strcmp", "memcmp",
                "RtlCreateEnvironment", "RtlDestroyEnvironment", "RtlSetEnvironmentVariable", "RtlQueryEnvironmentVariable_U",
                "RtlExpandEnvironmentStrings_U", "RtlCreateProcessParameters", "RtlDestroyProcessParameters",
                "RtlDosPathNameToNtPathName_U", "NtOpenKey", "NtQueryValueKey", "NtEnumerateValueKey", "NtClose",
                "RtlQueryRegistryValues", "NtOpenFile", "NtReadFile", "NtQueryInformationFile",
                "RtlCreateHeap", "RtlDestroyHeap", "RtlGetProcessHeaps", "RtlAllocateHeap", "RtlFreeHeap",
                "RtlSizeHeap", "RtlReAllocateHeap", "RtlInitializeCriticalSection", "RtlDeleteCriticalSection",
                "RtlEnterCriticalSection", "RtlTryEnterCriticalSection", "RtlLeaveCriticalSection",
                "RtlUnicodeStringToAnsiString", "RtlAnsiStringToUnicodeString", "RtlFreeAnsiString", "RtlFreeUnicodeString",
                "RtlNormalizeProcessParams", "RtlInitUnicodeString", "RtlAppendUnicodeToString", "RtlCaptureContext", "RtlVirtualUnwind2",
                "RtlAppendUnicodeStringToString", "RtlInitAnsiString", "RtlUnicodeStringToInteger",
                "RtlInitNlsTables", "RtlResetRtlTranslations", "RtlUpcaseUnicodeChar", "RtlEqualUnicodeString",
                "RtlCreateSecurityDescriptor", "RtlSetDaclSecurityDescriptor", "RtlSetSaclSecurityDescriptor",
                "__C_specific_handler", "RtlValidSid", "RtlInitializeSid", "RtlLengthSid", "RtlCreateAcl", "RtlGetAce",
                "sprintf", "_swprintf", "_vsnprintf", "_vsnwprintf",
                "RtlCompareUnicodeString", "RtlPrefixUnicodeString",
                "_stricmp", "_wcsicmp", "_wcsupr", "memcpy", "memset", "wcscpy", "wcslen", "wcsstr")
    writable = [s for s in fields.split("Section {")[1:] if "IMAGE_SCN_MEM_WRITE" in s]
    if (len(writable) != 1 or "Name: .data " not in writable[0] or "IMAGE_SCN_MEM_EXECUTE" in writable[0] or
            "IMAGE_FILE_DLL" in fields or fields.count("Import {") != 1 or
            "Name: ntdll.dll" not in fields or any(f"Symbol: {s} " not in fields for s in routines)):
        raise SystemExit("Missing native processor, PEB, version or process parameter imports")
    ntdll = disk.with_name("ntdll.dll")
    stored = subprocess.check_output([mtype, "-i", f"{disk}@@1048576", "::/LiberNT/System32/ntdll.dll"])
    if stored != ntdll.read_bytes():
        raise SystemExit("Incorrect user-mode library on disk")
    fields = subprocess.check_output([readobj, "--file-headers", "--sections", "--coff-exports", "--coff-imports", ntdll], text=True)
    writable = [s for s in fields.split("Section {")[1:] if "IMAGE_SCN_MEM_WRITE" in s]
    if (len(writable) != 1 or "Name: .data " not in writable[0] or
            "IMAGE_SCN_MEM_EXECUTE" in writable[0] or "Import {" in fields):
        raise SystemExit("Expected a single non-executable data section and no imports in the native library")
    for field in ("Machine: IMAGE_FILE_MACHINE_LOONGARCH64 (0x6264)", "Magic: 0x20B", "IMAGE_FILE_DLL",
                  "Subsystem: IMAGE_SUBSYSTEM_NATIVE ", "IMAGE_SCN_MEM_EXECUTE", "IMAGE_SCN_MEM_READ",
                  *(f"Name: Zw{s[2:]}" for s in routines if s.startswith("Nt")),
                  "Name: RtlVirtualUnwind", "Name: KiUserExceptionDispatcher", *(f"Name: {s}" for s in routines)):
        if field not in fields:
            raise SystemExit(f"ntdll.dll missing {field}")
    exports = set(re.findall(r"^  Name: (\S+)$", fields, re.M))
    missing = smss_symbols - exports
    print("PASS native.exe and ntdll.dll")
    print(f"Session Manager still needs {len(missing)} of {len(smss_symbols)} NTDLL imports")
    for name, dependency, symbols in (
            ("ntoskrnl.exe", "hal.dll", ["HalInitSystem", "KeQueryPerformanceCounter", "HalQueryRealTimeClock", "KeStallExecutionProcessor"]),
            ("hal.dll", "ntoskrnl.exe", ["DbgPrint", "RtlTimeFieldsToTime", "RtlTimeToTimeFields"])):
        imports = subprocess.check_output([readobj, "--coff-imports", disk.with_name(name)], text=True)
        if f"Name: {dependency}" not in imports or any(f"Symbol: {s} " not in imports for s in symbols):
            raise SystemExit(f"Missing imports in {name} from {dependency}")
    print("PASS native kernel and HAL imports")


def read_fat_entry(disk, first_lba, path):
    with disk.open("rb") as image:
        base = first_lba * 512
        image.seek(base)
        boot = image.read(512)
        sector, cluster_sectors, reserved, fats, roots, _, _, fat_sectors = struct.unpack_from("<HBHBHHBH", boot, 11)
        root = base + (reserved + fats * fat_sectors) * sector
        data = root + roots * 32
        cluster = None
        for part in path.upper().split("/"):
            if cluster is None:
                image.seek(root)
                block = image.read(roots * 32)
            else:
                block = bytearray()
                while cluster < 0xFFF8:
                    image.seek(data + (cluster - 2) * cluster_sectors * sector)
                    block += image.read(cluster_sectors * sector)
                    image.seek(base + reserved * sector + 2 * cluster)
                    cluster, = struct.unpack("<H", image.read(2))
            for offset in range(0, len(block), 32):
                entry = bytes(block[offset:offset + 32])
                if not entry[0]:
                    raise SystemExit(f"Missing FAT entry {path}")
                name = entry[:8].decode("ascii").rstrip() + ("." + entry[8:11].decode("ascii").rstrip()
                                                             if entry[8:11].strip() else "")
                if entry[0] != 0xE5 and not entry[11] & 0x08 and name == part:
                    break
            else:
                raise SystemExit(f"Missing FAT entry {path}")
            cluster, = struct.unpack_from("<H", entry, 26)
    return entry


def fat_system_time(date, time=0, tenths=0):
    second = (time & 31) * 2 + tenths // 100
    try:
        stamp = datetime.datetime(1980 + (date >> 9), (date >> 5) & 15, date & 31, time >> 11, (time >> 5) & 63,
                                  0 if second > 59 else second, tenths % 100 * 10_000)
    except ValueError:
        return 0
    return (stamp - datetime.datetime(1601, 1, 1)) // datetime.timedelta(microseconds=1) * 10


def check_attributes(disk, first_lba, attributes):
    entry = read_fat_entry(disk, first_lba, "LiberNT/System32/smss.exe")
    attribute, tenths, created_time, created_date, accessed_date = struct.unpack_from("<BxBHHH", entry, 11)
    written_time, written_date = struct.unpack_from("<HH", entry, 22)
    january_1980 = 1 << 5 | 1
    direct_queries, direct_found = 9, 3
    # Three hits, then a miss in each PATH directory and each default
    # library directory (System32 prepended to the four hive entries).
    parser_queries, parser_found = 3 + 4 + 5, 3
    expected = [direct_queries + parser_queries, direct_found + parser_found, attribute & 0x3F or 0x80,
                fat_system_time(created_date, created_time, tenths) if created_date else fat_system_time(january_1980),
                fat_system_time(accessed_date or january_1980), fat_system_time(written_date, written_time), 0]
    if attributes != expected:
        raise SystemExit(f"Incorrect attribute queries or Session Manager file times {attributes} != {expected}")


def boot_events(text):
    if any(error in text for error in ("LA64 ERROR", "Exception Type", "CPU Exception")):
        raise SystemExit("Boot reported an error")
    return [line for line in text.splitlines() if line.startswith("LA64 ")]


def map_native_image(binary):
    pe = struct.unpack_from("<I", binary, 60)[0]
    machine, count = struct.unpack_from("<HH", binary, pe + 4)
    optional = pe + 24
    sections = optional + struct.unpack_from("<H", binary, pe + 20)[0]
    entry = struct.unpack_from("<I", binary, optional + 16)[0]
    base = struct.unpack_from("<Q", binary, optional + 24)[0]
    size, headers = struct.unpack_from("<II", binary, optional + 56)
    if machine != 0x6264 or not 0 < headers <= len(binary) or not headers <= size <= 0x10000000:
        raise SystemExit("Invalid native image header")
    image = bytearray(size)
    image[:headers] = binary[:headers]
    writable = 0
    for index in range(count):
        offset = sections + index * 40
        length, start, raw, source = struct.unpack_from("<IIII", binary, offset + 8)
        flags = struct.unpack_from("<I", binary, offset + 36)[0]
        if start < headers or start + length > size or source + raw > len(binary):
            raise SystemExit("Invalid native image section")
        if flags & 0x80000000:
            writable += (length + 4095) // 4096
        copied = min(raw, length) if source else 0
        image[start:start + copied] = binary[source:source + copied]
    return image, base, base + entry, writable


def check_smss_image(binary, observed, file_io):
    image, base, entry, writable = map_native_image(binary)
    if not writable or observed[:5] != [base, entry, len(image), zlib.crc32(image), writable]:
        raise SystemExit("Incorrect Session Manager mapping or copy-on-write result")
    optional = struct.unpack_from("<I", image, 60)[0] + 24
    count, = struct.unpack_from("<H", image, optional - 18)
    sections = optional + struct.unpack_from("<H", image, optional - 4)[0]
    reads = [struct.unpack_from("<I", image, optional + 60)[0]]
    for index in range(count):
        virtual, _, raw = struct.unpack_from("<III", image, sections + 40 * index + 8)
        reads.append(min(virtual, raw))
    if file_io != [sum((size + 4095) // 4096 for size in reads), sum(reads), reads[0] - 1]:
        raise SystemExit("Incorrect demand reads from Session Manager file sections")
    table, size = struct.unpack_from("<II", image, optional + 112 + 3 * 8)
    if not size or size % 8 or table + size > len(image):
        raise SystemExit("Invalid Session Manager exception directory")
    handlers = []
    startup = 0
    previous = 0
    for start, rva in struct.iter_unpack("<II", image[table:table + size]):
        if start < previous or not rva or rva % 4 or rva > len(image) - 4:
            raise SystemExit("Invalid Session Manager function record")
        header = struct.unpack_from("<I", image, rva)[0]
        previous = start + (header & 0x3ffff) * 4
        if previous <= start or previous > len(image) or header & 0xc0000:
            raise SystemExit("Invalid Session Manager function length or version")
        if start == entry - base:
            startup = base + previous
        if not header & (1 << 20):
            continue
        scopes, words = (header >> 22) & 31, header >> 27
        offset = rva + 4
        if not words and not scopes:
            scopes, words = struct.unpack_from("<HB", image, offset)
            offset += 4
        offset += 4 * (words + (0 if header & (1 << 21) else scopes))
        if offset > len(image) - 4:
            raise SystemExit("Truncated Session Manager exception handler")
        handlers.append(struct.unpack_from("<I", image, offset)[0])
    if not startup or len(set(handlers)) != 1 or observed[5:] != [size // 8, startup, len(handlers), base + handlers[0]]:
        raise SystemExit("Incorrect Session Manager runtime function lookup")
    handler = handlers[0]
    if handler > len(image) - 12 or handler % 4:
        raise SystemExit("Invalid Session Manager exception import thunk")
    page, load, jump = struct.unpack_from("<III", image, handler)
    if page & 0xfe00001f != 0x1a000013 or load & 0xffc003ff != 0x28c00273 or jump != 0x4c000260:
        raise SystemExit("Expected the LoongArch64 linker import thunk")
    hi = ((page >> 5) & 0xfffff) - ((page & 0x1000000) >> 4)
    lo = ((load >> 10) & 0xfff) - ((load & 0x200000) >> 9)
    slot = (handler & ~4095) + (hi << 12) + lo
    iat, length = struct.unpack_from("<II", image, optional + 112 + 12 * 8)
    if slot % 8 or not iat <= slot <= iat + length - 8 or slot > len(image) - 8:
        raise SystemExit("Handler thunk points outside the Session Manager import table")
    name = struct.unpack_from("<Q", image, slot)[0]
    if not image.startswith(b"__C_specific_handler\0", name + 2):
        raise SystemExit("Incorrect Session Manager exception handler import")


def check_binding(dll, native, routines, delta, iat, iat_bytes, observed, file_io):
    image, base, _, _ = map_native_image(dll)
    optional = struct.unpack_from("<I", image, 60)[0] + 24
    struct.pack_into("<Q", image, optional + 24, base + delta)
    block, size = struct.unpack_from("<II", image, optional + 112 + 5 * 8)
    end = block + size
    if not size or end > len(image):
        raise SystemExit("Missing DLL relocations")
    while block < end:
        page, length = struct.unpack_from("<II", image, block)
        if length < 8 or length % 4 or block + length > end:
            raise SystemExit("Malformed DLL relocation block")
        for (entry,) in struct.iter_unpack("<H", image[block + 8:block + length]):
            if not entry >> 12:
                continue
            target = page + (entry & 4095)
            if entry >> 12 != 10 or target > len(image) - 8:
                raise SystemExit("Expected a DIR64 relocation in the DLL")
            value, = struct.unpack_from("<Q", image, target)
            struct.pack_into("<Q", image, target, value + delta)
        block += length

    sections = optional + struct.unpack_from("<H", image, optional - 4)[0]
    reads = [struct.unpack_from("<I", image, optional + 60)[0]]
    crc = zlib.crc32(image[:4096])
    for index in range(struct.unpack_from("<H", image, optional - 18)[0]):
        section = sections + index * 40
        length, start, raw = struct.unpack_from("<III", image, section + 8)
        reads.append(min(length, raw))
        if not struct.unpack_from("<I", image, section + 36)[0] & 0x82000000:
            crc = zlib.crc32(image[start:start + ((length + 4095) & ~4095)], crc)
    if file_io != [sum((size + 4095) // 4096 for size in reads), sum(reads)]:
        raise SystemExit("Incorrect DLL reads from the boot volume")
    exe, _, _, _ = map_native_image(native)
    bound = bytearray(iat_bytes)
    if iat_bytes < 16 or iat_bytes % 8 or any(exe[iat + iat_bytes - 8:iat + iat_bytes]):
        raise SystemExit("Malformed native import table")
    for slot in range(0, iat_bytes - 8, 8):
        name = struct.unpack_from("<Q", exe, iat + slot)[0] + 2
        symbol = exe[name:exe.index(0, name)].decode("ascii")
        struct.pack_into("<Q", bound, slot, routines[symbol])
    if observed != [crc, zlib.crc32(bound)]:
        raise SystemExit("Incorrect relocated DLL pages or resolved native imports")


def check_catch(binary, pc, landing, expected_start=None, expected_handler=None, delta=0):
    image, base, _, _ = map_native_image(binary)
    base += delta
    optional = struct.unpack_from("<I", binary, 60)[0] + 24
    table, size = struct.unpack_from("<II", binary, optional + 112 + 3 * 8)
    if (pc | landing) & 3 or not size or size % 8 or table + size > len(image):
        raise SystemExit("Invalid fault address or exception table")
    for start, rva in struct.iter_unpack("<II", image[table:table + size]):
        if not rva or rva % 4 or rva > len(image) - 4:
            raise SystemExit("Invalid unwind record address")
        header = struct.unpack_from("<I", image, rva)[0]
        end = start + (header & 0x3ffff) * 4
        if not start <= pc - base < end:
            continue
        if expected_start is not None and base + start != expected_start:
            raise SystemExit("Unexpected faulting function")
        if not header & (1 << 20) or not start <= landing - base < end <= len(image):
            raise SystemExit("Landing pad outside the faulting function")
        scopes, words = (header >> 22) & 31, header >> 27
        offset = rva + 4
        if not words and not scopes:
            scopes, words = struct.unpack_from("<HB", image, offset)
            offset += 4
        offset += 4 * (words + (0 if header & (1 << 21) else scopes))
        if offset > len(image) - 24:
            raise SystemExit("Truncated C scope table")
        handler, count, begin, finish, filter_rva, jump = struct.unpack_from("<6I", image, offset)
        if expected_handler is not None and base + handler != expected_handler:
            raise SystemExit("Unexpected C handler")
        if (count != 1 or filter_rva != 1 or jump + base != landing or
                not start <= begin <= pc - base < finish <= end):
            raise SystemExit("Fault or resume PC disagrees with compiler C scope data")
        return
    raise SystemExit("No exception record covers the fault")


def check_startup(binary, optional, caller, length):
    image, base, entry, _ = map_native_image(binary)
    if caller % 4 or not entry < caller < base + len(image):
        raise SystemExit("Invalid exit call address")
    instruction = struct.unpack_from("<I", image, caller - base - 4)[0]
    if instruction & 0xfffffc1f != 0x4c000001:
        raise SystemExit("Missing call through the process termination import")
    table, size = struct.unpack_from("<II", binary, optional + 112 + 3 * 8)
    for start, rva in struct.iter_unpack("<II", image[table:table + size]):
        instructions = struct.unpack_from("<I", image, rva)[0] & 0x3ffff
        if start < caller - base < start + instructions * 4 and instructions * 4 == length:
            return
    raise SystemExit("Caller does not match the shared native startup function")


def check_unwind(binary, optional, control, caller, resumes, resume_pc):
    image, base, entry, _ = map_native_image(binary)
    if not entry < caller < control < base + len(image) or (caller | control) & 3:
        raise SystemExit("Invalid unwind result")
    if resumes != 3 or not caller < resume_pc < control or resume_pc % 4:
        raise SystemExit("Invalid user-mode continuation")
    if struct.unpack_from("<I", image, resume_pc - base - 8)[0] & 0xfc000000 != 0x54000000:
        raise SystemExit("Missing call to the continuation service")
    call = caller - base - 4
    instruction = struct.unpack_from("<I", image, call)[0]
    if instruction & 0xfc000000 != 0x54000000:
        raise SystemExit("Expected a direct call before the recovered return address")
    displacement = ((instruction & 1023) << 16) | ((instruction >> 10) & 65535)
    target = call + 4 * (displacement - ((displacement >> 25) << 26))
    table, size = struct.unpack_from("<II", binary, optional + 112 + 3 * 8)
    if not size or size % 8 or table + size > len(image):
        raise SystemExit("Invalid LoongArch64 exception directory")
    for start, rva in struct.iter_unpack("<II", image[table:table + size]):
        if start == target and not rva % 4 and 0 < rva <= len(image) - 4:
            length = struct.unpack_from("<I", image, rva)[0] & 0x3ffff
            if start < control - base < start + length * 4:
                return
    raise SystemExit("Recovered caller does not call the function that captured the context")


def check_log(text, build):
    events = boot_events(text)
    number = r"(0x[0-9A-F]{16})"
    expected = (
        rf"LA64 bootmgr LiberNT base={number}",
        re.escape(r"LA64 StartImage \EFI\LiberNT\Boot\winload.efi"),
        rf"LA64 winload LiberNT base={number}",
        rf"LA64 firmware tables ACPI={number} FDT={number}",
        rf"LA64 memory map descriptors={number} free pages={number}",
        rf"LA64 loader memory pages={number} CPUCFG1={number} PRCFG2={number}",
        "LA64 SPCR UART ready",
        rf"LA64 kernel mapped base={number} entry={number} stack={number} tables={number}",
        "LA64 boot services exited",
        rf"LA64 KiSystemStartup base={number} stack={number}",
        rf"LA64 processor block pcr={number} save0={number} self={number} prcb={number} cpu={number} irql={number}",
        rf"LA64 kernel memory descriptors={number} free pages={number}",
        rf"LA64 HAL base={number} frequency={number} counter={number}",
        rf"LA64 timer vector={number} interrupts={number} period={number}",
        rf"LA64 kernel framebuffer width={number} height={number} stride={number}",
        "LA64 framebuffer readback restored",
        rf"LA64 SYSTEM bytes={number} ANSI={number} OEM={number} uppercase={number}",
        rf"LA64 NVS frames={number} storage={number} available={number} PGDH={number} PGDL={number}",
        rf"LA64 NVS adopted={number} regions={number} populated={number} session={number} limit={number}",
        rf"LA64 system PTEs={number} pages={number} paths={number} alias={number}",
        rf"LA64 resident pool base={number} bytes={number} heap={number}",
        rf"LA64 process count={number} prototype={number} resident={number} shares={number} directories={number}",
        "LA64 user root installed",
        rf"LA64 kernel stack guard={number} top={number} sp={number}",
        rf"LA64 EFI GetTime={number} system time={number} weekday={number}",
        "LA64 runtime clock ready",
        rf"LA64 PLV3 syscall={number} readonly={number} NX={number} privileged={number} unmapped={number}",
        rf"LA64 large page block={number} physical={number} half={number} stores={number} protected={number}",
        rf"LA64 global page kernelva={number} backing={number}",
        rf"LA64 virtio capacity={number} queue={number} dmaPages={number}",
        rf"LA64 user NLS ansi={number} oem={number} unicode={number} size={number} checksum={number}",
        rf"LA64 user timer mode={number} start={number} sync={number} current={number} elapsed={number} updated={number}",
        rf"LA64 LFH frontEnd={number} frontReserve={number} frontCommit={number} frontBytes={number} frontPages={number}",
        rf"LA64 process heap={number} reserveBytes={number} commitBytes={number} heapPages={number} freedPages={number}",
        rf"LA64 file opens={number} closes={number} info={number} reads={number} readBytes={number} readCrc={number}",
        rf"LA64 file attributes queries={number} found={number} first={number} created={number} accessed={number} "
        rf"written={number} changed={number}",
        rf"LA64 SYSTEM opened={number} queries={number} enumerated={number} closed={number}",
        rf"LA64 page faults fetch={number} library={number} load={number} store={number} denied={number}",
        rf"LA64 virtual memory images={number} private={number} demand={number} views={number} execopies={number} dllcopies={number} exePages={number} dllPages={number}",
        rf"LA64 native entry={number} processor={number} invalid={number}",
        rf"LA64 native exitPc={number} exitCaller={number} exitStatus={number} envBytes={number}",
        rf"LA64 shared build={number} processors={number} frequency={number} time={number} readonly={number}",
        rf"LA64 ntdll base={number} syscall={number}",
        rf"LA64 user stack bottom={number} committed={number} top={number} sp={number} grown={number} guards={number}",
        rf"LA64 user TEB={number} PEB={number} image={number} major={number} minor={number} build={number}",
        rf"LA64 user parameters={number} flags={number} pathbytes={number} commandbytes={number} checked={number}",
        rf"LA64 user unwind control={number} caller={number} resumes={number} resumePc={number}",
        rf"LA64 user SEH dispatcher={number} readPc={number} readCatch={number} writePc={number} writeCatch={number}",
        rf"LA64 user clocks before={number} system={number} after={number} hertz={number}",
        rf"LA64 user VM vmrelease={number} increment={number} physicalPages={number} lowest={number} highest={number}",
        rf"LA64 user context={number} pc={number} savedsp={number} fcc={number} fcsr={number} f31={number}",
        rf"LA64 binding dllCrc={number} iatCrc={number}",
        rf"LA64 user teardown available={number}",
        rf"LA64 native disk exeReads={number} exeBytes={number} dllReads={number} dllBytes={number}",
        rf"LA64 boot disk firstLba={number} sectors={number} smssBytes={number} smssCrc={number}",
        rf"LA64 SMSS mapped={number} entry={number} length={number} crc={number} copies={number} "
        rf"functions={number} startupEnd={number} handlers={number} thunk={number}",
        rf"LA64 SMSS pageReads={number} fileBytes={number} shortRead={number}",
        "LA64 boot disk released",
        rf"LA64 session switch first={number} second={number} userva={number} sessionva={number} switches={number}",
        rf"LA64 session teardown remaining={number} recovered={number} PGDH={number} PGDL={number}",
        rf"LA64 pool allocations={number} frees={number} live={number} failures={number}",
        "LA64 user mappings released",
    )
    if len(events) != len(expected):
        raise SystemExit(f"Expected {len(expected)} boot stages, saw {len(events)}")
    values = []
    for line, pattern in zip(events, expected):
        match = re.fullmatch(pattern, line)
        if not match:
            raise SystemExit(f"Unexpected boot stage {line!r}, expected {pattern!r}")
        if match.groups():
            values.append([int(value, 16) for value in match.groups()])
    ((manager,), (loader,), (acpi, fdt), (descriptors, pages), (span, config, sizes),
     (kernel, entry, stack, loader_tables), (actual, actual_stack), (pcr, save0, pcr_self, prcb, cpu, irql), (count, free),
     (hal, frequency, ticks), (vector, interrupts, period), (width, height, stride), (size, ansi, oem, upper),
     (frames, storage, available, pgdh, pgdl), (adopted, regions, populated, session, limit),
     (ptes, capacity, paths, alias), (pool, pool_bytes, heap), process, (guard, ktop, ksp), (rtc, time, weekday),
     exceptions, (block, physical, half, stores, protected), (kernelva, backing), (sectors, queue, dma), nls, (mode, start, sync, current, elapsed, updated),
     front_end, user_heap, user_io, attributes, (opened, queries, enumerated, closed), faults, memory, services, termination, shared, exports, user_stack, environment,
     (params, parameter_flags, pathbytes, commandbytes, checked), unwind, seh, clocks, basic, captured, binding, (released,), native_io, boot_disk, smss, file_io,
     (first, second, userva, sessionva, switches), teardown, (allocations, frees, live, failures)) = values
    file = (build / "smss.exe").read_bytes()
    with (build / "LiberNT.img").open("rb") as disk:
        disk.seek(512)
        header = disk.read(512)
        table, = struct.unpack_from("<Q", header, 72)
        disk.seek(table * 512 + 32)
        first_lba, last_lba = struct.unpack("<QQ", disk.read(16))
    if sectors * 512 != (build / "LiberNT.img").stat().st_size or dma != 3 or queue != 128:
        raise SystemExit("Incorrect VirtIO capacity, queue size or DMA reservation")
    chunks = (len(file) + 4096) // 4097
    stream = file + file[-8:] + file[:2]
    if user_io != [2, 2, chunks + 10, chunks + 3, len(stream), zlib.crc32(stream)]:
        raise SystemExit("Incorrect user file positions, read data or handle lifetime")
    if boot_disk != [first_lba, last_lba - first_lba + 1, len(file), zlib.crc32(file)]:
        raise SystemExit("Incorrect GPT bounds or Session Manager bytes read through vioblk")
    check_attributes(build / "LiberNT.img", first_lba, attributes)
    if process != [1, 1, 1, 2, 3]:
        raise SystemExit("Incorrect process or shared page ownership")
    if exceptions != [11, 4, 6, 7, 2]:
        raise SystemExit("Incorrect user exception reasons")
    if (half != 1 << 20 or not sizes & half or stores != 4 or protected != 4 or
            not 0 < block < 1 << 47 or not 0 < physical < span * 4096 or
            block % (2 * half) or physical % (2 * half)):
        raise SystemExit("Incorrect large page translation or protection")
    if (kernelva < 0xffff800000000000 or kernelva % (2 * half) or
            not 0 < backing <= span * 4096 - 2 * half or backing % (2 * half)):
        raise SystemExit("Incorrect global large page mapping")
    language = Path(__file__).resolve().parents[3] / "media/nls/l_intl.nls"
    data = bytearray()
    tables = []
    for path in (build / "bootloader/c_1252.nls", build / "bootloader/c_437.nls", language):
        tables.append(nls[0] + len(data))
        data.extend(path.read_bytes())
        data.extend(bytes(-len(data) % 4096))
    if (nls[0] < 0x10000 or nls[0] % 0x10000 or nls[0] + len(data) > 1 << 47 or
            nls != [*tables, len(data), zlib.crc32(data)]):
        raise SystemExit("Incorrect user language tables, padding or PEB pointers")
    native = (build / "native.exe").read_bytes()
    optional = struct.unpack_from("<I", native, 60)[0] + 24
    check_unwind(native, optional, *unwind)
    exit_pc, exit_caller, exit_status, env_bytes = termination
    if exit_status or env_bytes != len("LIBERNT_TEST=LA64\0\0".encode("utf-16le")):
        raise SystemExit("Native argument, environment or runtime test failed")
    check_startup(native, optional, exit_caller, smss[6] - smss[1])
    native_base = struct.unpack_from("<Q", native, optional + 24)[0]
    native_entry = native_base + struct.unpack_from("<I", native, optional + 16)[0]
    native_pages = struct.unpack_from("<I", native, optional + 56)[0] // 4096
    sections = optional + struct.unpack_from("<H", native, optional - 4)[0]
    disk_reads = [struct.unpack_from("<I", native, optional + 60)[0]]
    for index in range(struct.unpack_from("<H", native, optional - 18)[0]):
        section = sections + index * 40
        virtual, _, raw = struct.unpack_from("<III", native, section + 8)
        if struct.unpack_from("<I", native, section + 36)[0] & 0x02000000:
            native_pages -= (virtual + 4095) // 4096
        else:
            disk_reads.append(min(virtual, raw))
    if native_io[:2] != [sum((size + 4095) // 4096 for size in disk_reads), sum(disk_reads)]:
        raise SystemExit("Incorrect native image demand reads")
    iat, iat_bytes = struct.unpack_from("<II", native, optional + 112 + 12 * 8)
    reserve, commit = struct.unpack_from("<QQ", native, optional + 72)
    if services != [native_entry, 0, 0xC000001C]:
        raise SystemExit("Incorrect native image entry point or system service results")
    if mode != 7 or not ticks <= start < sync < current or frequency != 100_000_000:
        raise SystemExit("Incorrect user timer interrupt mode or counter order")
    if elapsed != (current - start) * 10_000_000 // frequency or not elapsed:
        raise SystemExit("Incorrect interrupt time")
    if updated != time + (current - sync) * 10_000_000 // frequency or updated <= time:
        raise SystemExit("Incorrect system time update")
    if shared != [26100, 1, frequency, updated, 4]:
        raise SystemExit("Incorrect user shared data or write protection")
    released_vm, increment, physical_pages, lowest, highest = basic
    if period != frequency // 64 // 4 * 4 or current - sync < period or increment != period * 10_000_000 // frequency:
        raise SystemExit("Incorrect timer period or time increment")
    if not 0 <= lowest <= highest < frames or not free <= physical_pages <= highest - lowest + 1:
        raise SystemExit("Incorrect physical memory limits in SystemBasicInformation")
    top = (1 << 47) - 0x10000
    if released_vm < 0x10000 or released_vm >= top or released_vm % 0x10000:
        raise SystemExit("Incorrect user allocation address")
    before, system_time, after, hertz = clocks
    if not current <= before <= after or system_time != updated or hertz != frequency:
        raise SystemExit("Native clock queries disagree with the HAL or shared data")
    dll = (build / "ntdll.dll").read_bytes()
    optional = struct.unpack_from("<I", dll, 60)[0] + 24
    delta = 0x10000
    dll_base = struct.unpack_from("<Q", dll, optional + 24)[0] + delta
    export = struct.unpack_from("<I", dll, optional + 112)[0]
    section_count = struct.unpack_from("<H", dll, optional - 18)[0]
    sections = optional + struct.unpack_from("<H", dll, optional - 4)[0]

    def offset(rva):
        for i in range(section_count):
            start, size, raw = struct.unpack_from("<III", dll, sections + i * 40 + 12)
            if start <= rva < start + size:
                return raw + rva - start
        raise SystemExit(f"Invalid ntdll RVA {rva:#x}")

    names, functions, table, ordinals = struct.unpack_from("<IIII", dll, offset(export) + 24)
    dll_pages = struct.unpack_from("<I", dll, optional + 56)[0] // 4096
    routines = {}
    for i in range(names):
        name = struct.unpack_from("<I", dll, offset(table) + 4 * i)[0]
        ordinal = struct.unpack_from("<H", dll, offset(ordinals) + 2 * i)[0]
        rva = struct.unpack_from("<I", dll, offset(functions) + 4 * ordinal)[0]
        index = offset(name)
        routines[dll[index:dll.index(b"\0", index)].decode("ascii")] = dll_base + rva
    check_binding(dll, native, routines, delta, iat, iat_bytes, binding, native_io[2:])
    if exports != [dll_base, routines["NtGetCurrentProcessorNumber"]]:
        raise SystemExit("The syscall did not execute at the exported NTDLL entry point")
    dispatcher, read_pc, read_catch, write_pc, write_catch = seh
    if exit_pc != routines["NtTerminateProcess"]:
        raise SystemExit("The native process did not exit via NtTerminateProcess")
    if dispatcher != routines["KiUserExceptionDispatcher"]:
        raise SystemExit("Wrong NTDLL dispatcher")
    check_catch(dll, read_pc, read_catch, routines["RtlValidSid"], routines["__C_specific_handler"], delta)
    check_catch(native, write_pc, write_catch)
    heap_base, heap_reserve, heap_commit, heap_pages, released_pages = user_heap
    pe_heap, initial_heap = struct.unpack_from("<QQ", native, struct.unpack_from("<I", native, 60)[0] + 24 + 88)
    if (heap_base % 65536 or not 0x10000 <= heap_base < top - reserve or heap_reserve != pe_heap or
            not initial_heap <= heap_commit < heap_reserve or heap_commit % 4096 or
            not 2 <= heap_pages <= heap_commit // 4096 or released_pages < 4):
        raise SystemExit("Incorrect heap reservation, growth or page accounting")
    front_base, front_reserve, front_commit, front_bytes, front_pages = front_end
    if (front_base % 65536 or not 0x10000 <= front_base < top - reserve or front_reserve % 4096 or
            not (front_base + front_reserve <= heap_base or heap_base + heap_reserve <= front_base) or
            not 0 < front_bytes <= front_commit < front_reserve or front_commit - front_bytes >= 4096 or
            front_pages * 4096 != front_commit):
        raise SystemExit("Incorrect low-fragmentation heap region")
    if opened != 10 or closed != opened or queries != 8 or enumerated < 22:
        raise SystemExit("Incorrect SYSTEM key lifetime, query or enumeration counts")
    images, private, demand, views, exe_copies, dll_copies, exe_resident, dll_resident = memory
    if (images != exe_resident + dll_resident or exe_resident != native_pages or
            not 2 <= dll_resident <= dll_pages or (private, demand, views, exe_copies, dll_copies) !=
            (10, 8 + released_pages + heap_pages + front_pages, 8, 1, 1)):
        raise SystemExit("Incorrect image faults or private memory accounting")
    fetch, library, load, store, denied = faults
    if (fetch != native_entry or library != exports[1] or store != top - 240 or denied != 0xC0000005 or
            not native_base + iat <= load < native_base + iat + iat_bytes - 8 or load % 8):
        raise SystemExit("Incorrect user fault addresses or shared-page write result")
    exit_sp = user_stack[3]
    if (user_stack != [top - reserve, top - commit, top, exit_sp, top - commit - 3 * 4096, 2] or
            exit_sp % 16 or not user_stack[4] <= exit_sp < top - 240 - 0x520):
        raise SystemExit("Incorrect user stack reservation or hardware SP")
    context, pc, savedsp, fcc, fcsr, f31 = captured
    if (context != 0x800007 or pc % 4 or not native_entry < pc < native_base + iat or
            savedsp != top - 240 - 0x520 or fcc != 0x0100010001000100 or fcsr != 0x100 or f31 != 0x11f):
        raise SystemExit("Incorrect scalar register capture")
    teb, peb, app, major, minor, build_number = environment
    path = r"\SystemRoot\System32\native.exe"
    if (params in (teb, peb) or params % 4096 or not 0x10000 <= params < top - reserve or
            parameter_flags != 1 or pathbytes != len(path.encode("utf-16le")) or
            commandbytes != len((path + " /test").encode("utf-16le")) or checked != 1):
        raise SystemExit("Incorrect process parameters or user-mode RTL result")
    if (teb == peb or any(a % 4096 or a < 0x10000 or a >= top - reserve for a in (teb, peb))
            or app != native_base or (major, minor, build_number) != (10, 0, 26100)):
        raise SystemExit("Incorrect user environment or NTDLL version results")
    if (first == second or switches != 4 or
            any(not root or root in (pgdh, pgdl) or root % 4096 or root >= frames * 4096 for root in (first, second)) or
            userva != 0x10000 or sessionva != session):
        raise SystemExit("Incorrect session or process switch")
    if teardown != [1, available, pgdh, pgdl]:
        raise SystemExit("Session teardown did not restore the boot address space")
    if released + dma != available:
        raise SystemExit("User page leak")
    check_smss_image(file, smss, file_io)
    if weekday != (time // 864_000_000_000 + 1) % 7:
        raise SystemExit("Incorrect RTC weekday")
    if rtc < 0xFFFF800000000000 or rtc % 4 or not 0 < time < (1 << 63):
        raise SystemExit("Incorrect virtual runtime clock")
    directory_span = 1 << 39
    if not adopted or adopted + 1 != loader_tables or adopted >= frames:
        raise SystemExit("NVS did not adopt all loader page tables")
    if regions != 5 or populated + regions - 2 != 256:
        raise SystemExit("Incorrect NVS kernel directory reservations")
    if session != 0xFFFF800000000000 + directory_span or limit != session + directory_span - 1:
        raise SystemExit("Incorrect session address range")
    if pgdh == pgdl or any(not p or p % 4096 or p >= frames * 4096 for p in (pgdh, pgdl)):
        raise SystemExit("Invalid kernel or user root")
    if size != (build / "bootloader" / "system").stat().st_size or (ansi, oem, upper) != (1252, 437, 0xC9):
        raise SystemExit("Incorrect SYSTEM, code pages or Unicode mapping")
    image = (build / "ntoskrnl.exe").read_bytes()
    optional = struct.unpack_from("<I", image, 60)[0] + 24
    kernel_reserve = struct.unpack_from("<Q", image, optional + 72)[0]
    if ptes != limit + 1 or capacity != (1 << 28) or paths != 7:
        raise SystemExit("Incorrect system PTE arena")
    if pool != ptes + capacity * 4096 or pool_bytes != 4 * 1024 * 1024 or not pool <= heap < pool + pool_bytes:
        raise SystemExit("Incorrect nonpaged pool region")
    if allocations != frees or not frees or not live or live > pool_bytes or failures:
        raise SystemExit("Incorrect session pool accounting")
    if not (ptes <= guard < ktop <= ptes + capacity * 4096) or any(addr % 4096 for addr in (guard, ktop, alias)):
        raise SystemExit("Invalid kernel stack reservation")
    if not ptes <= alias < ptes + capacity * 4096 or guard <= alias < ktop:
        raise SystemExit("Invalid writable shared data alias")
    if (pcr != save0 or pcr != pcr_self or prcb != pcr + 0x60 or (cpu, irql) != (0, 0) or pcr % 64 or
            not kernel <= pcr < kernel + struct.unpack_from("<I", image, optional + 56)[0]):
        raise SystemExit("Incorrect boot processor control region")
    if ktop - guard != kernel_reserve + 4096 or ksp % 16 or not guard + 4096 <= ksp < ktop:
        raise SystemExit("Kernel did not switch to the NVS stack")
    if frames < free or not storage or not available or available + storage + populated + paths + (kernel_reserve + pool_bytes) // 4096 + 1 + process[4] != free:
        raise SystemExit("Incorrect NVS physical page accounting")
    if entry - kernel != struct.unpack_from("<I", image, optional + 16)[0]:
        raise SystemExit("Incorrect kernel entry RVA")
    if vector - kernel >= struct.unpack_from("<I", image, optional + 56)[0]:
        raise SystemExit("Timer vector outside the kernel")
    if vector <= kernel or vector % 4096 or interrupts != 2:
        raise SystemExit("Incorrect timer vector or interrupt count")
    if any(address < 0xFFFF800000000000 for address in (kernel, entry, stack, actual, hal, vector)):
        raise SystemExit("Expected kernel virtual addresses")
    if hal in (0, manager, loader, kernel, 0x180000000) or frequency != 100_000_000 or not ticks:
        raise SystemExit("Invalid HAL mapping or QEMU LA464 constant counter")
    if kernel != actual or kernel in (manager, loader, 0, 0x140000000) or entry <= kernel or entry % 4:
        raise SystemExit("Incorrect kernel mapping")
    if not stack or stack % 16 or actual_stack != stack:
        raise SystemExit("Incorrect kernel stack")
    if not count or not free or free >= pages:
        raise SystemExit("Invalid kernel memory descriptors")
    if not width or not height or stride < width:
        raise SystemExit("Missing linear framebuffer")
    if manager == loader or any(base in (0, 0x140000000) for base in (manager, loader)):
        raise SystemExit("Expected two separately relocated EFI images")
    if not (acpi or fdt) or not descriptors or not pages:
        raise SystemExit("Missing firmware tables or usable memory")
    if span < pages or config & 7 != 6 or not sizes & (1 << 12):
        raise SystemExit("Invalid loader map or CPU page configuration")
    return events


def check_rejections(events, build):
    def reject(lines):
        try:
            check_log("\n".join(lines), build)
        except SystemExit:
            return
        raise SystemExit(f"Accepted invalid boot sequence {lines!r}")

    for index in range(len(events)):
        reject(events[:index] + events[index + 1:])
        reject([events[index]] + events)
    reject([events[1], events[0]] + events[2:])
    reject(events + ["CPU Exception"])
    reject(events + ["LA64 ERROR winload"])
    reject([line.replace(" flags=0x0000000000000001", " flags=0x0000000040000040") for line in events])
    reject([re.sub(r"(LA64 kernel memory descriptors=)0x[0-9A-F]{16}", r"\g<1>0x0000000000000000", line)
            for line in events])
    for index, event in enumerate(events):
        cleared = re.sub(r"0x[0-9A-F]{16}", "0x0000000000000000", event)
        if cleared != event:
            reject(events[:index] + [cleared] + events[index + 1:])
    reject(events[:2] + [events[0].replace("bootmgr", "winload")] + events[3:])
    for count in (1, 3):
        invalid = events.copy()
        invalid[13] = re.sub(r" interrupts=0x[0-9A-F]{16}", f" interrupts=0x{count:016X}", invalid[12])
        reject(invalid)
    for field in ("exitStatus", "failures", "changed", "entry", "vector", "ANSI", "OEM", "uppercase", "bytes", "storage", "available", "PGDL", "PGDH", "weekday", "processor", "invalid", "lowest"):
        reject([re.sub(rf"{field}=0x[0-9A-F]{{16}}", f"{field}=0xFFFF8000FFFFF000", line) for line in events])
    for field in ("syscall", "readonly", "NX", "privileged", "unmapped", "build", "processors", "frequency", "time",
                  "tables", "adopted", "regions", "populated", "session", "limit",
                  "PTEs", "pages", "paths", "alias", "guard", "count", "heap", "allocations", "frees", "live", "fetch", "library", "load", "store", "denied",
                  "mode", "start", "sync", "current", "elapsed", "updated",
                  "parameters", "flags", "pathbytes", "commandbytes", "checked",
                  "kernelva", "backing", "block", "physical", "half", "stores", "protected",
                  "ansi", "oem", "unicode", "size", "checksum", "execopies", "dllcopies", "exePages", "dllPages",
                  "mapped", "length", "crc", "copies", "functions", "startupEnd", "handlers", "thunk",
                  "exitPc", "exitCaller", "envBytes", "reserveBytes", "commitBytes", "heapPages", "freedPages",
                  "capacity", "queue", "dmaPages", "exeReads", "exeBytes", "dllReads", "dllBytes", "iatCrc", "dllCrc",
                  "firstLba", "sectors", "smssBytes", "smssCrc", "pageReads", "fileBytes", "shortRead",
                  "opened", "queries", "enumerated", "closed", "opens", "closes", "info", "reads", "readBytes", "readCrc",
                  "found", "created", "accessed", "written",
                  "frontEnd", "frontReserve", "frontCommit", "frontBytes", "frontPages",
                  "dispatcher", "readPc", "readCatch", "writePc", "writeCatch",
                  "control", "caller", "resumes", "resumePc", "context", "pc", "savedsp", "fcc", "fcsr", "f31",
                  "before", "system", "after", "hertz", "vmrelease", "increment", "period", "physicalPages", "highest",
                  "pcr", "save0", "self", "prcb",
                  "first", "second", "userva", "sessionva", "switches", "remaining", "recovered",
                  "images", "private", "demand", "views", "prototype", "resident", "shares", "directories",
                  "base", "bottom", "committed", "top", "sp", "grown", "guards", "TEB", "PEB", "image", "major"):
        reject([re.sub(rf"{field}=0x[0-9A-F]{{16}}", f"{field}=0x0000000000000000", line) for line in events])
    reject([re.sub(r" sp=0x[0-9A-F]{16}", " sp=0x0000000000000000", line)
            if line.startswith("LA64 kernel stack ") else line for line in events])
    print("PASS invalid boot sequences rejected")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--sdk":
        events = boot_events(Path(sys.argv[2]).read_text(errors="replace"))
        if events != ["LA64 serial access passed", "LA64 bit operations passed", "LA64 interlocked operations passed",
                      "LA64 memory access passed"]:
            raise SystemExit(f"Unexpected SDK test sequence {events!r}")
        print("PASS LA64 SDK intrinsics and register access")
    elif sys.argv[1] == "--objects":
        check_native_objects(sys.argv[2], sys.argv[3:])
    elif len(sys.argv) == 2:
        log = Path(sys.argv[1])
        events = check_log(log.read_text(errors="replace"), log.parent)
        check_rejections(events, log.parent)
        print("PASS LA64 kernel handoff")
    else:
        disk = Path(sys.argv[2])
        check_widl(sys.argv[5])
        check_release_sources(disk.parent)
        check_sdk(sys.argv[4], disk.parent)
        check_disk(sys.argv[1], disk, sys.argv[3])
