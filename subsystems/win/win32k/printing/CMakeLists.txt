include_directories(include)

if(ARCH STREQUAL "loongarch64")
    add_compile_definitions(NATIVE_PRINT_ENVIRONMENT=L"${PRINTER_DRIVER_DIR}")
endif()

add_subdirectory(base)
add_subdirectory(drivers)
add_subdirectory(monitors)
add_subdirectory(processors)
add_subdirectory(providers)
