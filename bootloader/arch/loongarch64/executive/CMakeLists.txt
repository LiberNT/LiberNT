# PROJECT:     LiberNT boot loader
# LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
# PURPOSE:     Build the common executive for LoongArch64
# COPYRIGHT:   Copyright 2026 LiberNT

set(KDBG FALSE)
set(_WINKD_ FALSE)
set(ARCH loongarch64)
include("${REACTOS_SOURCE_DIR}/ntos/ntos.cmake")

file(GLOB NVS_SOURCE
    "${REACTOS_SOURCE_DIR}/ntos/mm/core/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vad/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/fault/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/section/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/ws/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pagefile/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/sys/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/proc/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/nt/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/backing/mmbacking.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/backing/resident.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/cc/engine/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/cc/api/*.c"
    "${REACTOS_SOURCE_DIR}/ntos/cc/backing/*.c")
list(APPEND SOURCE ${NVS_SOURCE})
set(LA64_KERNEL_C
    ke/loongarch64/context.c ke/loongarch64/cpu.c ke/loongarch64/intdisp.c ke/loongarch64/irql.c
    ke/loongarch64/mproc.c ke/loongarch64/spinlock.c ke/loongarch64/startup.c ke/loongarch64/syscall.c
    ke/loongarch64/thrdini.c ke/loongarch64/trap.c ke/loongarch64/usercall.c ke/idleloop.c
    rtl/loongarch64/rtlexcpt.c rtl/loongarch64/slist.c kd64/loongarch64/kdsup.c kd/loongarch64/kdserial.c
    config/loongarch64/cmhardwr.c ps/loongarch64/psctx.c)
set(LA64_KERNEL_ASM hal/loongarch64/apstart.S ke/loongarch64/trap.S ke/loongarch64/ctxswitch.S ex/zw.S)
list(TRANSFORM LA64_KERNEL_C PREPEND "${REACTOS_SOURCE_DIR}/ntos/")
list(TRANSFORM LA64_KERNEL_ASM PREPEND "${REACTOS_SOURCE_DIR}/ntos/")
list(APPEND LA64_KERNEL_ASM "${REACTOS_SOURCE_DIR}/sdk/lib/rtl/loongarch64/context.S"
    "${REACTOS_SOURCE_DIR}/sdk/lib/rtl/loongarch64/debug.S")
list(APPEND SOURCE ${LA64_KERNEL_C})
set(LA64_KERNEL_ASM_OBJECTS)
foreach(source IN LISTS LA64_KERNEL_ASM)
    get_filename_component(stem "${source}" NAME_WE)
    get_filename_component(dir "${source}" DIRECTORY)
    get_filename_component(dir "${dir}" NAME)
    set(object "${CMAKE_CURRENT_BINARY_DIR}/asm_${dir}_${stem}.obj")
    add_custom_command(
        OUTPUT "${object}"
        COMMAND "${CMAKE_C_COMPILER}" --target=loongarch64-pc-windows-msvc -mno-lsx -D_M_LOONGARCH64=1
            -D_NTOSKRNL_ "-I${REACTOS_SOURCE_DIR}/sdk/lib/rtl/loongarch64" "-I${SDK}/ndk" "-I${SDK}"
            "-I${SDK}/libernt" "-I${SDK}/asm" "-I${REACTOS_SOURCE_DIR}/ntos/include" "-I${REACTOS_BINARY_DIR}/sdk/include"
            "-I${REACTOS_BINARY_DIR}/ntos/include" -c "${source}" -o "${object}"
        DEPENDS "${source}" "${REACTOS_SOURCE_DIR}/sdk/lib/rtl/loongarch64/float.inc"
            "${SDK}/ndk/loongarch64/ketypes.h" "${SDK}/asm/syscalls.inc" "${CMAKE_C_COMPILER}"
        VERBATIM)
    list(APPEND LA64_KERNEL_ASM_OBJECTS "${object}")
endforeach()
list(REMOVE_DUPLICATES SOURCE)

