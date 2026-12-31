project(SHELL)

add_definitions(
    -DUNICODE
    -D_UNICODE)

if(DBG)
    add_definitions(-D_DEBUG=1) # CORE-17505
endif()

list(APPEND SOURCE
    CMenuDeskBar.cpp
    CMenuFocusManager.cpp
    CMenuSite.cpp
    CMergedFolder.cpp
    CStartMenu.cpp
    CTrackShellMenu.cpp
    menuband.cpp
    menufolder.cpp
    menuitems.cpp
    menuselect.cpp
    menutoolbar.cpp
    menutracking.cpp)

add_library(shellmenu OBJECT ${SOURCE})
target_link_libraries(shellmenu PRIVATE atl_classes cppstl)
add_dependencies(shellmenu xdk psdk)
