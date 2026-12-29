spec2def(hal.dll ../hal.spec ADD_IMPORTLIB)

add_library(hal MODULE
    halalpha.c
    ${CMAKE_CURRENT_BINARY_DIR}/hal.def)
set_module_type(hal kerneldll ENTRYPOINT 0)
target_compile_definitions(hal PRIVATE _NTHAL_ _NTHALDLL_)
target_include_directories(hal PRIVATE ${REACTOS_SOURCE_DIR}/ntos/include)
add_dependencies(hal xdk psdk bugcodes)
add_cd_file(TARGET hal DESTINATION reactos/system32 NO_CAB FOR all)