set(CI_CATALOG_DIR "${CMAKE_CURRENT_BINARY_DIR}/ci")
file(GENERATE OUTPUT "${CI_CATALOG_DIR}/catalog.txt"
    CONTENT "${REACTOS_BINARY_DIR}/ntdll.dll\n${REACTOS_BINARY_DIR}/smss.exe\n")
add_custom_command(
    OUTPUT "${CI_CATALOG_DIR}/catalog.h"
    COMMAND "${Python3_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/sdk/lib/ci/catalog.py"
        "${CI_CATALOG_DIR}/catalog.txt" "${CI_CATALOG_DIR}/catalog.h"
    DEPENDS "${CI_CATALOG_DIR}/catalog.txt" "${REACTOS_SOURCE_DIR}/sdk/lib/ci/catalog.py"
    COMMENT "Cataloging LoongArch64 system images for code integrity"
    VERBATIM)
add_custom_target(executive_catalog DEPENDS "${CI_CATALOG_DIR}/catalog.h")
add_dependencies(executive_catalog ntdll smss)

add_custom_command(
    OUTPUT ntoskrnl.def ntoskrnl_stubs.c
    COMMAND native-spec2def -n=ntoskrnl.exe -a=loongarch64 -d=ntoskrnl.def -s=ntoskrnl_stubs.c
        "--version=${DLL_EXPORT_VERSION}" $<$<BOOL:${DBG}>:--dbg> "${REACTOS_SOURCE_DIR}/ntos/ntoskrnl.spec"
    DEPENDS native-spec2def "${REACTOS_SOURCE_DIR}/ntos/ntoskrnl.spec"
    VERBATIM)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/ntoskrnl_stubs.c" PROPERTIES COMPILE_OPTIONS -fno-builtin)

set(CRT "${REACTOS_SOURCE_DIR}/sdk/lib/crt")
set(RTL "${REACTOS_SOURCE_DIR}/sdk/lib/rtl")
set(EXECUTIVE_CRT
    math/_chgsignf.c math/_dclass.c math/_dsign.c math/_dtest.c math/_dpcomp.c math/_dnorm.c math/_fdclass.c
    math/_fdsign.c math/_fdtest.c math/_finite.c math/_finitef.c math/_isnan.c math/_isnanf.c math/_invoke_matherr.c
    math/abs.c math/div.c math/labs.c math/scalbn.c math/fabs.c math/floor.c math/ceil.c math/sqrt.c math/log10.c math/pow.c
    mem/memccpy.c mem/memcmp.c mem/memicmp.c mem/mem_s.c mem/memchr.c mem/memcpy.c mem/memmove.c mem/memset.c
    misc/fltused.c
    printf/_snprintf.c printf/_snwprintf.c printf/_swprintf.c printf/_vscprintf.c printf/_vscwprintf.c
    printf/_vsnprintf.c printf/_vsnwprintf.c printf/_vswprintf.c printf/sprintf.c printf/streamout.c
    printf/vsprintf.c printf/wstreamout.c printf/printf_s.c
    search/bsearch.c search/lfind.c stdlib/qsort.c stdlib/_invalid_parameter_nt.c stdlib/rand_nt.c
    string/secure_nt.c string/string_s.c string/_makepath_s.c string/_splitpath.c string/_splitpath_s.c
    string/_stricmp_nt.c string/_strlwr_nt.c string/_strnicmp_nt.c string/_strupr_nt.c string/_wsplitpath.c
    string/_wsplitpath_s.c string/atoi.c string/atoi64.c string/atol.c string/ctype.c string/iswctype_nt.c
    string/itoa.c string/itow.c string/mbstowcs_nt.c string/scanf.c string/strcspn.c string/strpbrk.c
    string/strrev.c string/strset.c string/strspn.c string/strstr.c string/strtok_s.c string/strtoi64.c
    string/strtol.c string/strtoul.c string/strtoull.c string/tolower_nt.c string/toupper_nt_mb.c
    string/towupper_nt.c string/wcs.c string/wcstol.c string/wcstombs_nt.c string/wcstoul.c string/wctype.c
    string/wtoi.c string/wtoi64.c string/wtol.c string/winesup.c string/strcat.c string/strchr.c string/strcmp.c
    string/strcpy.c string/strlen.c string/strncat.c string/strncmp.c string/strncpy.c string/strnlen.c
    string/strrchr.c string/wcscat.c string/wcschr.c string/wcscmp.c string/wcscpy.c string/wcslen.c
    string/wcsncat.c string/wcsncmp.c string/wcsncpy.c string/wcsnlen.c string/wcsrchr.c
    wstring/wcscspn.c wstring/wcsspn.c wstring/wcsstr.c wstring/_wcsicmp_nt.c wstring/_wcslwr_nt.c
    wstring/_wcsnicmp_nt.c wstring/_wcsupr_nt.c)
