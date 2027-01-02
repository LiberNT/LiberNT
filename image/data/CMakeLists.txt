

# Setup settings file
add_cd_file(FILE ${LIBERNT_BINARY_DIR}/boot/bootdata/txtsetup.$<CONFIG>.sif DESTINATION libernt NO_CAB NAME_ON_CD txtsetup.sif FOR bootcd)
add_cd_file(FILE ${LIBERNT_BINARY_DIR}/boot/bootdata/txtsetup.$<CONFIG>.sif DESTINATION ${ARCH} NAME_ON_CD txtsetup.sif FOR preinstall)

add_custom_target(converted_caroots_inf DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf)
utf16le_convert(${CMAKE_CURRENT_SOURCE_DIR}/caroots.inf ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf)
add_cd_file(TARGET converted_caroots_inf FILE ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf DESTINATION libernt NO_CAB FOR bootcd)
add_cd_file(TARGET converted_caroots_inf FILE ${CMAKE_CURRENT_BINARY_DIR}/caroots.inf DESTINATION ${ARCH} FOR preinstall)

# Common hives
add_registry_inf(
    hivecls.inf
    hivedef.inf
    hivesft.inf
    hivesys.inf
    hivebcd.inf)

if(ARCH STREQUAL "arm64")
    add_registry_inf(hivesys_arm64.inf)
    if(RPI3_SUPPORT OR RPI4_SUPPORT OR RPI5_SUPPORT OR APPLE_SILICON_SUPPORT)
        add_registry_inf(hivesys_cyw43455.inf)
    endif()
    if(APPLE_SILICON_SUPPORT)
        add_registry_inf(hivesys_apple.inf)
    endif()
    if(RPI3_SUPPORT)
        add_registry_inf(hivesys_rpi3.inf)
    endif()
    if(RPI5_SUPPORT)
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

if(_NT_VALUE GREATER_EQUAL 2560)
    add_registry_inf(hivent10.inf)
endif()

if(ENABLE_WOW64)
    add_registry_inf(hivewow64.inf)
endif()

# Regtest
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/bootcdregtest/regtest.cmd DESTINATION libernt/bin FOR all)

# autorun.inf
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/autorun.inf DESTINATION root NO_CAB FOR bootcd livecd)

# icon.ico
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/icon.ico DESTINATION root NO_CAB FOR bootcd livecd)

# readme.txt
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/readme.txt DESTINATION root NO_CAB FOR bootcd livecd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/readme.txt DESTINATION libernt FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/system.ini DESTINATION libernt FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/win.ini DESTINATION libernt FOR all)

# Unattend
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/bootcd/unattend.inf DESTINATION libernt NO_CAB FOR bootcd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/livecd/unattend.inf DESTINATION libernt NO_CAB FOR livecd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/livecd/unattend.inf DESTINATION libernt NO_CAB FOR livecd)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/preinstall/unattend.inf DESTINATION libernt FOR preinstall)

# LiveImage shortcuts
add_custom_target(livecd_links)
function(add_livecd_shortcut name path)
    # Only handle TITLE, DESTINATION and FOR; transfer all the other parameters verbatim to add_link()
    cmake_parse_arguments(_shortcut "" "TITLE" "DESTINATION;FOR" ${ARGN})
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
        if(_shortcut_TITLE AND dest MATCHES "/Start Menu/")
            localize_livecd_item("${dest}" "${name}.lnk" ${_shortcut_TITLE})
        endif()
    endforeach()
endfunction()

# Give an item of a Start menu folder a translated name from shortcuts.inf, which shell32 has as resources,
# or the string of shell32 with the given number
set(_shortcut_ids_file ${LIBERNT_SOURCE_DIR}/dll/win32/shell32/shortcutnames.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_shortcut_ids_file})
file(STRINGS ${_shortcut_ids_file} _shortcut_ids)
function(localize_livecd_item folder item title)
    if(title MATCHES "^[0-9]+$")
        set(_id ${title})
    else()
        set(_ids ${_shortcut_ids})
        list(FILTER _ids INCLUDE REGEX "^${title} [0-9]+$")
        if(NOT _ids)
            message(FATAL_ERROR "${_shortcut_ids_file} has no ID for ${title}")
        endif()
        string(REGEX REPLACE "^.* " "" _id "${_ids}")
    endif()
    set_property(GLOBAL APPEND PROPERTY LOCALIZED_FOLDERS "${folder}")
    set_property(GLOBAL APPEND_STRING PROPERTY "LOCALIZED_NAMES ${folder}"
        "${item}=@%SystemRoot%\\system32\\shell32.dll,-${_id}\r\n")
endfunction()

