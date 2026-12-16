host_c_test(NAME pci.registry_type SOURCE t_registry_type.c COMPONENT pci)
host_c_test(NAME pci.pcix_utils SOURCE t_pcix_utils.c COMPONENT pcix LIBS pthread TIMEOUT 20)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME pci.power_delay COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/pcix-power-delay-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
