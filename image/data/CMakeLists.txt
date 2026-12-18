

# Setup settings file
add_cd_file(FILE ${REACTOS_BINARY_DIR}/boot/bootdata/txtsetup.$<CONFIG>.sif DESTINATION reactos NO_CAB NAME_ON_CD txtsetup.sif FOR bootcd)
add_cd_file(FILE ${REACTOS_BINARY_DIR}/boot/bootdata/txtsetup.$<CONFIG>.sif DESTINATION ${ARCH} NAME_ON_CD txtsetup.sif FOR preinstall)

# f2fsnt work: the F2FS file-system driver and the fmifs-shaped provider the
# wizard loads are built out of tree (f2fsnt, nt-shim/usit).  The service is
# registered boot-start in hivesys.inf ("system32\drivers\f2fs.sys"), so the
# binaries have to ride in the installed-image tree of the medium, the same way
# a driver built in-tree would (see drivers/filesystems/ntfs).
set(F2FSNT_F2FS_SYS "" CACHE FILEPATH
    "f2fs.sys from f2fsnt/target/<triple>/release (empty: do not carry it)")
set(F2FSNT_USIT_DLL "" CACHE FILEPATH
    "usit.dll from the nt-shim build (empty: do not carry it)")

if(F2FSNT_F2FS_SYS)
    if(NOT EXISTS "${F2FSNT_F2FS_SYS}")
        message(FATAL_ERROR "F2FSNT_F2FS_SYS does not exist: ${F2FSNT_F2FS_SYS}")
    endif()
    add_cd_file(FILE "${F2FSNT_F2FS_SYS}" DESTINATION reactos/system32/drivers NAME_ON_CD f2fs.sys FOR bootcd)
endif()

if(F2FSNT_USIT_DLL)
    if(NOT EXISTS "${F2FSNT_USIT_DLL}")
        message(FATAL_ERROR "F2FSNT_USIT_DLL does not exist: ${F2FSNT_USIT_DLL}")
    endif()
    add_cd_file(FILE "${F2FSNT_USIT_DLL}" DESTINATION reactos/system32 NAME_ON_CD usit.dll FOR bootcd)
endif()

add_custom_target(converted_caroots_inf DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf)
utf16le_convert(${CMAKE_CURRENT_SOURCE_DIR}/caroots.inf ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf)
add_cd_file(TARGET converted_caroots_inf FILE ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf DESTINATION reactos NO_CAB FOR bootcd)
add_cd_file(TARGET converted_caroots_inf FILE ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf DESTINATION ${ARCH} FOR preinstall)

# Common hives
add_registry_inf(
    hivecls.inf
    hivedef.inf
    hivesft.inf
    hivesys.inf
    hivebcd.inf)

# The F2FS driver's boot-start service is registered only when the driver itself is carried: a
# default build does not place f2fs.sys on the medium and must not point a boot file system at a
# missing binary.  See F2FSNT_F2FS_SYS above.
if(F2FSNT_F2FS_SYS)
    add_registry_inf(hivesys_f2fs.inf)
endif()

if(REACTOS_USE_XPDM)
    add_registry_inf(hivesys_xpdm.inf)
endif()

if(ARCH STREQUAL "arm64")
    add_registry_inf(hivesys_arm64.inf)
    if(RPI3_SUPPORT OR RPI5_SUPPORT OR APPLE_SILICON_SUPPORT)
        add_registry_inf(hivesys_cyw43455.inf)
    endif()
    if(APPLE_SILICON_SUPPORT)
        add_registry_inf(hivesys_apple.inf)
    endif()
    if(RPI3_SUPPORT)
        add_registry_inf(hivesys_rpi3.inf)
    endif()
    if(RPI5_SUPPORT AND
       (REACTOS_USE_XPDM OR
        (REACTOS_USE_WDDM AND (REACTOS_WDDM_TARGET_LEVEL GREATER_EQUAL 2000))))
        add_registry_inf(hivesys_rpi5.inf)
    endif()
elseif(ARCH STREQUAL "arm")
    add_registry_inf(hivesys_arm.inf)
    if(RPI_SUPPORT)
        add_registry_inf(hivesys_arm_rpi.inf)
    endif()
    if(RPI3_SUPPORT)
        add_registry_inf(hivesys_cyw43455.inf)
    endif()
