set(base_style ${CMAKE_CURRENT_SOURCE_DIR}/../Win8/win8.msstyles)
find_program(VISUAL_STYLE_PYTHON NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)

set(generated_art ${CMAKE_CURRENT_BINARY_DIR}/vista-art.rcinc)
foreach(image Caption MaxCaption Left Right Bottom Bar BarVertical Places Paper Orb OrbTop OrbMiddle
              BasicCaption BasicSmallCaption BasicMinCaption BasicMaxCaption BasicLeft BasicRight
              BasicPlaces BasicBottom BasicMin BasicMax BasicClose BasicSmallClose BasicRestore
              PushButton HeaderItem Min Max Restore Close SmallClose Task Quick Power Lock More User Search Program ProgramHot PlaceHot)
    list(APPEND generated_art ${CMAKE_CURRENT_BINARY_DIR}/glass/${image}.bmp)
endforeach()
foreach(size NormalNormal LargeFontsNormal ExtraLargeNormal)
    list(APPEND base_sizes ${base_style}/textfiles/${size}.INI)
    list(APPEND generated_art ${CMAKE_CURRENT_BINARY_DIR}/textfiles/${size}_utf16.INI)
endforeach()
add_custom_command(OUTPUT ${generated_art}
    COMMAND ${VISUAL_STYLE_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/compile_style.py
            ${base_style}/textfiles ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS compile_style.py bitmaps.zip ${base_sizes}
    VERBATIM)
set_source_files_properties(vista.rc PROPERTIES OBJECT_DEPENDS "${generated_art}")
add_library(vista.msstyles MODULE vista.rc)
target_include_directories(vista.msstyles PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${base_style})
set_module_type(vista.msstyles module)
add_dependencies(vista.msstyles xdk)
set_target_properties(vista.msstyles PROPERTIES SUFFIX "")
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/UPSTREAM-LICENSES.txt DESTINATION reactos/Resources/Themes/Vista FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/ARTWORK.txt DESTINATION reactos/Resources/Themes/Vista FOR all)
add_cd_file(TARGET vista.msstyles DESTINATION reactos/Resources/Themes/Vista NAME_ON_CD Vista.msstyles FOR all)
