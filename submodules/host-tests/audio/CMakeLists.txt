add_executable(rpi_hdmi_platform_test rpi-hdmi-platform-test.c)
add_test(NAME audio.rpi_hdmi_platform COMMAND rpi_hdmi_platform_test)
add_executable(rpi_hdmi_resources_test rpi-hdmi-resources-test.c)
add_test(NAME audio.rpi_hdmi_resources COMMAND rpi_hdmi_resources_test)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME audio.sysaudio_device_entry
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sysaudio-device-entry-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    foreach(BAG_CASE list_lock allocate)
        add_test(NAME audio.ks_object_bag.${BAG_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ks-object-bag-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --case ${BAG_CASE})
    endforeach()
endif()
enable_language(CXX)
add_executable(rpi_pwm_clock_test rpi-pwm-clock-test.cpp)
add_test(NAME audio.rpi_pwm_clock COMMAND rpi_pwm_clock_test)
add_executable(wavert_refill_test wavert-refill-test.cpp)
add_test(NAME audio.wavert_refill COMMAND wavert_refill_test)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME audio.ks_create
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ks-create-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    foreach(KS_CASE allocator clock filter filter_control filter_processing filter_factory pin device base_unknown
                    create_item_name)
        add_test(NAME audio.ks_release.${KS_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/ks-release-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --case ${KS_CASE})
    endforeach()
    foreach(HDA_CASE running tag again)
        add_test(NAME audio.hdaudbus_unregister.${HDA_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/hdaudbus-unregister-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cxx ${CMAKE_CXX_COMPILER} --case ${HDA_CASE})
    endforeach()
    foreach(NOTIFY_CASE delivered self idle)
        add_test(NAME audio.mmdevapi_unregister.${NOTIFY_CASE}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/mmdevapi-unregister-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER} --case ${NOTIFY_CASE})
    endforeach()
endif()