elseif(ARCH STREQUAL "amd64")
    add_registry_inf(hivesys_x86.inf hivesys_amd64.inf)
elseif(ARCH STREQUAL "i386")
    add_registry_inf(hivesys_x86.inf hivesys_i386.inf)
elseif(ARCH STREQUAL "riscv64")
    add_registry_inf(hivesys_riscv64.inf)
    if(SPACEMIT_K1_SUPPORT)
        add_registry_inf(hivesys_spacemit_k1.inf)
    endif()
elseif(ARCH STREQUAL "ppc")
    add_registry_inf(hivesys_ppc.inf)
endif()

if(LATTEPANDAMU_SUPPORT)
    add_registry_inf(hivesys_lattepandamu.inf)
endif()

if(_NT_VALUE GREATER_EQUAL 2560)
    add_registry_inf(hivent10.inf)
endif()

if(ENABLE_WOW64)
    add_registry_inf(hivewow64.inf)
endif()

# Regtest
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/bootcdregtest/regtest.cmd DESTINATION reactos/bin FOR all)

# autorun.inf
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/autorun.inf DESTINATION root NO_CAB FOR bootcd livecd)

# icon.ico
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/icon.ico DESTINATION root NO_CAB FOR bootcd livecd)

# readme.txt
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/readme.txt DESTINATION root NO_CAB FOR bootcd livecd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/readme.txt DESTINATION reactos FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/system.ini DESTINATION reactos FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/win.ini DESTINATION reactos FOR all)

# Unattend
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/bootcd/unattend.inf DESTINATION reactos NO_CAB FOR bootcd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/livecd/unattend.inf DESTINATION reactos NO_CAB FOR livecd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/livecd/unattend.inf DESTINATION reactos NO_CAB FOR livecd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/preinstall/unattend.inf DESTINATION reactos FOR preinstall)

# LiveImage shortcuts
add_custom_target(livecd_links)
function(add_livecd_shortcut name path)
    # Only handle DESTINATION and FOR; transfer all the other parameters verbatim to add_link()
    cmake_parse_arguments(_shortcut "" "" "DESTINATION;FOR" ${ARGN})
    if(NOT _shortcut_DESTINATION)
        message(FATAL_ERROR "You must provide at least one destination")
    endif()
    if(NOT _shortcut_FOR)
        set(_shortcut_FOR livecd preinstall)
    endif()

    add_link(${name} ${path} ${_shortcut_UNPARSED_ARGUMENTS})
    # Only on CMake 3.20+: target_sources(livecd_links PRIVATE ...)
    set_property(TARGET livecd_links APPEND PROPERTY SOURCES "${CMAKE_CURRENT_BINARY_DIR}/${name}.lnk")

    foreach(dest ${_shortcut_DESTINATION})
        add_cd_file(FILE "${CMAKE_CURRENT_BINARY_DIR}/${name}.lnk"
                    TARGET livecd_links
                    DESTINATION ${dest}
                    FOR ${_shortcut_FOR})
    endforeach()
endfunction()

# Win32: Use pseudo-escape hacks to work-around variables expansion by CMD.EXE
if(CMAKE_HOST_WIN32)
    macro(cmdenvvar var name used_in_quotes)
        if(${used_in_quotes})
            set(${var} "%^${name}^%") # The name itself is surrounded by '^'
        else()
            set(${var} "^%${name}^%") # The '%' are pseudo-escaped to '^%'
        endif()
    endmacro()
else()
    macro(cmdenvvar var name used_in_quotes)
        set(${var} "%${name}%")
    endmacro()
endif()

cmdenvvar(envvar_systemroot "SystemRoot" FALSE)
cmdenvvar(envvar_homedrive  "HOMEDRIVE"  FALSE)
cmdenvvar(envvar_homepath   "HOMEPATH"   FALSE)

