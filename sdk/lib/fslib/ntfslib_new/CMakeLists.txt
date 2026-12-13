add_library(ntfslib_new)
add_subdirectory(src)
add_dependencies(ntfslib_new psdk bugcodes)

target_include_directories(ntfslib_new
    PUBLIC include/public
    PRIVATE include/internal
)

if(ENABLE_KERNEL_ASAN OR ENABLE_KERNEL_KCSAN)
    get_target_property(ntfs_engine_sources ntfslib_new SOURCES)
    add_library(ntfslib_new_kernel STATIC ${ntfs_engine_sources})
    add_dependencies(ntfslib_new_kernel psdk bugcodes)
    target_include_directories(ntfslib_new_kernel PUBLIC include/public PRIVATE include/internal)
    add_kernel_ubsan(ntfslib_new_kernel)
endif()

add_subdirectory(env)
