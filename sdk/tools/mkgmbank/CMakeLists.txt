
add_host_tool(mkgmbank mkgmbank.c)
if(NOT CMAKE_HOST_WIN32)
    target_link_libraries(mkgmbank PRIVATE m)
endif()
