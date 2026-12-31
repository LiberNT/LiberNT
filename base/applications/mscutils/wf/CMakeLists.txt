
add_library(wf_model OBJECT model.c)
add_dependencies(wf_model psdk)

file(GLOB wf_rc_deps lang/*.rc)
add_rc_deps(wf.rc ${wf_rc_deps})
add_executable(wf main.c wf.rc $<TARGET_OBJECTS:wf_model>)
set_module_type(wf win32gui UNICODE)
target_link_libraries(wf uuid)
add_importlibs(wf user32 gdi32 comctl32 ole32 oleaut32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wf DESTINATION libernt/system32 FOR all)