function(add_livecd_localized_names)
    get_property(_folders GLOBAL PROPERTY LOCALIZED_FOLDERS)
    list(REMOVE_DUPLICATES _folders)
    foreach(folder ${_folders})
        get_property(_names GLOBAL PROPERTY "LOCALIZED_NAMES ${folder}")
        get_filename_component(_name "${folder}" NAME)
        set(_ini "${CMAKE_CURRENT_BINARY_DIR}/startmenu/${_name}.ini")
        file(CONFIGURE OUTPUT "${_ini}" CONTENT "[LocalizedFileNames]\r\n${_names}" @ONLY)
        add_cd_file(FILE "${_ini}" NAME_ON_CD desktop.ini DESTINATION "${folder}" FOR preinstall)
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
set(dir_startmenu_accessibility "${dir_startmenu_accessories}/Accessibility")
set(dir_startmenu_comms         "${dir_startmenu_accessories}/Communications")
set(dir_startmenu_systemtools   "${dir_startmenu_accessories}/System Tools")
set(dir_quicklaunch             "libernt/system32/config/systemprofile/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch")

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
    TITLE EXPLORER_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_programs}" "${dir_quicklaunch}")
add_livecd_shortcut("Terminal"
    "shell:system\\terminal.exe" ICON_INDEX 0
    TITLE TERMINAL_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}" "${dir_quicklaunch}")
add_livecd_shortcut("Command Prompt"
    "shell:system\\cmd.exe" ICON_INDEX 0
    TITLE CMD_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Defragment and Optimize Drives"
    "shell:system\\dfrgui.exe" ICON_INDEX 0
    TITLE DFRGUI_TITLE
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Device Manager"
    "shell:system\\devmgmt.exe" ICON_INDEX 0
    TITLE DEVMGMT_TITLE
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Disk Management"
    "shell:system\\diskmgmt.exe" ICON_INDEX 0
    TITLE DISKMGMT_TITLE
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Event Viewer"
    "shell:system\\eventvwr.exe" ICON_INDEX 0
    TITLE EVENTVWR_TITLE
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Service Manager"
    "shell:system\\servman.exe" ICON_INDEX 0
    TITLE SERVMAN_TITLE
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("System Configuration"
    "shell:system\\msconfig.exe" ICON_INDEX 0
    TITLE MSCONFIG_TITLE
    DESTINATION "${dir_startmenu_admintools}")
add_livecd_shortcut("Magnify"
    "shell:system\\magnify.exe" ICON_INDEX 0
    TITLE MAGNIFY_TITLE
    DESTINATION "${dir_startmenu_accessibility}")
add_livecd_shortcut("On-Screen Keyboard"
    "shell:system\\osk.exe" ICON_INDEX 0
    TITLE OSK_TITLE
    DESTINATION "${dir_startmenu_accessibility}")
add_livecd_shortcut("Remote Desktop Connection"
    "shell:system\\mstsc.exe" ICON_INDEX 0
    TITLE MSTSC_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_comms}")
add_livecd_shortcut("Character Map"
    "shell:system\\charmap.exe" ICON_INDEX 0
    TITLE CHARMAP_TITLE
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Keyboard Layout Switcher"
    "shell:system\\kbswitch.exe" ICON_INDEX 0
    TITLE KBSWITCH_TITLE
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("LiberX Diagnostic"
    "shell:system\\dxdiag.exe" ICON_INDEX 0
    TITLE DXDIAG_TITLE
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Registry Editor"
    "shell:windows\\regedit.exe" ICON_INDEX 0
    TITLE REGEDIT_TITLE
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Task Manager"
    "shell:system\\taskmgr.exe" ICON_INDEX 0
    TITLE TASKMGR_TITLE
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("LntGet"
    "shell:system\\lntget.exe" ICON_INDEX 0 CMDLINE_ARGS "gui"
    TITLE LNTGET_TITLE
    DESTINATION "${dir_startmenu_programs}" "${dir_quicklaunch}")
add_livecd_shortcut("LiberNT Driver Installer"
    "shell:system\\lntdrv.exe" ICON_INDEX 0
    TITLE LNTDRV_TITLE
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Optional Components"
    "shell:system\\oobe\\oobe.exe" ICON_INDEX 0 CMDLINE_ARGS "/components"
    TITLE COMPONENTS_TITLE
    DESTINATION "${dir_startmenu_systemtools}")
add_livecd_shortcut("Calculator"
    "shell:system\\calc.exe" ICON_INDEX 0
    TITLE CALC_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Capture"
    "shell:system\\capture.exe" ICON_INDEX 0
    TITLE CAPTURE_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Paint"
    "shell:system\\mspaint.exe" ICON_INDEX 0
    TITLE MSPAINT_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Sudoku"
    "shell:system\\sudoku.exe" ICON_INDEX 0
    TITLE SUDOKU_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")
add_livecd_shortcut("Notepad"
    "shell:system\\notepad.exe" ICON_INDEX 0
    TITLE NOTEPAD_TITLE
    WORKDIR "${envvar_homedrive}${envvar_homepath}"
    DESTINATION "${dir_startmenu_accessories}")


localize_livecd_item("${dir_startmenu_programs}" "Accessories" ACCESSORIES)
localize_livecd_item("${dir_startmenu_programs}" "Administrative Tools" 22982)
localize_livecd_item("${dir_startmenu_accessories}" "Accessibility" ACCESSIBILITY)
localize_livecd_item("${dir_startmenu_accessories}" "Communications" COMMUNICATIONS)
localize_livecd_item("${dir_startmenu_accessories}" "System Tools" SYSTOOLS)
add_livecd_localized_names()
