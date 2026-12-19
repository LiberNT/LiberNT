add_subdirectory(bdasup)
add_subdirectory(ks)

# Only a 64-bit system has programs with another layout
if(ARCH MATCHES "64$")
    add_subdirectory(ksthunk)
endif()
add_subdirectory(streamci)
add_subdirectory(swenum)
