# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Mirror the SDK headers that use the C type long, with long made 32-bit as Windows has it
# COPYRIGHT:   Copyright 2026 LiberNT
#
# cmake -DDIRS="<dir>;<dir>..." -DOUT=<mirror root> [-DKERNEL_DIR=<dir>] [-DSHARED_USER_DATA=<expression>]
#       [-DNO_X86=1] [-DNO_ARM64=1] -P lp64mirror.cmake
# DIRS is the include order of the target build. Each header that the target build would find first in a directory,
# and that uses long, is written to <OUT>/<path> with long, long int and unsigned long made int; long long and
# long double stay. A flexible array in a union, which GCC takes only since version 15, is written as [0], with the same
# layout. The host include path puts <OUT> before the target directories.
# The ARM64 headers reach x18 and the system registers with instructions the host cannot run, or with the Microsoft
# intrinsics: their mirror takes the intrinsics, which hostrt gives. The ARM64 headers of the kernel, in KERNEL_DIR, are
# mirrored under <OUT>/kernel for the same reason. NO_X86 is for a host that is not x86: the amd64 register accessors, a mov
# each, become the volatile access they are. NO_ARM64 is for a host that is not ARM64: the yield becomes a compiler barrier.
# No host runs ARMv7, RISC-V or PowerPC code: an instruction in their headers becomes a call (other/hostasm.h).

file(REMOVE_RECURSE "${OUT}")

function(mirror_instructions Variable)
    set(Text "${${Variable}}")
    set(Asm "__asm__ __volatile__\\(")
    string(REGEX REPLACE "${Asm}(\"[^\"]+\") : \"=&?r\"\\(([A-Za-z_]+)\\)( :: \"memory\")?\\)" "\\2 = (__typeof__(\\2))HostReadInstruction(\\1)" Text "${Text}")
    string(REGEX REPLACE "${Asm}(\"[^\"]+\") ::: \"memory\"\\)" "HostInstruction(\\1)" Text "${Text}")
    string(REGEX REPLACE "${Asm}\"ld %0, %1\\(gp\\)\"[^:]*: \"=r\"\\(([A-Za-z]+)\\)[^:]*: \"i\"\\((FIELD_OFFSET\\([^)]*\\))\\)[^:]*: \"memory\"\\)" "\\1 = *(__typeof__(\\1) *)HostProcessorBlock(\\2)" Text "${Text}")
    string(REGEX REPLACE "${Asm}\"lbu %0, %1\\(gp\\)\"[^:]*: \"=r\"\\(([A-Za-z]+)\\)[^:]*: \"i\"\\((FIELD_OFFSET\\([^)]*\\))\\)[^:]*: \"memory\"\\)" "\\1 = *HostProcessorBlock(\\2)" Text "${Text}")
    string(REGEX REPLACE "${Asm}\"sb %0, %1\\(gp\\)\"[^:]*:[^:]*: \"r\"\\(\\(ULONG_PTR\\)([A-Za-z]+)\\), \"i\"\\((FIELD_OFFSET\\([^)]*\\))\\)[^:]*: \"memory\"\\)" "*HostProcessorBlock(\\2) = \\1" Text "${Text}")
    string(REPLACE "__asm__ __volatile__(\"mtmsr %0\\n\\tisync\" :: \"r\"(Msr) : \"memory\")" "if (Msr & 0x8000) _enable(); else _disable()" Text "${Text}")
    set(Cp15 "p15, \" #Op1 \", %0, c\" #Crn \", c\" #Crm \", \" #Op2")
    string(REPLACE "__asm__ __volatile__(\"mrc ${Cp15} : \"=r\"(Value_) :: \"memory\")" "Value_ = HostReadCp15(Crn, Op1, Crm, Op2)" Text "${Text}")
    string(REPLACE "__asm__ __volatile__(\"mcr ${Cp15} :: \"r\"((ULONG)(Value)) : \"memory\")" "HostWriteCp15(Crn, Op1, Crm, Op2, (ULONG_PTR)(Value))" Text "${Text}")
    string(REGEX REPLACE "${Asm}(\"[^\"]+\") :: [^;]*\\);" "HostInstruction(\\1);" Text "${Text}")
    set(${Variable} "${Text}" PARENT_SCOPE)
endfunction()
if(NOT SHARED_USER_DATA)
    set(SHARED_USER_DATA "0x7FFE0000ULL")
