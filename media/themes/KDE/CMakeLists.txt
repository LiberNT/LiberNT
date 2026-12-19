file(GLOB_RECURSE KDE_THEME_FILES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
     ${CMAKE_CURRENT_SOURCE_DIR}/aurorae/*
     ${CMAKE_CURRENT_SOURCE_DIR}/color-schemes/*
     ${CMAKE_CURRENT_SOURCE_DIR}/Kvantum/*
     ${CMAKE_CURRENT_SOURCE_DIR}/plasma/*
     ${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/*)
list(APPEND KDE_THEME_FILES README.txt)

foreach(_file ${KDE_THEME_FILES})
    get_filename_component(_dir ${_file} DIRECTORY)
    if(_dir)
        set(_destination reactos/Resources/Themes/KDE/${_dir})
    else()
        set(_destination reactos/Resources/Themes/KDE)
    endif()
    add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/${_file} DESTINATION ${_destination} FOR all)
endforeach()
