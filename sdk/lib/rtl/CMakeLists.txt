
add_definitions(
    -D_NTOSKRNL_
    -DNO_RTL_INLINES
    -D_NTSYSTEM_
    -D_NTDLLBUILD_
    -DNTDDI_VERSION=${LIBERNT_TARGET_NTDDI})

include_directories(${ARCH})

if(WOW64_I386_RUNTIME)
    set_property(SOURCE processorinfo.c APPEND PROPERTY COMPILE_DEFINITIONS WOW64_I386_RUNTIME)
endif()

if (CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # Enable this again. CORE-17637
    add_compile_options(-Wunused-result)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    add_compile_options(-Wno-missing-braces)
endif()

list(APPEND RTL_WINE_SOURCE
    actctx.c
    threadpool.c
)
set_source_files_properties(threadpool.c PROPERTIES
    COMPILE_DEFINITIONS __WINESRC__
    SKIP_PRECOMPILE_HEADERS ON)

if(MSVC)
    # Silence warning C4267: 'initializing': conversion from 'size_t' to 'const int', possible loss of data
    set_source_files_properties(${RTL_WINE_SOURCE} PROPERTIES COMPILE_OPTIONS "/wd4267")
endif()

list(APPEND SOURCE
    ${RTL_WINE_SOURCE}
    conditionvar.c
    expression.c
    edition.c
    runonce.c
    srw.c
    utfconvert.c
    utf8string.c
    rtlextras.c
    waitaddr.c
    winetrace.c
    accessmask.c
    aceutil.c
    acl.c
    altitude.c
    verifierstop.c
    assert.c
    avltree.c
    atomtable.c
    balancedtable.c
    bitset.c
    bitmaprun.c
    bootstatus.c
    calendar.c
    resourcelength.c
    compression.c
    checksum.c
    criticalsection.c
    dbgbuffer.c
    activeframe.c
    debugprint.c
    debugservice.c
    runencode.c
    processenv.c
    statuserror.c
    raiseexception.c
    unhandledfilter.c
    findmessage.c
    fls.c
    formatmessage.c
    orderedtable.c
    hashtable.c
    handles.c
    heap.c
    heaplfh.c
    heappage.c
    heapuser.c
    imagefile.c
    exchange64.c
    istextunicode.c
    integer.c
    localename.c
    localid.c
    memory.c
    mappedcopy.c
    memorystream.c
    netaddr.c
    path.c
    prefixtable.c
    priv.c
    processorinfo.c
    randomnumber.c
    rangeset.c
    rbtree.c
    regquery.c
    registrykeys.c
    imageresource.c
    resourcelock.c
    rxact.c
    sd.c
    sectoken.c
    security.c
    securityobject.c
    sid.c
    sidhash.c
    boundary.c
    shortname.c
    splay.c
    sxsmanifest.c
    sysvol.c
    xpress.c
    zoneinfo.c
    tracedatabase.c
    codepages.c
    codepagetable.c
    computername.c
    counted.c
    createprocess.c
    createthread.c
    guidtext.c
    numbertext.c
    stringbuffer.c
    textcompare.c
    vectoredhandlers.c
    versioncheck.c
    rtl.h)

if(ARCH STREQUAL "i386")
    list(APPEND ASM_SOURCE
        i386/context_asm.S
        i386/debug_asm.S
        i386/resource_asm.S
        i386/slist_asm.S)
    list(APPEND SOURCE
        callers.c
        i386/context.c
        i386/except.c
        slist.c)
elseif(ARCH STREQUAL "amd64")
    list(APPEND ASM_SOURCE
        amd64/context_asm.S
        amd64/debug_asm.S
        amd64/slist_asm.S)
    list(APPEND SOURCE
        bitset64.c
        callers.c
        functiontables.c
        amd64/context.c
        amd64/except.c
        amd64/framewalk.c
        amd64/slist.c
        amd64/unwind.c
        unwind2.c)

    # A stack walk reads memory that can fault at any load, not only in calls
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT USE_DUMMY_PSEH)
        set_property(SOURCE amd64/framewalk.c PROPERTY SKIP_PRECOMPILE_HEADERS ON)
        set_property(SOURCE amd64/framewalk.c APPEND PROPERTY COMPILE_OPTIONS -Xclang -fasync-exceptions)
    endif()