list(TRANSFORM EXECUTIVE_CRT PREPEND "${CRT}/")
add_library(ex_crt STATIC EXCLUDE_FROM_ALL ${EXECUTIVE_CRT})
target_compile_definitions(ex_crt PRIVATE _CRTBLD NO_RTL_INLINES _NTSYSTEM_ _NTDLLBUILD_ _LIBCNT_ __CRT__NO_INLINE CRTDLL)
target_include_directories(ex_crt PRIVATE "${CRT}/include" "${CRT}")

set(EXECUTIVE_RTL
    condvar.c name.c product.c runonce.c srw.c utf8.c utf8string.c rtlextras.c waitaddr.c access.c acl.c
    altitude.c appverifier.c assert.c atom.c avltable.c bitmap.c bootdata.c cmresource.c compress.c crc32.c
    critical.c dbgbuffer.c debug.c dos8dot3.c encode.c env.c error.c exception.c fls.c generictable.c
    hashtable.c handle.c heap.c heapdbg.c heaplfh.c heappage.c heapuser.c image.c interlck.c largeint.c
    locale.c luid.c memstream.c message.c network.c nls.c path.c ppb.c prefix.c priv.c process.c processor.c
    propvar.c random.c rangelist.c rbtree.c regquery.c registry.c res.c resource.c rxact.c sd.c security.c
    sid.c sidhash.c boundary.c slist.c splaytree.c sxsmanifest.c sysvol.c thread.c time.c timezone.c trace.c unicode.c
    unicodeprefix.c vectoreh.c version.c workitem.c bitmap64.c byteswap.c dynfntbl.c
    loongarch64/except.c loongarch64/lookup.c loongarch64/unwind.c mem.c)
list(REMOVE_ITEM EXECUTIVE_RTL slist.c)
list(TRANSFORM EXECUTIVE_RTL PREPEND "${RTL}/")
add_library(ex_rtl STATIC EXCLUDE_FROM_ALL ${EXECUTIVE_RTL})
target_compile_definitions(ex_rtl PRIVATE _NTOSKRNL_ NO_RTL_INLINES _NTSYSTEM_ _NTDLLBUILD_)
target_include_directories(ex_rtl PRIVATE "${RTL}")

set(CMLIB_DIR "${REACTOS_SOURCE_DIR}/sdk/lib/cmlib")
add_library(ex_cmlib STATIC EXCLUDE_FROM_ALL
    "${CMLIB_DIR}/cmbigvalue.c" "${CMLIB_DIR}/cmcheck.c" "${CMLIB_DIR}/cminit.c" "${CMLIB_DIR}/cmheal.c" "${CMLIB_DIR}/cmindex.c"
    "${CMLIB_DIR}/cmkeydel.c" "${CMLIB_DIR}/cmname.c" "${CMLIB_DIR}/cmse.c" "${CMLIB_DIR}/cmvalue.c"
    "${CMLIB_DIR}/hivebin.c" "${CMLIB_DIR}/hivecell.c" "${CMLIB_DIR}/hiveinit.c" "${CMLIB_DIR}/hivelog.c"
    "${CMLIB_DIR}/hivesum.c" "${CMLIB_DIR}/hivewrt.c")
