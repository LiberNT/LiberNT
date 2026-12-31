
list(APPEND ANSI_SOURCE
     bugcodes.mc)

list(APPEND UNICODE_SOURCE
     errcodes.mc
     net_msg.mc
     neteventmsg.mc
     netmsgmsg.mc
     ntiologc.mc
     ntstatus.mc
     pciclass.mc)

list(APPEND UNICODE_SOURCE_REALLY
     bootmsg.mc
     sacmsg.mc)

add_message_headers(ANSI ${ANSI_SOURCE})
# FIXME: this needs testing before switching to unicode
add_message_headers(UNICODE ${UNICODE_SOURCE})
add_message_headers(UNICODE ${UNICODE_SOURCE_REALLY})
add_message_headers(UNICODE RESOURCE_ONLY
    errcodes_bg.mc
    errcodes_de.mc
    errcodes_ja.mc
    errcodes_pl.mc
    errcodes_ro.mc
    errcodes_ru.mc
    errcodes_zh_cn.mc
    errcodes_zh_tw.mc)