elseif(ARCH STREQUAL "alpha")
    list(APPEND SOURCE
        alpha/context.c
        riscv64/slist.c)
    set_property(SOURCE exception.c APPEND PROPERTY COMPILE_DEFINITIONS
        "RTLP_RAISE_DEBUG_CONTEXT_FLAGS=(CONTEXT_ALL&~CONTEXT_FULL)")
elseif(ARCH STREQUAL "arm")
    list(APPEND ASM_SOURCE
        arm/context_asm.S
        arm/debug_asm.S
        arm/except_asm.S)
    list(APPEND SOURCE
        arm/context.c
        callers.c
        arm/except.c
        arm/unwind.c
        slist.c
        slistops.c)
elseif(ARCH STREQUAL "arm64")
    list(APPEND ASM_SOURCE
        arm64/context_asm.S
        arm64/debug_asm.S
        arm64/except_asm.S
        arm64/slist_asm.S)
    if(MSVC)
        list(APPEND ASM_SOURCE arm64/pacauth_asm.S)
    endif()
    list(APPEND SOURCE
        bitset64.c
        arm64/context.c
        callers.c
        arm64/except.c
        arm64/slist.c
        arm64/unwind.c
        functiontables.c
        unwind2.c)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND ASM_SOURCE
        riscv64/context_asm.S
        riscv64/restore_asm.S
        riscv64/except_asm.S)
    list(APPEND SOURCE
        bitset64.c
        functiontables.c
        riscv64/except.c
        riscv64/context.c
        riscv64/dispatch.c
        riscv64/unwind.c
        riscv64/slist.c)
elseif(ARCH STREQUAL "ppc")
    list(APPEND ASM_SOURCE
        ppc/context_asm.S)
    list(APPEND SOURCE
        ppc/except.c
        ppc/unwind.c
        slist.c
        slistops.c)
endif()

if(ARCH STREQUAL "arm64")
    list(APPEND SOURCE arm64/wordmatch.c)
else()
    list(APPEND SOURCE wordmatch.c)
endif()
# AMD64 uses the WDK inline fill operations.
if(NOT ARCH STREQUAL "amd64")
    list(APPEND SOURCE wordfill.c)
endif()

add_asm_files(rtl_asm ${ASM_SOURCE})
add_library(rtl ${SOURCE} ${rtl_asm})
if(ARCH STREQUAL "riscv64")
    # One reader-driven decoder shared by native RTL and remote DbgHelp walks.
    add_library(riscv64_rvuw STATIC riscv64/rvuw.c)
    target_include_directories(riscv64_rvuw PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_dependencies(riscv64_rvuw xdk psdk)
    target_link_libraries(rtl PRIVATE riscv64_rvuw)
endif()
target_link_libraries(rtl PRIVATE pseh)
add_pch(rtl rtl.h SOURCE)
add_dependencies(rtl psdk asm)

add_library(rtl_winedebug winetrace.c winetraceprint.c)
add_dependencies(rtl_winedebug psdk)

if(ARCH STREQUAL "alpha" AND ALPHA_KERNEL_NATIVE_PSEH)
    set(RTL_KERNEL_SOURCE ${SOURCE})
    list(REMOVE_ITEM RTL_KERNEL_SOURCE riscv64/slist.c)
    list(APPEND RTL_KERNEL_SOURCE alpha/slist-core.c alpha/slist-kernel.c)
    set_source_files_properties(alpha/slist-core.c alpha/slist-kernel.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    add_library(rtl_kernel ${RTL_KERNEL_SOURCE} ${rtl_asm})
    target_include_directories(rtl_kernel PRIVATE ${REACTOS_SOURCE_DIR}/ntos/include)
    target_link_libraries(rtl_kernel PRIVATE pseh_kernel)
    add_pch(rtl_kernel rtl.h SOURCE)
    add_dependencies(rtl_kernel psdk asm)
endif()

if(ARCH STREQUAL "arm64")
    # The kernel must preserve its current PCR in x18 across a context restore.
    # Supply these definitions as objects so the kernel never pulls the
    # user-mode context assembly from the shared rtl archive.
    add_asm_files(rtl_kernel_context_asm arm64/context_asm.S)
    add_library(rtl_kernel_context OBJECT ${rtl_kernel_context_asm})
    target_compile_definitions(rtl_kernel_context PRIVATE RTL_KERNEL_CONTEXT)
    add_dependencies(rtl_kernel_context asm)
endif()