target_compile_definitions(ex_cmlib PRIVATE _NTSYSTEM_ NASSERT)

set(MBEDTLS "${REACTOS_SOURCE_DIR}/dll/3rdparty/mbedtls")
add_library(ex_ci STATIC EXCLUDE_FROM_ALL "${REACTOS_SOURCE_DIR}/sdk/lib/ci/authenticode.c"
    "${MBEDTLS}/asn1parse.c" "${MBEDTLS}/asn1write.c" "${MBEDTLS}/bignum.c" "${MBEDTLS}/bignum_core.c"
    "${MBEDTLS}/constant_time.c" "${MBEDTLS}/md.c" "${MBEDTLS}/oid.c" "${MBEDTLS}/pk.c" "${MBEDTLS}/pk_wrap.c"
    "${MBEDTLS}/pkparse.c" "${MBEDTLS}/platform_util.c" "${MBEDTLS}/rsa.c" "${MBEDTLS}/rsa_alt_helpers.c"
    "${MBEDTLS}/sha1.c" "${MBEDTLS}/sha256.c" "${MBEDTLS}/sha512.c" "${MBEDTLS}/x509.c" "${MBEDTLS}/x509_crt.c")
target_include_directories(ex_ci PRIVATE "${REACTOS_SOURCE_DIR}/sdk/lib/ci")
target_compile_definitions(ex_ci PRIVATE "MBEDTLS_CONFIG_FILE=\"ci_config.h\"")
set_property(SOURCE "${MBEDTLS}/x509_crt.c" APPEND PROPERTY COMPILE_DEFINITIONS MBEDTLS_TEST_SW_INET_PTON)

set(LIB "${REACTOS_SOURCE_DIR}/sdk/lib")
add_library(ex_support STATIC EXCLUDE_FROM_ALL
    "${LIB}/drivers/arblib/arblib.c" "${LIB}/drivers/csq/csq.c" "${LIB}/cportlib/cport.c"
    "${LIB}/cryptlib/aes.c" "${LIB}/cryptlib/des.c" "${LIB}/cryptlib/md4.c" "${LIB}/cryptlib/md5.c"
    "${LIB}/cryptlib/mvAesAlg.c" "${LIB}/cryptlib/rc4.c" "${LIB}/cryptlib/sha1.c" "${LIB}/cryptlib/util.c"
    "${LIB}/lsalib/lsa.c" "${LIB}/symz/symz.c" "${LIB}/3rdparty/lzma/LzmaDec.c"
    "${LIB}/apisets/apisets.c" "${LIB}/apisets/apisets.table.c"
    "${LIB}/wdmguid/wdmguid.c" "${LIB}/poguid/poguid.c" "${LIB}/ioevent/ioevent.c")
target_compile_definitions(ex_support PRIVATE _NTSYSTEM_ _NTOSKRNL_ _7ZIP_ST)
target_include_directories(ex_support PRIVATE "${LIB}/3rdparty/lzma" "${SDK}/libernt/subsys" "${LIB}/apisets")

set(EXECUTIVE_MODULES ntos_executive ex_crt ex_rtl ex_cmlib ex_ci ex_support)
add_library(ntos_executive OBJECT EXCLUDE_FROM_ALL ${SOURCE}
    "${CMAKE_CURRENT_BINARY_DIR}/ntoskrnl_stubs.c" "${REACTOS_SOURCE_DIR}/ntos/ke/exports.c")
