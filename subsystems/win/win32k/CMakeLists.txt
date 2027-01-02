
PROJECT(WIN32K)

include_directories(include)

add_subdirectory(watchdog)
add_subdirectory(win32kbase)
add_subdirectory(win32kfull)
add_subdirectory(win32k)
add_subdirectory(win32u)
add_subdirectory(w32kclient)
add_subdirectory(dwmkclient)
add_subdirectory(user32)
add_subdirectory(gdi32full)
add_subdirectory(gdi32)
add_subdirectory(imm32)
add_subdirectory(fontdrvhost)
add_subdirectory(winsrv)
add_subdirectory(cdd)
# TODO: discdd, the memory display of the sessions that do not own the console
