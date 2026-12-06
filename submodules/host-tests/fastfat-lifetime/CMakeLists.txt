find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(driver ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/fastfat)
set(header ${CMAKE_CURRENT_BINARY_DIR}/driver.inc)
add_custom_command(
    OUTPUT ${header}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/generate.py ${driver} ${header}
    DEPENDS generate.py ${driver}/create.c ${driver}/close.c
    VERBATIM)
add_executable(fastfat_lifetime lifetime.c ${header})
target_include_directories(fastfat_lifetime PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(fastfat_lifetime PRIVATE c_std_11)
add_test(NAME fastfat.lifetime COMMAND fastfat_lifetime)