target_compile_definitions(ntos_executive PRIVATE _NTHALDLL_)
target_include_directories(ntos_executive PRIVATE
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64" "${LIB}/apisets" "${CI_CATALOG_DIR}")
add_dependencies(ntos_executive executive_catalog)
foreach(module IN LISTS EXECUTIVE_MODULES)
    add_dependencies(${module} psdk xdk bugcodes)
    target_compile_definitions(${module} PRIVATE NVS CONFIG_SMP _USE_NATIVE_SEH=1 $<$<BOOL:${DBG}>:DBG=1>
        NTDDI_VERSION=${REACTOS_TARGET_NTDDI})
    target_include_directories(${module} PRIVATE
        "${REACTOS_SOURCE_DIR}/ntos/include" "${REACTOS_SOURCE_DIR}/ntos" "${REACTOS_BINARY_DIR}/ntos/include")
    target_include_directories(${module} SYSTEM PRIVATE
        "${REACTOS_BINARY_DIR}/sdk/include" "${REACTOS_BINARY_DIR}/sdk/include/ddk"
        "${REACTOS_BINARY_DIR}/sdk/include/libernt/mc" "${REACTOS_BINARY_DIR}/sdk/include/psdk"
        "${SDK}/ndk" "${SDK}/libernt" "${SDK}/libernt/libs" "${SDK}" "${SDK}/ddk"
        "${REACTOS_SOURCE_DIR}/sdk/lib/pseh/include" "${SDK}/psdk" "${SDK}/crt" "${SDK}/vcruntime")
    target_compile_options(${module} PRIVATE
        --target=loongarch64-pc-windows-msvc -ffreestanding -funwind-tables -ffunction-sections -fdata-sections
        -fshort-wchar -fno-stack-protector -Wall -Werror -g -std=gnu99 -fms-extensions -Wno-microsoft-anon-tag
        -Xclang -fasync-exceptions -fno-strict-aliasing -fno-common -fno-builtin-memcpy -fno-builtin-memmove
        -fno-builtin-memset -O1 -fno-optimize-sibling-calls -fno-omit-frame-pointer -mno-lsx -mno-lasx
        -Wpointer-arith -Wno-error=\#pragma-messages -Wunused-comparison -Wunused-result)
endforeach()
set_source_files_properties("${REACTOS_SOURCE_DIR}/ntos/rtl/loongarch64/rtlexcpt.c"
    PROPERTIES INCLUDE_DIRECTORIES "${RTL}")
target_compile_options(ex_crt PRIVATE -fno-builtin -Wno-ignored-pragma-intrinsic)
target_compile_options(ex_ci PRIVATE -Wno-unused-but-set-variable -Wno-uninitialized-const-pointer)

# Link the common executive against the same driver exports as the regular
# kernel. The boot test disk continues to use its smaller test kernel.
set(EXECUTIVE_IMPORTS)
foreach(driver IN ITEMS bootvid kdcom)
    set(spec "${REACTOS_SOURCE_DIR}/drivers/base/${driver}/${driver}.spec")
    set(lib "${CMAKE_CURRENT_BINARY_DIR}/${driver}.lib")
    add_custom_command(
        OUTPUT "${lib}"
        COMMAND native-spec2def -n=${driver}.dll -a=loongarch64 --implib "--version=${DLL_EXPORT_VERSION}"
                -d=${driver}.def "${spec}"
        COMMAND "${LLVM_DLLTOOL}" -m loongarch64 -d ${driver}.def -l "${lib}"
        DEPENDS native-spec2def "${spec}" "${LLVM_DLLTOOL}"
        VERBATIM)
    list(APPEND EXECUTIVE_IMPORTS "${lib}")
endforeach()

set(EXECUTIVE_LINK_INPUTS $<TARGET_OBJECTS:ntos_executive> ${LA64_KERNEL_ASM_OBJECTS}
    $<TARGET_FILE:ex_rtl> $<TARGET_FILE:ex_cmlib> $<TARGET_FILE:ex_ci> $<TARGET_FILE:ex_support> $<TARGET_FILE:ex_crt>
    ${EXECUTIVE_IMPORTS})
add_custom_command(
    OUTPUT executive.exe
    COMMAND "${LLD_LINK}" /out:executive.exe /subsystem:native /entry:KiSystemStartup
            /nodefaultlib /machine:loongarch64 ${EXECUTIVE_LINK_INPUTS}
    DEPENDS ${EXECUTIVE_MODULES} ${EXECUTIVE_LINK_INPUTS} "${LLD_LINK}"
    COMMAND_EXPAND_LISTS
    VERBATIM)
add_custom_target(check_executive DEPENDS executive.exe)
