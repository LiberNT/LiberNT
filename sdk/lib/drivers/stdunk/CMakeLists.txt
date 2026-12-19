
add_library(stdunk stdunk.cpp delete.cpp new.cpp purecall.cpp)
set_target_cpp_properties(stdunk)
add_dependencies(stdunk bugcodes xdk)