endif()
set(MsIntrinsics "defined(_MSC_VER) && !defined(__clang__)")
set(Claimed "")
foreach(Dir IN LISTS DIRS)
    file(GLOB_RECURSE Headers RELATIVE "${Dir}" "${Dir}/*.h" "${Dir}/*.inl")
    foreach(Header IN LISTS Headers)
        list(FIND Claimed "${Header}" Found)
        if(NOT Found EQUAL -1)
            continue()
        endif()
        file(STRINGS "${Dir}/${Header}" Uses REGEX "(^|[^A-Za-z0-9_.])long([^A-Za-z0-9_]|$)|[A-Za-z0-9_][ \t]*\\[\\]|define[ \t]+(KI_)?USER_SHARED_DATA[ \t]|defined\\(_MSC_VER\\) && !defined\\(__clang__\\)" LIMIT_COUNT 1)
        if(NOT Uses AND NOT Header MATCHES "(^|/)(arm|riscv64|ppc)/")
            continue()
        endif()
        file(READ "${Dir}/${Header}" Text)
        string(REGEX REPLACE "long[ \t]+long" "@HOSTLL@" Text "${Text}")
        string(REGEX REPLACE "long[ \t]+double" "@HOSTLD@" Text "${Text}")
        string(REGEX REPLACE "long[ \t]+int([^A-Za-z0-9_])" "int\\1" Text "${Text}")
        # Twice, as one match consumes the character the next one needs
        set(Text "\n${Text}")
        foreach(Pass 1 2)
            string(REGEX REPLACE "([^A-Za-z0-9_.])long([^A-Za-z0-9_])" "\\1int\\2" Text "${Text}")
        endforeach()
        string(REPLACE "@HOSTLL@" "long long" Text "${Text}")
        string(REPLACE "@HOSTLD@" "long double" Text "${Text}")
        string(SUBSTRING "${Text}" 1 -1 Text)
        string(REPLACE "[]" "@HOSTFLEX@" Text "${Text}")
        while(Text MATCHES "union([ \t\r\n]+[A-Za-z0-9_]+)?[ \t\r\n]*{[^{}@]*@HOSTFLEX@")
            set(Union "${CMAKE_MATCH_0}")
            string(REPLACE "@HOSTFLEX@" "[0]" Fixed "${Union}")
            string(REPLACE "${Union}" "${Fixed}" Text "${Text}")
        endwhile()
        string(REPLACE "@HOSTFLEX@" "[]" Text "${Text}")
        # The kernel's view of the shared user data cannot be mapped on the host: it shares the user page, which hostrt maps
        string(REGEX REPLACE "(#define[ \t]+KI_USER_SHARED_DATA[ \t]+)0xFFFFF78000000000ULL" "\\1${SHARED_USER_DATA}" Text "${Text}")
        string(REGEX REPLACE "(#define[ \t]+USER_SHARED_DATA[ \t]+)0x7FFE0000" "\\1${SHARED_USER_DATA}" Text "${Text}")
        # The pointer accessors and interlocked macros of wdm.h and winnt.h: as wide as the pointers of the host, for a 32-bit source too
        string(FIND "${Text}" "#define InterlockedXor " Position)
        if(NOT Position EQUAL -1)
            string(SUBSTRING "${Text}" 0 ${Position} Accessors)
            string(SUBSTRING "${Text}" ${Position} -1 Text)
            string(REPLACE "#ifdef _WIN64\n" "#if defined(_WIN64) || defined(HOST_32BIT_SOURCE)\n" Accessors "${Accessors}")
            string(PREPEND Text "${Accessors}")
        endif()
        if(NO_X86)
            string(REGEX REPLACE "__asm__ __volatile__\\(\"mov[bwlq] %1, %0\" : \"=[qr]\"\\(Value\\) : \"m\"\\([*]Register\\) : \"memory\"\\)" "Value = *Register" Text "${Text}")
            string(REGEX REPLACE "__asm__ __volatile__\\(\"mov[bwlq] %1, %0\" : \"=m\"\\([*]Register\\) : \"[qr]\"\\(Value\\) : \"memory\"\\)" "*Register = Value" Text "${Text}")
        endif()
        if(NO_ARM64)
            string(REPLACE "__asm__ __volatile__(\"yield\" ::: \"memory\")" "__asm__ __volatile__(\"\" ::: \"memory\")" Text "${Text}")
        endif()
        if(Header MATCHES "(^|/)arm64/")
            string(REPLACE "${MsIntrinsics}" "1" Text "${Text}")
        endif()
        # The barriers of the architectures no host has
        string(REGEX REPLACE "__asm__ __volatile__\\((\"(fence|sync|lwsync|isync)[^\"]*\") ::: \"memory\"\\)" "HostInstruction(\\1)" Text "${Text}")
        if(Header MATCHES "(^|/)(arm|riscv64|ppc)/")
            mirror_instructions(Text)
        endif()
        file(WRITE "${OUT}/${Header}" "${Text}")
    endforeach()
    list(APPEND Claimed ${Headers})
endforeach()
if(KERNEL_DIR)
    file(GLOB_RECURSE Headers RELATIVE "${KERNEL_DIR}" "${KERNEL_DIR}/internal/arm64/*.h"
        "${KERNEL_DIR}/internal/arm/*.h" "${KERNEL_DIR}/internal/riscv64/*.h"
        "${KERNEL_DIR}/internal/powerpc/*.h")
    foreach(Header IN LISTS Headers)
        file(READ "${KERNEL_DIR}/${Header}" Text)
        if(Header MATCHES "/arm64/")
            string(REPLACE "${MsIntrinsics}" "1" Text "${Text}")
        else()
            mirror_instructions(Text)
        endif()
        file(WRITE "${OUT}/kernel/${Header}" "${Text}")
    endforeach()
endif()
