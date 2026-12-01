
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/subsys)
add_executable(session_apitest FocusExit.c HookExit.c InitFailure.c KeyboardExit.c PowerCallout.c LogonEnds.c StartSession.c StationRoot.c testlist.c)
target_link_libraries(session_apitest smlib)
set_module_type(session_apitest win32cui)
add_importlibs(session_apitest advapi32 cfgmgr32 secur32 user32 wtsapi32 kernel32 ntdll msvcrt)
add_rostests_file(TARGET session_apitest)

add_executable(session_child child.c)
set_module_type(session_child win32gui UNICODE)
add_importlibs(session_child user32 gdi32 kernel32 msvcrt)
add_rostests_file(TARGET session_child)

add_executable(session_hookchild hookchild.c)
set_module_type(session_hookchild win32gui UNICODE)
add_importlibs(session_hookchild user32 kernel32 ntdll msvcrt)
add_rostests_file(TARGET session_hookchild)

add_executable(session_station station.c)
set_module_type(session_station win32gui UNICODE)
add_importlibs(session_station user32 advapi32 kernel32 ntdll msvcrt)
add_rostests_file(TARGET session_station)

add_executable(session_inheritor inheritor.c)
set_module_type(session_inheritor win32cui UNICODE)
add_importlibs(session_inheritor kernel32 msvcrt)
add_rostests_file(TARGET session_inheritor)

add_executable(session_display display.c)
set_module_type(session_display win32gui UNICODE)
add_importlibs(session_display user32 kernel32 msvcrt)
add_rostests_file(TARGET session_display)

add_executable(session_guichild guichild.c)
set_module_type(session_guichild win32gui UNICODE)
add_importlibs(session_guichild user32 kernel32 msvcrt)
add_rostests_file(TARGET session_guichild)

add_executable(session_comchild comchild.c)
target_link_libraries(session_comchild uuid)
set_module_type(session_comchild win32gui UNICODE)
add_importlibs(session_comchild ole32 advapi32 kernel32 msvcrt)
add_rostests_file(TARGET session_comchild)
