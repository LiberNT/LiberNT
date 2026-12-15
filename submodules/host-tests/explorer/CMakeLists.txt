# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Shell taskbar host regression tests
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_package(Python3 QUIET COMPONENTS Interpreter)
find_program(HOST_TEST_CXX NAMES c++ g++ clang++)
if(Python3_Interpreter_FOUND AND HOST_TEST_CXX)
    add_test(NAME explorer.tray_endsession COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tray-endsession-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cxx ${HOST_TEST_CXX})
    add_test(NAME explorer.notification_ticket COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/notification-ticket-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cxx ${HOST_TEST_CXX})
    add_test(NAME explorer.plasma_page_frame COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/plasma-page-frame-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cxx ${HOST_TEST_CXX})
endif()
