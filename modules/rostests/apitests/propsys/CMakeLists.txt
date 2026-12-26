list(APPEND SOURCE
    PropertyDescriptionList.c
    PropertySchemaDump.c
    CanonicalValue.c
    ElementHelpers.c
    PropertyChange.c
    PSPropertyBag.c
    PropertyValue.c
    PropVariantInt.c
    SetStorageStores.c
    StoreHelpers.c
    VectorHelpers.c
    StringVectorBuffer.c
    testlist.c)

add_executable(propsys_apitest ${SOURCE})
set_module_type(propsys_apitest win32cui)
target_link_libraries(propsys_apitest ${PSEH_LIB} uuid)
add_importlibs(propsys_apitest propsys ole32 oleaut32 user32 msvcrt kernel32)
add_rostests_file(TARGET propsys_apitest)