## NOTE: What would be nice is to create this list using /media/inf/shortcuts.inf
## and taking their default english translation!
set(dir_allusers_desktop        "Users/Public/Desktop")
set(dir_startmenu_programs      "ProgramData/Microsoft/Windows/Start Menu/Programs")
set(dir_startmenu_admintools    "${dir_startmenu_programs}/Administrative Tools")
set(dir_startmenu_accessories   "${dir_startmenu_programs}/Accessories")
set(dir_startmenu_games         "${dir_startmenu_programs}/Games")
set(dir_startmenu_accessibility "${dir_startmenu_accessories}/Accessibility")
set(dir_startmenu_comms         "${dir_startmenu_accessories}/Communications")
set(dir_startmenu_entertainment "${dir_startmenu_accessories}/Entertainment")
set(dir_startmenu_systemtools   "${dir_startmenu_accessories}/System Tools")
set(dir_quicklaunch             "reactos/system32/config/systemprofile/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch")

cmdenvvar(envvar_systemdrive "SystemDrive" TRUE)
cmdenvvar(envvar_archdir     "PROCESSOR_ARCHITECTURE:x86=I386" TRUE)
add_livecd_shortcut("Install LiberNT"
    "shell:system\\cmd.exe"
    CMDLINE_ARGS "/D /E:ON /C \"start ${envvar_systemdrive}\\${envvar_archdir}\\libernt.exe\""
    ICON "${envvar_systemdrive}\\${ARCH}\\libernt.exe"
    MINIMIZE
    DESTINATION "${dir_allusers_desktop}")
add_livecd_shortcut("Finish Setup"
    "shell:system\\oobe\\oobe.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_programs}"
    FOR preinstall)

add_livecd_shortcut("Read Me"
    "shell:windows\\readme.txt"
    ICON "${envvar_systemroot}\\system32\\shell32.dll" ICON_INDEX -152
    DESTINATION "${dir_allusers_desktop}")
add_livecd_shortcut("LiberNT Explorer"
    "shell:windows\\explorer.exe" ICON_INDEX 1
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_programs}" "${dir_quicklaunch}")
add_livecd_shortcut("Terminal"
    "shell:system\\terminal.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}" "${dir_quicklaunch}")
add_livecd_shortcut("Command Prompt"
    "shell:system\\cmd.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Device Manager"
    "shell:system\\devmgmt.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Disk Management"
    "shell:system\\diskmgmt.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Event Viewer"
    "shell:system\\eventvwr.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Service Manager"
    "shell:system\\servman.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("System Configuration"
    "shell:system\\msconfig.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Magnify"
    "shell:system\\magnify.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_accessibility}")
add_livecd_shortcut("On-Screen Keyboard"
    "shell:system\\osk.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_accessibility}")
add_livecd_shortcut("Remote Desktop Connection"
    "shell:system\\mstsc.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_comms}")
add_livecd_shortcut("Multimedia Player"
    "shell:system\\mplay32.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_entertainment}")
add_livecd_shortcut("Sound Recorder"
    "shell:system\\sndrec32.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_entertainment}")
add_livecd_shortcut("Character Map"
    "shell:system\\charmap.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Clipboard Viewer"
    "shell:system\\clipbrd.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Keyboard Layout Switcher"
    "shell:system\\kbswitch.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("LiberX Diagnostic"
    "shell:system\\dxdiag.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Registry Editor"
    "shell:windows\\regedit.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Task Manager"
    "shell:system\\taskmgr.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Task Manager 11"
    "shell:system\\taskmgr11.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("LntGet"
    "shell:system\\lntget.exe" ICON_INDEX 0 CMDLINE_ARGS "gui"
    DESTINATION "${dir_startmenu_programs}" "${dir_quicklaunch}")
add_livecd_shortcut("LiberNT Driver Installer"
    "shell:system\\lntdrv.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Optional Components"
    "shell:system\\oobe\\oobe.exe" ICON_INDEX 0 CMDLINE_ARGS "/components"
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Calculator"
    "shell:system\\calc.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Paint"
    "shell:system\\mspaint.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Notepad"
    "shell:system\\notepad.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("WordPad"
    "shell:system\\wordpad.exe" ICON_INDEX 0
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Solitaire"
    "shell:system\\sol.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_games}")
add_livecd_shortcut("Spider Solitaire"
    "shell:system\\spider.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_games}")
add_livecd_shortcut("WineMine"
    "shell:system\\winmine.exe" ICON_INDEX 0
    DESTINATION "${dir_startmenu_games}")
