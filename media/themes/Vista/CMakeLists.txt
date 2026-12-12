set(base_style ${CMAKE_CURRENT_SOURCE_DIR}/../Win8/win8.msstyles)
find_program(VISUAL_STYLE_PYTHON NAMES python3 python REQUIRED NO_CMAKE_FIND_ROOT_PATH)

set(generated_art ${CMAKE_CURRENT_BINARY_DIR}/vista-art.rcinc)
foreach(image Caption MaxCaption Left Right Bottom Bar BarVertical Places Paper Orb OrbTop OrbMiddle
              BasicCaption BasicSmallCaption BasicMinCaption BasicMaxCaption BasicLeft BasicRight
              BasicPlaces BasicBottom BasicMin BasicMax BasicClose BasicSmallClose BasicRestore
              PushButton HeaderItem Min Max Restore Close SmallClose Task Quick Power Lock More User Search Program ProgramHot PlaceHot
              Tab Progress ProgressVert Track TrackVert Thumb ThumbVert SevenBar SevenBarVertical
              MetroBar MetroBarVertical PreviewBar PreviewBarVertical SevenTask
              MetroCaption MetroLeft MetroRight MetroBottom PreviewCaption PreviewLeft PreviewRight PreviewBottom
              MetroClose MetroSmallClose MetroMax MetroMin MetroClose12 MetroMin12 MetroMax12)
    list(APPEND generated_art ${CMAKE_CURRENT_BINARY_DIR}/glass/${image}.bmp)
endforeach()
foreach(glyph Close Max Min Restore Help)
    foreach(size 16 20 24)
        list(APPEND generated_art ${CMAKE_CURRENT_BINARY_DIR}/glass/Metro${glyph}${size}.bmp)
    endforeach()
endforeach()
set(styles Vista VistaBasic Win7 Win8 Win8Preview)
foreach(size NormalNormal LargeFontsNormal ExtraLargeNormal)
    list(APPEND base_sizes ${base_style}/textfiles/${size}.INI)
    foreach(style IN LISTS styles)
        list(APPEND generated_art ${CMAKE_CURRENT_BINARY_DIR}/${style}/textfiles/${size}_utf16.INI)
    endforeach()
endforeach()
add_custom_command(OUTPUT ${generated_art}
    COMMAND ${VISUAL_STYLE_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/compile_style.py
            ${base_style}/textfiles ${CMAKE_CURRENT_BINARY_DIR} ${styles}
    DEPENDS compile_style.py controls.py metro.py bitmaps.zip metro-glyphs.zip ${base_sizes}
    VERBATIM)
add_custom_target(desktop_style_resources DEPENDS ${generated_art})

function(add_desktop_style name target title description wallpaper)
    set(directory ${CMAKE_CURRENT_BINARY_DIR}/${name})
    configure_file(vista.rc ${directory}/style.rc @ONLY)
    set_source_files_properties(${directory}/style.rc PROPERTIES OBJECT_DEPENDS "${generated_art}")
    add_library(${target}.msstyles MODULE ${directory}/style.rc)
    target_include_directories(${target}.msstyles PRIVATE ${directory} ${CMAKE_CURRENT_BINARY_DIR} ${base_style})
    set_module_type(${target}.msstyles module)
    add_dependencies(${target}.msstyles xdk desktop_style_resources)
    set_target_properties(${target}.msstyles PROPERTIES SUFFIX "")
    add_cd_file(TARGET ${target}.msstyles DESTINATION reactos/Resources/Themes/${name} NAME_ON_CD ${name}.msstyles FOR all)
endfunction()

add_desktop_style(Vista vista "Vista Aero" "Glass frames, Quick Launch and a two-column Start menu" Aurora)
add_desktop_style(VistaBasic vistabasic "Vista Basic" "Opaque blue frames and a compact taskbar" Aurora)
add_desktop_style(Win7 win7 "Windows 7" "Glass frames and grouped taskbar icons" Daybreak)
add_desktop_style(Win8 windows8 "Windows 8" "Flat frames and a full-screen Start screen" Daisies)
target_compile_definitions(windows8.msstyles PRIVATE LIBERNT_METRO_STYLE)
add_cd_file(FILE ${base_style}/sources/fluentui-system-icons/LICENSE
            DESTINATION reactos/Resources/Themes/Win8 NAME_ON_CD Fluent-LICENSE.txt FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/UPSTREAM-LICENSES.txt DESTINATION reactos/Resources/Themes/Vista FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/ARTWORK.txt DESTINATION reactos/Resources/Themes/Vista FOR all)
