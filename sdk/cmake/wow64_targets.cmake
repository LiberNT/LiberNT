# Both compatibility runtimes share the portable DLL set. Only their
# architecture-specific loader and guest executables remain separate.
include("${CMAKE_CURRENT_LIST_DIR}/compat_runtime_targets.cmake")

set(WOW64_I386_MODULES ${COMPAT_RUNTIME_MODULES}
    activeds.tlb
    atl100
    d3d8thk
    difxapi
    dmusic
    dplayx
    dpwsockx
    iccvid
    icu
    icuin
    icuuc
    mshtml.tlb
    msvcrt20
    msvcrt40
    ntdll
    olecli32
    olepro32
    olesvr32
    olethk32
    stdole2.tlb
    stdole32.tlb
    timedate
    windows_energy
    windows_web_http
    winsqlite3
)
# user32 of a 32-bit process hands the 32-bit file of a layout to the kernel
get_property(_keyboard_layouts GLOBAL PROPERTY KEYBOARD_LAYOUT_TARGETS)
list(APPEND WOW64_I386_MODULES ${_keyboard_layouts})
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    list(REMOVE_ITEM WOW64_I386_MODULES winsqlite3)
endif()
if(ENABLE_LNTWEB)
    list(APPEND WOW64_I386_MODULES lntweb)
endif()
set(WOW64_I386_AUXILIARY_MODULES ${COMPAT_RUNTIME_AUXILIARY_MODULES} msvcm80 msvcm90 msvcp80 msvcp90 msvcr80 msvcr90 iexplore powershell)
set(WOW64_I386_ALIASES ${COMPAT_RUNTIME_ALIASES})
list(APPEND WOW64_I386_AUXILIARY_MODULES w32time)

set(WOW64_I386_EXECUTABLES
    arp
    at
    attrib
    autochk
    cacls
    calc
    certutil
    charmap
    chcp
    chkdsk
    choice
    cleanmgr
    clip
    cmd
    cmd_help
    comp
    control
    cscript
    ctfmon
    dfrgui
    diskpart
    dism
    dllhost
    doskey
    dxdiag
    eventcreate
    emulation_gui
    emulation_test
    eventvwr
    expand
    extrac32
    fc
    find
    findstr
    finger
    fltmc
    fontview
    forfiles
    format
    fsutil
    ftp
    getmac
    glgears
    glmark2
    glmark2_runner
    hostname
    icacls
    infdefaultinstall
    ipconfig
    label
    lodctr
    magnify
    mmc
    mode
    more
    mshta
    msiexec
    msinfo32
    mspaint
    mstsc
    net
    netsh
    netstat
    notepad
    nslookup
    ping
    reg
    regedit
    regedt32
    regsvr32
    replace
    robocopy
    route
    runas
    rundll32
    runonce
    sc
    schtasks
    sdbinst
    setx
    shutdown
    sort
    start
    subst
    svchost
    takeown
    taskkill
    tasklist
    taskmgr
    tcpsvcs
    timeout
    tracert
    tree
    tzutil
    userinit
    utilman
    werfault
    wevtutil
    wglgears_runner
    where
    whoami
    winver
    wscript
    wusa
    xcopy)

if(ENABLE_ROSTESTS)
    list(APPEND WOW64_I386_EXECUTABLES
        cmd_apitest
        ieframe_apitest
        iexplore_apitest
        kmtwow64
        ntdll_apitest
        user32_winetest
        win32u_apitest
        win32u_winetest)
    if(ENABLE_LNTWEB)
        list(APPEND WOW64_I386_EXECUTABLES mshtml_apitest mshtml_winetest)
    endif()
endif()

if(ENABLE_ROSTESTS OR ENABLE_APPSMOKE_TESTS)
    list(APPEND WOW64_I386_EXECUTABLES appsmoke_apitest)
endif()

# Native ARM programs keep their canonical, unprefixed command names.  Give
# guest graphics programs architecture-qualified aliases so i386 (and AMD64
# payloads using the same convention) are unambiguous when launched manually.
set(WOW64_I386_ARCH_COMMAND_TARGETS)
foreach(_target IN ITEMS
    emulation_gui
    emulation_test
    glgears
    glmark2
    glmark2_runner
    wglgears_runner)
    if(_target IN_LIST WOW64_I386_EXECUTABLES)
        list(APPEND WOW64_I386_ARCH_COMMAND_TARGETS "${_target}")
        list(APPEND WOW64_I386_ALIASES
            "${_target}=i386_${_target}${CMAKE_EXECUTABLE_SUFFIX}")
    endif()
endforeach()
