project(SHELL)

add_definitions(
    -DUNICODE
    -D_UNICODE)

if(DBG)
    add_definitions(-D_DEBUG=1)
endif()

list(APPEND SOURCE
    CTrackShellMenu.cpp
    foldersource.cpp
    menuband.cpp
    menuentry.cpp
    menuinput.cpp
    menulook.cpp
    menuopen.cpp
    menupane.cpp
    menupopup.cpp
    menusite.cpp
    menutracker.cpp
    mergedfolder.cpp
    systemsource.cpp)

add_library(shellmenu OBJECT ${SOURCE})
target_link_libraries(shellmenu PRIVATE atl_classes cppstl)
add_dependencies(shellmenu xdk psdk)
