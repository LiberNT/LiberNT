enable_language(CXX)
set(Pi ${LIBERNT_HOST_SOURCE_ROOT}/drivers/platform/rpi3winsync)
host_c_test(NAME audio.rpi_hdmi_platform SOURCE rpi-hdmi-platform-test.c COMPONENT ufx01000
    INCLUDES ${Pi}/reactos-compat/mailbox ${Pi}/reactos-compat ${Pi}/drivers/mailbox/bcm2836)
host_c_test(NAME audio.rpi_hdmi_resources SOURCE rpi-hdmi-resources-test.c)
host_c_test(NAME audio.rpi_pwm_clock SOURCE rpi-pwm-clock-test.cpp COMPONENT ufx01000
    INCLUDES ${Pi}/reactos-compat/pwm ${Pi}/reactos-compat ${Pi}/drivers/pwm/bcm2836)
host_c_test(NAME audio.wavert_refill SOURCE wavert-refill-test.cpp COMPONENT audioses)
foreach(MMDEVAPI_TEST client_capture client_clock early_position idle_event late_data limiter mute_channels oem_format padding render_gap reset_timer session_read software_volume)
    host_c_test(NAME audio.mmdevapi_${MMDEVAPI_TEST} SOURCE t_mmdevapi_${MMDEVAPI_TEST}.c COMPONENT audioses
        DEFINES _WINSOCK2API_ _WINSOCKAPI_ LIBS m pthread)
endforeach()
host_c_test(NAME audio.mmdevapi_session_records SOURCE t_mmdevapi_session_records.c COMPONENT audioses
    DEFINES _WINSOCK2API_ _WINSOCKAPI_ OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address m pthread)
host_c_test(NAME audio.systemsettings_sound_rates SOURCE t_systemsettings_sound_rates.cpp
    DEFINES _WINSOCK2API_ _WINSOCKAPI_)
add_library(render_engine_threads STATIC render_engine_threads.c)
host_c_test(NAME audio.render_engine_query SOURCE t_render_engine_query.c COMPONENT audioses
    DEFINES _WINSOCK2API_ _WINSOCKAPI_ LIBS render_engine_threads pthread)
foreach(ENGINE_TEST capture_shared_format render_slot_bounds)
    host_c_test(NAME audio.${ENGINE_TEST} SOURCE t_${ENGINE_TEST}.c COMPONENT audioses
        DEFINES _WINSOCK2API_ _WINSOCKAPI_ LIBS m)
    if(TARGET audio_${ENGINE_TEST})
        target_compile_options(audio_${ENGINE_TEST} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(audio_${ENGINE_TEST} PRIVATE -fsanitize=address,undefined)
    endif()
endforeach()
host_c_test(NAME audio.wavert_cyclic_refill SOURCE t_wavert_cyclic_refill.c COMPONENT audioses)
host_c_test(NAME audio.ks_bus_children SOURCE t_ks_bus_children.c COMPONENT ks)
host_c_test(NAME audio.ks_object_release SOURCE t_ks_object_release.c COMPONENT ks)
host_c_test(NAME audio.hdaudio_stream_states SOURCE t_hdaudio_stream_states.cpp COMPONENT hdaudio)
host_c_test(NAME audio.hdaudio_levels SOURCE t_hdaudio_levels.cpp COMPONENT hdaudio LIBS pthread)
host_c_test(NAME audio.hdaudbus_striping SOURCE t_hdaudbus_striping.cpp COMPONENT hdaudbus)
host_c_test(NAME audio.hdaudbus_device_information SOURCE t_hdaudbus_device_information.cpp COMPONENT hdaudbus)
host_c_test(NAME audio.hdaudbus_control_memory SOURCE t_hdaudbus_control_memory.cpp COMPONENT hdaudbus)
host_extract("${CMAKE_CURRENT_BINARY_DIR}/hdaudbus_nhlt.h" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/wdm/audio/hdaudbus/nhlt.cpp"
    BLOCKS "#define ACPI_RESOURCE_NAME_ADDRESS64" "} AML_RESOURCE_ADDRESS64" "void parseACPI(" "void parseACPI("
    FUNCTIONS NHLTQueryTableAddress parseACPIMemory64 parseACPI)
host_c_test(NAME audio.hdaudbus_nhlt SOURCE t_hdaudbus_nhlt.cpp COMPONENT hdaudbus INCLUDES "${CMAKE_CURRENT_BINARY_DIR}"
    SOURCES "${CMAKE_CURRENT_BINARY_DIR}/hdaudbus_nhlt.h")
host_c_test(NAME audio.portcls_queued_start SOURCE t_portcls_queued_start.cpp COMPONENT portcls)
