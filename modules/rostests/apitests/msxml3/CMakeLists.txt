
list(APPEND SOURCE
    AttributeXml.c
    CDataText.c
    CloneNode.c
    DocumentOrigin.c
    DocumentSafety.c
    ReferenceWhitespace.c
    SchemaCategoryRanges.c
    SchemaEncoding.c
    SchemaHexEscape.c
    SchemaLookahead.c
    SchemaQName.c
    SchemaUtf16Patterns.c
    SchemaWordBoundary.c
    SelectionRemoveAll.c
    StringCompare.c
    StylesheetProperties.c
    StylesheetScript.c
    TextNodeValue.c
    XPathId.c
    XsltOutput.c
    testlist.c)

add_executable(msxml3_apitest ${SOURCE})
target_link_libraries(msxml3_apitest uuid)
set_module_type(msxml3_apitest win32cui)
add_importlibs(msxml3_apitest ole32 oleaut32 urlmon ws2_32 msvcrt kernel32)
add_rostests_file(TARGET msxml3_apitest)
