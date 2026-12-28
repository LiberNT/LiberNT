
project(taskmgr)

list(APPEND SOURCE
    theme.cpp
    render.cpp
    icons.cpp
    data.cpp
    gpu.cpp
    treelist.cpp
    menu.cpp
    controls.cpp
    dialogs.cpp
    page_processes.cpp
    page_performance.cpp
    page_apphistory.cpp
    page_startup.cpp
    page_users.cpp
    page_details.cpp
    page_services.cpp
    page_sensors.cpp
    page_settings.cpp
    main.cpp
    battery_telemetry.h
    hardware_text.h
    performance_layout.h
    shell_restart.h
    small_layout.h
    wheel_scroll.h
    app.h)

file(GLOB taskmgr_rc_deps res/*.*)
add_rc_deps(taskmgr11.rc ${taskmgr_rc_deps})
add_executable(taskmgr ${SOURCE} taskmgr11.rc)
set_module_type(taskmgr win32gui UNICODE)
target_link_libraries(taskmgr uuid wdmguid dx10guid cpprt)
add_dependencies(taskmgr d3d_idl_headers)
add_importlibs(taskmgr advapi32 user32 gdi32 gdiplus shlwapi ole32 oleaut32 psapi comctl32 dwmapi uxtheme msvcrt kernel32 ntdll)
add_delay_importlibs(taskmgr shell32 setupapi comdlg32 wtsapi32 iphlpapi ws2_32 version)
add_pch(taskmgr app.h SOURCE)
add_cd_file(TARGET taskmgr DESTINATION reactos/system32 FOR all)
