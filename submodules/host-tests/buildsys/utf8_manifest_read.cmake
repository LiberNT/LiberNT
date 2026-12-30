# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify CMake image manifest scripts preserve UTF-8 non-ASCII paths, semicolons, and CRLF
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DPACK_SCRIPT=<sdk/cmake/pack_rosprofiler_symbols.cmake>
#       -DFORMAT_SCRIPT=<sdk/cmake/format_ram_partition.cmake>
#       -DCC=<c compiler> -DWORK=<scratch dir> -P utf8_manifest_read.cmake

cmake_minimum_required(VERSION 3.16)

foreach(_var PACK_SCRIPT FORMAT_SCRIPT CC WORK)
    if(NOT DEFINED ${_var} OR "${${_var}}" STREQUAL "")
        message(FATAL_ERROR "utf8_manifest_read.cmake: ${_var} is not set")
    endif()
endforeach()

set(CHECKS 0)
set(FAILURES 0)

macro(check_eq Name Actual Expected Msg)
    math(EXPR CHECKS "${CHECKS} + 1")
    if(NOT ("${Actual}" STREQUAL "${Expected}"))
        math(EXPR FAILURES "${FAILURES} + 1")
        message("FAIL: ${Name}: ${Msg}")
    endif()
endmacro()

file(REMOVE_RECURSE "${WORK}")
set(Utf8Dir "${WORK}/文档/测试")
file(MAKE_DIRECTORY "${Utf8Dir}/sub")

# Build a tiny cross-platform mock ntfsimg that records its CLI arguments.
set(MockC "${WORK}/mock_ntfsimg.c")
set(MockBin "${WORK}/mock_ntfsimg")
if(CMAKE_HOST_WIN32)
    set(MockBin "${WORK}/mock_ntfsimg.exe")
endif()
file(WRITE "${MockC}" [=[
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv)
{
    FILE *f;
    char path[4096];
    int i;
    if (argc < 3)
        return 2;
    snprintf(path, sizeof(path), "%s.args", argv[2]);
    f = fopen(path, "wb");
    if (!f)
        return 3;
    for (i = 1; i < argc; ++i)
        fprintf(f, "%s\n", argv[i]);
    fclose(f);
    return 0;
}
]=])
execute_process(COMMAND "${CC}" "${MockC}" -o "${MockBin}"
    RESULT_VARIABLE MockBuildRes OUTPUT_VARIABLE MockOut ERROR_VARIABLE MockErr)
if(NOT MockBuildRes EQUAL 0)
    message(FATAL_ERROR "Failed to build mock_ntfsimg: ${MockErr}${MockOut}")
endif()

# Create deterministic payload files: 4 MiB in UTF-8 dir, 2 MiB with semicolon in name, 1 MiB in UTF-8 subdir.
string(REPEAT "A" 4096 _block4k)
string(REPEAT "${_block4k}" 256 _block1m)
set(FileUtf8 "${Utf8Dir}/payload.bin")
set(FileSemi "${Utf8Dir}/part;one.bin")
set(FileSub  "${Utf8Dir}/sub/extra.bin")
file(WRITE "${FileUtf8}" "${_block1m}${_block1m}${_block1m}${_block1m}")
file(WRITE "${FileSemi}" "${_block1m}${_block1m}")
file(WRITE "${FileSub}"  "${_block1m}")

# Manifest using CRLF, LF, blank lines, UTF-8 path, and semicolon path.
set(Manifest "${WORK}/preinstall.lst")
file(WRITE "${Manifest}"
    "reactos/system32/payload.bin=${FileUtf8}\r\n"
    "\r\n"
    "reactos/system32/part;one.bin=${FileSemi}\n"
    "reactos/system32/sub=${Utf8Dir}/sub\r\n"
    "\n")

# 1. Test pack_rosprofiler_symbols.cmake with UTF-8 + semicolon + directory entries.
set(SymOut "${WORK}/symbols")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DOUTPUT_DIR=${SymOut}"
        "-DPREINSTALL_LIST=${Manifest}"
        -DIMAGE_SIZE_MB=64 -DRESERVE_MB=8 -DMAX_SYMBOL_MB=16 -DPACKAGE_PDBS=OFF
        -P "${PACK_SCRIPT}"
    RESULT_VARIABLE PackRes OUTPUT_VARIABLE PackOut ERROR_VARIABLE PackErr)
check_eq("pack_rosprofiler_symbols exit" "${PackRes}" "0" "rc=${PackRes}: ${PackErr}${PackOut}")

set(SymBytes "")
if(EXISTS "${SymOut}/rosprofiler-symbols.txt")
    file(READ "${SymOut}/rosprofiler-symbols.txt" SymManifest)
    if(SymManifest MATCHES "estimated_base_payload_bytes=([0-9]+)")
        set(SymBytes "${CMAKE_MATCH_1}")
    endif()
endif()
# Expected: 4 MiB + 2 MiB + 1 MiB = 7 MiB = 7340032 bytes.
check_eq("pack_rosprofiler_symbols UTF-8+semicolon payload bytes"
         "${SymBytes}" "7340032"
         "expected 7340032, got '${SymBytes}'")

