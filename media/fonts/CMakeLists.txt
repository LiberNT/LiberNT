
list(APPEND FONT_FILES
    arial.ttf
    arialbd.ttf
    arialbi.ttf
    ariali.ttf
    ariblk.ttf
    BIZUDGothic-Regular.ttf
    CascadiaCode-Bold.ttf
    CascadiaCode-BoldItalic.ttf
    CascadiaCode-Italic.ttf
    CascadiaCode-Regular.ttf
    CascadiaMono-Bold.ttf
    CascadiaMono-BoldItalic.ttf
    CascadiaMono-Italic.ttf
    CascadiaMono-Regular.ttf
    comic.ttf
    comicbd.ttf
    cour.ttf
    coure.fon
    courbd.ttf
    courbi.ttf
    couri.ttf
    framd.ttf
    framdit.ttf
    FreeSans.ttf
    FreeSansBold.ttf
    FreeSansBoldOblique.ttf
    FreeSansOblique.ttf
    FSEX301.ttf
    FSEX301-L2.ttf
    georgia.ttf
    georgiab.ttf
    georgiai.ttf
    georgiaz.ttf
    lucon.ttf
    Marlett.ttf
    micross.ttf
    Noto-COLRv1.ttf
    NotoEmoji.ttf
    NotoSans-Bold.ttf
    NotoSans-BoldItalic.ttf
    NotoSans-Italic.ttf
    NotoSans-Regular.ttf
    NotoSansJP-Regular.otf
    NotoSansKhmer-Bold.ttf
    NotoSansKhmer-Regular.ttf
    NotoSansKR-Regular.otf
    NotoSansSC-Regular.otf
    NotoSansSinhala-Bold.ttf
    NotoSansSinhala-Regular.ttf
    NotoSansTC-Regular.otf
    NotoSansThai-Bold.ttf
    NotoSansThai-Regular.ttf
    pala.ttf
    palab.ttf
    palabi.ttf
    palai.ttf
    SourceSansPro-Regular.ttf
    SourceSansPro-Bold.ttf
    SourceSansPro-BoldIt.ttf
    SourceSansPro-It.ttf
    #ssee874.fon # to be added (CORE-16165 and CORE-16166)
    #ssee1255.fon # to be added (CORE-16165 and CORE-16166)
    #ssee1256.fon # to be added (CORE-16165 and CORE-16166)
    #ssee1257.fon # to be added (CORE-16165 and CORE-16166)
    sserife.fon
    #sserifeg.fon # to be added (CORE-16165 and CORE-16166)
    #sserifer.fon # to be added (CORE-16165 and CORE-16166)
    #sserifet.fon # to be added (CORE-16165 and CORE-16166)
    segmdl2.ttf
    selawk.ttf
    selawkb.ttf
    selawkl.ttf
    selawksb.ttf
    selawksl.ttf
    symbol.ttf
    tahoma.ttf
    tahomabd.ttf
    times.ttf
    timesbd.ttf
    timesbi.ttf
    timesi.ttf
    trebuc.ttf
    trebucbd.ttf
    trebucbi.ttf
    trebucit.ttf
    UniVGA16.ttf
    verdanab.ttf
    verdanaz.ttf
    verdanai.ttf
    verdana.ttf
    vgaoem.fon
    vgasys.fon
    wingding.ttf)

foreach(item ${FONT_FILES})
    add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/${item}" DESTINATION libernt/Fonts FOR all)
endforeach(item)

add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/BIZUDGothic/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD BIZUDGothic-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSans/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSans-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSansJP/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSansJP-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSansKR/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSansKR-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSansSC/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSansSC-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSansTC/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSansTC-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSansThai/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSansThai-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSansKhmer/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSansKhmer-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoSansSinhala/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoSansSinhala-LICENSE.txt NO_CAB FOR all)
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoEmoji/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoEmoji-LICENSE.txt NO_CAB FOR all)

add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/NotoColorEmoji/LICENSE.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD NotoColorEmoji-LICENSE.txt NO_CAB FOR all)

add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/doc/Cascadia/OFL.txt"
    DESTINATION libernt/3rdParty NAME_ON_CD Cascadia-OFL.txt NO_CAB FOR all)
