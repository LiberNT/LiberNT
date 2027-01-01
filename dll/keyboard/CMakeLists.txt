
list(APPEND _keyboard_layouts
    kbda1
    kbda2
    kbda3
    kbdal
    kbdarme
    kbdarmw
    kbdaze
    kbdazel
    kbdbe
    kbdbga
    kbdbgt
    kbdblr
    kbdbr
    kbdbu
    kbdbur
    kbdcan
    kbdcmk
    kbdcr
    kbdcz
    kbdcz1
    kbdda
    kbddv
    kbdeo
    kbdest
    kbdfa
    kbdfc
    kbdfi
    kbdfr
    kbdgeo
    kbdgerg
    kbdgneo
    kbdgr
    kbdgr1
    kbdgre1
    kbdgrist
    kbdhe
    kbdheb
    kbdhu
    kbdic
    kbdinasa
    kbdinben
    kbdindev
    kbdinguj
    kbdinmal
    kbdir
    kbdit
    kbdjpn
    kbdkaz
    kbdkor
    kbdla
    kbdlt1
    kbdlv
    kbdmac
    kbdne
    kbdno
    kbdpl
    kbdpl1
    kbdpo
    kbdro
    kbdrost
    kbdru
    kbdru1
    kbdsf
    kbdsg
    kbdsl
    kbdsl1
    kbdsp
    kbdsw
    kbdtat
    kbdth0
    kbdth1
    kbdth2
    kbdth3
    kbdtuf
    kbdtuq
    kbduk
    kbdur
    kbdurs
    kbdus
    kbdusa
    kbdusl
    kbdusr
    kbdusx
    kbduzb
    kbdvntc
    kbdycc
    kbdycl)

function(add_keyboard_layout _keyboard_layout _keyboard_source)
    spec2def(${_keyboard_layout}.dll ${_keyboard_source}/${_keyboard_source}.spec)

    add_library(${_keyboard_layout} MODULE
        ${_keyboard_source}/${_keyboard_source}.c
        ${_keyboard_source}/${_keyboard_source}.rc
        ${CMAKE_CURRENT_BINARY_DIR}/${_keyboard_layout}.def)

    target_include_directories(${_keyboard_layout} PRIVATE ${LIBERNT_SOURCE_DIR}/ntos/include)
    set_entrypoint(${_keyboard_layout} 0)
    if(NOT (MSVC AND ARCH STREQUAL "arm64"))
        set_image_base(${_keyboard_layout} 0x5FFF0000)
    endif()
    set_subsystem(${_keyboard_layout} native)

    if(MSVC)
        # Merge the .text and .rdata section into the .data section
        target_link_options(${_keyboard_layout} PRIVATE "/ignore:4254;/SECTION:.data,ER;/MERGE:.text=.data;/MERGE:.rdata=.data;/MERGE:.bss=.data;/MERGE:.edata=.data")
    elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND ARCH STREQUAL "arm")
        # LLD sets the Thumb bit on every address into an executable section, KbdTables and its tables included
        target_link_options(${_keyboard_layout} PRIVATE
            "SHELL:-Xlinker /MERGE:.rdata=.data -Xlinker /MERGE:.bss=.data")
    elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        # LLD's MinGW driver already merges .edata into .rdata, which is
        # merged into .data below.
        target_link_options(${_keyboard_layout} PRIVATE
            "SHELL:-Xlinker /ignore:4254 -Xlinker /SECTION:.data,ER -Xlinker /MERGE:.text=.data -Xlinker /MERGE:.rdata=.data -Xlinker /MERGE:.bss=.data")
    else()
        # Use a custom linker script
        target_link_options(${_keyboard_layout} PRIVATE "-Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/kbdlayout.lds")
    endif()

    # dynamic analysis switches
    if(STACK_PROTECTOR)
        target_compile_options(${_keyboard_layout} PRIVATE -fno-stack-protector)
    endif()

    if(RUNTIME_CHECKS)
        target_link_libraries(${_keyboard_layout} runtmchk)
    endif()

    add_dependencies(${_keyboard_layout} xdk)
    add_cd_file(TARGET ${_keyboard_layout} DESTINATION libernt/system32 FOR all)
    # The kernel loads the layouts itself, so its catalog lists them
    set_property(GLOBAL APPEND PROPERTY CI_SYSTEM_DRIVERS ${_keyboard_layout})