# 2. Test format_ram_partition.cmake with UTF-8 + semicolon entries (file entries only: 4 MiB + 2 MiB = 6 MiB).
set(RamManifest "${WORK}/ram.lst")
file(WRITE "${RamManifest}"
    "reactos/system32/payload.bin=${FileUtf8}\r\n"
    "\r\n"
    "reactos/system32/part;one.bin=${FileSemi}\n")
set(RamPart "${WORK}/ram.ntfs")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DNTFSIMG=${MockBin}"
        "-DLIST=${RamManifest}"
        "-DPARTITION=${RamPart}"
        -DHIDDEN_SECTORS=2048 -DSECTORS_PER_CLUSTER=8 -DFREE_MB=10 -DLABEL=LiberNT
        -P "${FORMAT_SCRIPT}"
    RESULT_VARIABLE FmtRes OUTPUT_VARIABLE FmtOut ERROR_VARIABLE FmtErr)
check_eq("format_ram_partition exit" "${FmtRes}" "0" "rc=${FmtRes}: ${FmtErr}${FmtOut}")

set(RamSectors "")
if(EXISTS "${RamPart}.args")
    file(READ "${RamPart}.args" RamArgs)
    string(REPLACE "\n" ";" RamArgsList "${RamArgs}")
    list(LENGTH RamArgsList RamArgsLen)
    if(RamArgsLen GREATER 2)
        list(GET RamArgsList 2 RamSectors)
    endif()
endif()
# Expected: (4194304 + 1024 + 2097152 + 1024 + 1 * 8192) / 1048576 + 64 + 10 = 80 MB -> 163840 sectors.
check_eq("format_ram_partition UTF-8+semicolon sectors"
         "${RamSectors}" "163840"
         "expected 163840 (80 MB), got '${RamSectors}'")

# 3. Test empty manifest edge case for both scripts.
set(EmptyList "${WORK}/empty.lst")
file(WRITE "${EmptyList}" "")
set(SymEmptyOut "${WORK}/symbols_empty")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DOUTPUT_DIR=${SymEmptyOut}"
        "-DPREINSTALL_LIST=${EmptyList}"
        -DIMAGE_SIZE_MB=64 -DRESERVE_MB=8 -DMAX_SYMBOL_MB=16 -DPACKAGE_PDBS=OFF
        -P "${PACK_SCRIPT}"
    RESULT_VARIABLE EmptyPackRes OUTPUT_VARIABLE EmptyPackOut ERROR_VARIABLE EmptyPackErr)
check_eq("pack_rosprofiler_symbols empty manifest exit" "${EmptyPackRes}" "0" "rc=${EmptyPackRes}: ${EmptyPackErr}")

set(EmptyBytes "")
if(EXISTS "${SymEmptyOut}/rosprofiler-symbols.txt")
    file(READ "${SymEmptyOut}/rosprofiler-symbols.txt" EmptyManifestText)
    if(EmptyManifestText MATCHES "estimated_base_payload_bytes=([0-9]+)")
        set(EmptyBytes "${CMAKE_MATCH_1}")
    endif()
endif()
check_eq("pack_rosprofiler_symbols empty manifest bytes"
         "${EmptyBytes}" "0"
         "expected 0, got '${EmptyBytes}'")

set(EmptyPart "${WORK}/empty.ntfs")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        "-DNTFSIMG=${MockBin}"
        "-DLIST=${EmptyList}"
        "-DPARTITION=${EmptyPart}"
        -DHIDDEN_SECTORS=2048 -DSECTORS_PER_CLUSTER=8 -DFREE_MB=10 -DLABEL=LiberNT
        -P "${FORMAT_SCRIPT}"
    RESULT_VARIABLE EmptyFmtRes OUTPUT_VARIABLE EmptyFmtOut ERROR_VARIABLE EmptyFmtErr)
check_eq("format_ram_partition empty manifest exit" "${EmptyFmtRes}" "0" "rc=${EmptyFmtRes}: ${EmptyFmtErr}")

set(EmptySectors "")
if(EXISTS "${EmptyPart}.args")
    file(READ "${EmptyPart}.args" EmptyArgs)
    string(REPLACE "\n" ";" EmptyArgsList "${EmptyArgs}")
    list(LENGTH EmptyArgsList EmptyArgsLen)
    if(EmptyArgsLen GREATER 2)
        list(GET EmptyArgsList 2 EmptySectors)
    endif()
endif()
# Expected: 0 / 1048576 + 64 + 10 = 74 MB -> 151552 sectors.
check_eq("format_ram_partition empty manifest sectors"
         "${EmptySectors}" "151552"
         "expected 151552 (74 MB), got '${EmptySectors}'")

file(REMOVE_RECURSE "${WORK}")
message("${CHECKS} checks, ${FAILURES} failures")
if(FAILURES)
    message(FATAL_ERROR "CMake manifest scripts failed UTF-8 / semicolon / empty-list checks")
endif()