endfunction()

foreach(_keyboard_layout ${_keyboard_layouts})
    add_keyboard_layout(${_keyboard_layout} ${_keyboard_layout})
endforeach()

add_keyboard_layout(kbdur1 kbdur)
target_compile_definitions(kbdur1 PRIVATE KBDUR_ENHANCED)

add_keyboard_layout(kbdlvst kbdlv)
target_compile_definitions(kbdlvst PRIVATE KBDLV_STANDARD)

add_keyboard_layout(kbdmacst kbdmac)
target_compile_definitions(kbdmacst PRIVATE KBDMAC_STANDARD)

add_keyboard_layout(kbdgeoqw kbdgeo)
target_compile_definitions(kbdgeoqw PRIVATE KBDGEO_QWERTY)

add_keyboard_layout(kbdarmph kbdarme)
target_compile_definitions(kbdarmph PRIVATE KBDARM_PHONETIC)

add_keyboard_layout(kbdarmty kbdarmw)
target_compile_definitions(kbdarmty PRIVATE KBDARM_TYPEWRITER)

add_keyboard_layout(kbdfar kbdfa)
target_compile_definitions(kbdfar PRIVATE KBDFA_STANDARD)

add_keyboard_layout(kbdtt102 kbdtat)
target_compile_definitions(kbdtt102 PRIVATE KBDTAT_STANDARD)

add_keyboard_layout(kbdkyr kbdkaz)
target_compile_definitions(kbdkyr PRIVATE KBDKAZ_KYRGYZ)

add_keyboard_layout(kbdmon kbdru)
target_compile_definitions(kbdmon PRIVATE KBDRU_MONGOLIAN)

add_keyboard_layout(kbdtajik kbdkaz)
target_compile_definitions(kbdtajik PRIVATE KBDKAZ_TAJIK)

add_keyboard_layout(kbdturme kbdazel)
target_compile_definitions(kbdturme PRIVATE KBDAZEL_TURKMEN)

add_keyboard_layout(kbdbash kbdru1)
target_compile_definitions(kbdbash PRIVATE KBDRU1_BASHKIR)

add_keyboard_layout(kbdyak kbdru)
target_compile_definitions(kbdyak PRIVATE KBDRU_SAKHA)

add_keyboard_layout(kbdbhc kbdycc)
target_compile_definitions(kbdbhc PRIVATE KBDYCC_BOSNIAN_CYRILLIC)

add_keyboard_layout(kbdcher kbdus)
target_compile_definitions(kbdcher PRIVATE KBDUS_CHEROKEE_NATION)

add_keyboard_layout(kbdcherp kbdus)
target_compile_definitions(kbdcherp PRIVATE KBDUS_CHEROKEE_PHONETIC)

add_keyboard_layout(kbdiulat kbdus)
target_compile_definitions(kbdiulat PRIVATE KBDUS_INUKTITUT_LATIN)

add_keyboard_layout(kbdinuk2 kbdus)
target_compile_definitions(kbdinuk2 PRIVATE KBDUS_INUKTITUT_NAQITTAUT)

add_keyboard_layout(kbdinuk3 kbdus)
target_compile_definitions(kbdinuk3 PRIVATE KBDUS_INUKTITUT_NATTILIK)

add_keyboard_layout(kbdhaw kbdus)
target_compile_definitions(kbdhaw PRIVATE KBDUS_HAWAIIAN)

add_keyboard_layout(kbdnzl kbdus)
target_compile_definitions(kbdnzl PRIVATE KBDUS_AOTEAROA)

add_keyboard_layout(kbdsamno kbdno)
target_compile_definitions(kbdsamno PRIVATE KBDSAMI KBDSAMI_NORWEGIAN)

add_keyboard_layout(kbdsamsw kbdsw)
target_compile_definitions(kbdsamsw PRIVATE KBDSAMI)

add_keyboard_layout(kbdsamfi kbdsw)
target_compile_definitions(kbdsamfi PRIVATE KBDSAMI KBDSAMI_FINNISH)
