# PROJECT:     LiberNT Build System
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build WinPR, FreeRDP, its server, its client and its Windows client from the freerdp feed
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

set(FREERDP_SOURCE_DIR "${REACTOS_SOURCE_DIR}/submodules/freerdp")
if(NOT EXISTS "${FREERDP_SOURCE_DIR}/libfreerdp/core/freerdp.c")
    message(FATAL_ERROR "FreeRDP: the freerdp feed is not checked out. "
        "Run scripts/feeds update freerdp, or use -DRDPSERVER_FROM_SOURCE=OFF.")
endif()
set(OPENH264_SOURCE_DIR "${REACTOS_SOURCE_DIR}/submodules/openh264")
if(NOT EXISTS "${OPENH264_SOURCE_DIR}/codec/api/wels/codec_api.h")
    message(FATAL_ERROR "FreeRDP: the openh264 feed is not checked out. "
        "Run scripts/feeds update openh264, or use -DRDPSERVER_FROM_SOURCE=OFF.")
endif()

find_program(FREERDP_GIT_EXECUTABLE git)
if(NOT FREERDP_GIT_EXECUTABLE)
    message(FATAL_ERROR "FreeRDP: Git is needed to apply submodules/freerdp-libernt.patch.")
endif()
set(_freerdp_patch "${REACTOS_SOURCE_DIR}/submodules/freerdp-libernt.patch")
execute_process(
    COMMAND "${FREERDP_GIT_EXECUTABLE}" rev-parse --absolute-git-dir
    WORKING_DIRECTORY "${FREERDP_SOURCE_DIR}"
    OUTPUT_VARIABLE _freerdp_git_dir
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
if(NOT _freerdp_git_dir)
    message(FATAL_ERROR "FreeRDP: ${FREERDP_SOURCE_DIR} is not a Git checkout of the freerdp feed.")
endif()
set(_freerdp_applied_patch "${_freerdp_git_dir}/libernt-applied.patch")
execute_process(
    COMMAND "${FREERDP_GIT_EXECUTABLE}" apply --reverse --check "${_freerdp_patch}"
    WORKING_DIRECTORY "${FREERDP_SOURCE_DIR}"
    RESULT_VARIABLE _freerdp_patch_applied
    OUTPUT_QUIET
    ERROR_QUIET)
if(NOT _freerdp_patch_applied EQUAL 0)
    if(EXISTS "${_freerdp_applied_patch}")
        execute_process(
            COMMAND "${FREERDP_GIT_EXECUTABLE}" apply --reverse "${_freerdp_applied_patch}"
            WORKING_DIRECTORY "${FREERDP_SOURCE_DIR}"
            RESULT_VARIABLE _freerdp_old_patch_result
            ERROR_VARIABLE _freerdp_old_patch_error)
        if(NOT _freerdp_old_patch_result EQUAL 0)
            message(FATAL_ERROR "FreeRDP: removing the previous patch failed: ${_freerdp_old_patch_error}")
        endif()
    endif()
    execute_process(
        COMMAND "${FREERDP_GIT_EXECUTABLE}" apply "${_freerdp_patch}"
        WORKING_DIRECTORY "${FREERDP_SOURCE_DIR}"
        RESULT_VARIABLE _freerdp_patch_result
        ERROR_VARIABLE _freerdp_patch_error)
    if(NOT _freerdp_patch_result EQUAL 0)
        message(FATAL_ERROR "FreeRDP: applying ${_freerdp_patch} failed: ${_freerdp_patch_error}")
    endif()
endif()
configure_file("${_freerdp_patch}" "${_freerdp_applied_patch}" COPYONLY)

add_definitions(
    -DFREERDP_EXPORTS
    -DWINPR_EXPORTS
    -DNDEBUG
    -DNONAMELESSUNION
    -DUNICODE
    -D_UNICODE
    -DWIN32_LEAN_AND_MEAN
    -DWINPR_DEFINE_ATTR_NODISCARD
    -DWITH_OPENSSL
    -DWITH_TIMEZONE_COMPILED
    -DWITH_VERBOSE_WINPR_ASSERT
    -D_CRT_SECURE_NO_WARNINGS
    -D_WINSOCK_DEPRECATED_NO_WARNINGS
    -D__STDC_NO_THREADS__=1
    -DWINPR_THREADPOOL_DEFAULT_MAX_COUNT=16
    -DWINPR_THREADPOOL_DEFAULT_MIN_COUNT=4
    -DYUV_TILE_SIZE=512
    -DWIN32
    -D_WINDOWS
    -D_REENTRANT
    -D_CRT_DECLARE_NONSTDC_NAMES=1
    -D_CRT_NONSTDC_NO_DEPRECATE
    -D_DLL -D__USE_CRTIMP)

include_directories(
    include
    winpr/include
    ${FREERDP_SOURCE_DIR}/include
    ${FREERDP_SOURCE_DIR}/winpr/include
    ${FREERDP_SOURCE_DIR}/libfreerdp/primitives
    ${FREERDP_SOURCE_DIR}/winpr/libwinpr/utils)

list(APPEND WINPR_SOURCE
    winpr/libwinpr/bcrypt/bcrypt.c
    winpr/libwinpr/clipboard/clipboard.c
    winpr/libwinpr/clipboard/synthetic.c
    winpr/libwinpr/clipboard/synthetic_file.c
    winpr/libwinpr/credentials/credentials.c
    winpr/libwinpr/crt/alignment.c
    winpr/libwinpr/crt/assert.c
    winpr/libwinpr/crt/buffer.c
    winpr/libwinpr/crt/conversion.c
    winpr/libwinpr/crt/memory.c
    winpr/libwinpr/crt/string.c
    winpr/libwinpr/crt/unicode.c
    winpr/libwinpr/crypto/cert.c
    winpr/libwinpr/crypto/cipher.c
    winpr/libwinpr/crypto/crypto.c
    winpr/libwinpr/crypto/hash.c
    winpr/libwinpr/crypto/rand.c
    winpr/libwinpr/dsparse/dsparse.c
    winpr/libwinpr/environment/environment.c
    winpr/libwinpr/error/error.c
    winpr/libwinpr/file/file.c
    winpr/libwinpr/file/generic.c
    winpr/libwinpr/file/namedPipeClient.c
    winpr/libwinpr/file/pattern.c
    winpr/libwinpr/handle/handle.c
    winpr/libwinpr/handle/nonehandle.c
    winpr/libwinpr/input/keycode.c
    winpr/libwinpr/input/scancode.c
    winpr/libwinpr/input/virtualkey.c
    winpr/libwinpr/interlocked/interlocked.c
    winpr/libwinpr/io/device.c
    winpr/libwinpr/io/io.c
    winpr/libwinpr/library/library.c
    winpr/libwinpr/memory/memory.c
    winpr/libwinpr/ncrypt/ncrypt.c
    winpr/libwinpr/nt/nt.c
    winpr/libwinpr/nt/ntstatus.c
    winpr/libwinpr/path/path.c
    winpr/libwinpr/path/shell.c
    winpr/libwinpr/pipe/pipe.c
    winpr/libwinpr/pool/callback.c
    winpr/libwinpr/pool/callback_cleanup.c
    winpr/libwinpr/pool/cleanup_group.c
    winpr/libwinpr/pool/io.c
    winpr/libwinpr/pool/pool.c
    winpr/libwinpr/pool/synch.c
    winpr/libwinpr/pool/timer.c
    winpr/libwinpr/pool/work.c
    winpr/libwinpr/registry/registry.c
    winpr/libwinpr/registry/registry_reg.c
    winpr/libwinpr/rpc/rpc.c
    winpr/libwinpr/security/security.c
    winpr/libwinpr/shell/shell.c
    winpr/libwinpr/smartcard/smartcard.c
    winpr/libwinpr/smartcard/smartcard_windows.c
    winpr/libwinpr/sspi/CredSSP/credssp.c
    winpr/libwinpr/sspi/Kerberos/kerberos.c
    winpr/libwinpr/sspi/NTLM/ntlm.c
    winpr/libwinpr/sspi/NTLM/ntlm_av_pairs.c
    winpr/libwinpr/sspi/NTLM/ntlm_compute.c
    winpr/libwinpr/sspi/NTLM/ntlm_message.c
    winpr/libwinpr/sspi/Negotiate/negotiate.c
    winpr/libwinpr/sspi/Schannel/schannel.c
    winpr/libwinpr/sspi/Schannel/schannel_openssl.c
    winpr/libwinpr/sspi/sspi.c
    winpr/libwinpr/sspi/sspi_export.c
    winpr/libwinpr/sspi/sspi_gss.c
    winpr/libwinpr/sspi/sspi_winpr.c
    winpr/libwinpr/sspicli/sspicli.c
    winpr/libwinpr/synch/address.c
    winpr/libwinpr/synch/barrier.c
    winpr/libwinpr/synch/critical.c
    winpr/libwinpr/synch/event.c
    winpr/libwinpr/synch/init.c
    winpr/libwinpr/synch/mutex.c
    winpr/libwinpr/synch/pollset.c
    winpr/libwinpr/synch/semaphore.c
    winpr/libwinpr/synch/sleep.c
    winpr/libwinpr/synch/timer.c
    winpr/libwinpr/synch/wait.c
    winpr/libwinpr/sysinfo/sysinfo.c
    winpr/libwinpr/thread/apc.c
    winpr/libwinpr/thread/argv.c
    winpr/libwinpr/thread/process.c
    winpr/libwinpr/thread/processor.c
    winpr/libwinpr/thread/procthreadattr.c
    winpr/libwinpr/thread/thread.c
    winpr/libwinpr/thread/tls.c
    winpr/libwinpr/timezone/TimeZoneNameMapUtils.c
    winpr/libwinpr/timezone/WindowsZones.c
    winpr/libwinpr/timezone/timezone.c
    winpr/libwinpr/utils/asn1/asn1.c
    winpr/libwinpr/utils/atexit.c
    winpr/libwinpr/utils/cmdline.c
    winpr/libwinpr/utils/collections/ArrayList.c
    winpr/libwinpr/utils/collections/BitStream.c
    winpr/libwinpr/utils/collections/BufferPool.c
    winpr/libwinpr/utils/collections/CountdownEvent.c
    winpr/libwinpr/utils/collections/HashTable.c
    winpr/libwinpr/utils/collections/LinkedList.c
    winpr/libwinpr/utils/collections/ListDictionary.c
    winpr/libwinpr/utils/collections/MessagePipe.c
    winpr/libwinpr/utils/collections/MessageQueue.c
    winpr/libwinpr/utils/collections/Object.c
    winpr/libwinpr/utils/collections/ObjectPool.c
    winpr/libwinpr/utils/collections/PubSub.c
    winpr/libwinpr/utils/collections/Queue.c
    winpr/libwinpr/utils/collections/Stack.c
    winpr/libwinpr/utils/collections/StreamPool.c
    winpr/libwinpr/utils/debug.c
    winpr/libwinpr/utils/image.c
    winpr/libwinpr/utils/ini.c
    winpr/libwinpr/utils/json/json-stub.c
    winpr/libwinpr/utils/json/json.c
    winpr/libwinpr/utils/ntlm.c
    winpr/libwinpr/utils/print.c
    winpr/libwinpr/utils/sam.c
    winpr/libwinpr/utils/ssl.c
    winpr/libwinpr/utils/stream.c
    winpr/libwinpr/utils/strlst.c
    winpr/libwinpr/utils/windows/debug.c
    winpr/libwinpr/utils/winpr.c
    winpr/libwinpr/utils/wlog/Appender.c
    winpr/libwinpr/utils/wlog/BinaryAppender.c
    winpr/libwinpr/utils/wlog/CallbackAppender.c
    winpr/libwinpr/utils/wlog/ConsoleAppender.c
    winpr/libwinpr/utils/wlog/DataMessage.c
    winpr/libwinpr/utils/wlog/FileAppender.c
    winpr/libwinpr/utils/wlog/ImageMessage.c
    winpr/libwinpr/utils/wlog/Layout.c
    winpr/libwinpr/utils/wlog/Message.c
    winpr/libwinpr/utils/wlog/PacketMessage.c
    winpr/libwinpr/utils/wlog/UdpAppender.c
    winpr/libwinpr/utils/wlog/wlog.c
    winpr/libwinpr/winsock/winsock.c
    winpr/libwinpr/wtsapi/wtsapi.c
    winpr/libwinpr/wtsapi/wtsapi_win32.c)

list(APPEND FREERDP_SOURCE
    libfreerdp/cache/bitmap.c
    libfreerdp/cache/brush.c
    libfreerdp/cache/cache.c
    libfreerdp/cache/glyph.c
    libfreerdp/cache/nine_grid.c
    libfreerdp/cache/offscreen.c
    libfreerdp/cache/palette.c
    libfreerdp/cache/persistent.c
    libfreerdp/cache/pointer.c
    libfreerdp/codec/audio.c
    libfreerdp/codec/bitmap.c
    libfreerdp/codec/bulk.c
    libfreerdp/codec/clear.c
    libfreerdp/codec/color.c
    libfreerdp/codec/dsp.c
    libfreerdp/codec/h264.c
    libfreerdp/codec/h264_openh264.c
    libfreerdp/codec/interleaved.c
    libfreerdp/codec/jpeg.c
    libfreerdp/codec/mppc.c
    libfreerdp/codec/ncrush.c
    libfreerdp/codec/neon/nsc_neon.c
    libfreerdp/codec/neon/rfx_neon.c
    libfreerdp/codec/nsc.c
    libfreerdp/codec/nsc_encode.c
    libfreerdp/codec/planar.c
    libfreerdp/codec/progressive.c
    libfreerdp/codec/region.c
    libfreerdp/codec/rfx.c
    libfreerdp/codec/rfx_decode.c
    libfreerdp/codec/rfx_dwt.c
    libfreerdp/codec/rfx_encode.c
    libfreerdp/codec/rfx_quantization.c
    libfreerdp/codec/rfx_rlgr.c
    libfreerdp/codec/sse/nsc_sse2.c
    libfreerdp/codec/sse/rfx_sse2.c
    libfreerdp/codec/video.c
    libfreerdp/codec/xcrush.c
    libfreerdp/codec/yuv.c
    libfreerdp/codec/zgfx.c
    libfreerdp/common/addin.c
    libfreerdp/common/assistance.c
    libfreerdp/common/settings.c
    libfreerdp/common/settings_getters.c
    libfreerdp/common/settings_str.c
    libfreerdp/core/aad.c
    libfreerdp/core/activation.c
    libfreerdp/core/autodetect.c
    libfreerdp/core/capabilities.c
    libfreerdp/core/channels.c
    libfreerdp/core/childsession.c
    libfreerdp/core/client.c
    libfreerdp/core/codecs.c
    libfreerdp/core/connection.c
    libfreerdp/core/credssp_auth.c
    libfreerdp/core/display.c
    libfreerdp/core/errbase.c
    libfreerdp/core/errconnect.c
    libfreerdp/core/errinfo.c
    libfreerdp/core/fastpath.c
    libfreerdp/core/freerdp.c
    libfreerdp/core/gateway/arm.c
    libfreerdp/core/gateway/http.c
    libfreerdp/core/gateway/ncacn_http.c
    libfreerdp/core/gateway/rdg.c
    libfreerdp/core/gateway/rpc.c
    libfreerdp/core/gateway/rpc_bind.c
    libfreerdp/core/gateway/rpc_client.c
    libfreerdp/core/gateway/rpc_fault.c
    libfreerdp/core/gateway/rts.c
    libfreerdp/core/gateway/rts_signature.c
    libfreerdp/core/gateway/tsg.c
    libfreerdp/core/gateway/websocket.c
    libfreerdp/core/gateway/wst.c
    libfreerdp/core/gcc.c
    libfreerdp/core/graphics.c
    libfreerdp/core/heartbeat.c
    libfreerdp/core/info.c
    libfreerdp/core/input.c
    libfreerdp/core/license.c
    libfreerdp/core/listener.c
    libfreerdp/core/mcs.c
    libfreerdp/core/message.c
    libfreerdp/core/metrics.c
    libfreerdp/core/multitransport.c
    libfreerdp/core/nego.c
    libfreerdp/core/nla.c
    libfreerdp/core/orders.c
    libfreerdp/core/peer.c
    libfreerdp/core/proxy.c
    libfreerdp/core/rdp.c
    libfreerdp/core/rdstls.c
    libfreerdp/core/redirection.c
    libfreerdp/core/security.c
    libfreerdp/core/server.c
    libfreerdp/core/settings.c
    libfreerdp/core/smartcardlogon.c
    libfreerdp/core/state.c
    libfreerdp/core/streamdump.c
    libfreerdp/core/surface.c
    libfreerdp/core/tcp.c
    libfreerdp/core/timer.c
    libfreerdp/core/timezone.c
    libfreerdp/core/tpdu.c
    libfreerdp/core/tpkt.c
    libfreerdp/core/transport.c
    libfreerdp/core/update.c
    libfreerdp/core/utils.c
    libfreerdp/core/window.c
    libfreerdp/crypto/base64.c
    libfreerdp/crypto/ber.c
    libfreerdp/crypto/cert_common.c
    libfreerdp/crypto/certificate.c
    libfreerdp/crypto/certificate_data.c
    libfreerdp/crypto/certificate_store.c
    libfreerdp/crypto/crypto.c
    libfreerdp/crypto/der.c
    libfreerdp/crypto/er.c
    libfreerdp/crypto/opensslcompat.c
    libfreerdp/crypto/per.c
    libfreerdp/crypto/privatekey.c
    libfreerdp/crypto/tls.c
    libfreerdp/crypto/x509_utils.c
    libfreerdp/gdi/bitmap.c
    libfreerdp/gdi/brush.c
    libfreerdp/gdi/clipping.c
    libfreerdp/gdi/dc.c
    libfreerdp/gdi/drawing.c
    libfreerdp/gdi/gdi.c
    libfreerdp/gdi/gfx.c
    libfreerdp/gdi/graphics.c
    libfreerdp/gdi/line.c
    libfreerdp/gdi/pen.c
    libfreerdp/gdi/region.c
    libfreerdp/gdi/shape.c
    libfreerdp/gdi/video.c
    libfreerdp/locale/keyboard.c
    libfreerdp/locale/keyboard_layout.c
    libfreerdp/locale/locale.c
    libfreerdp/primitives/neon/prim_YCoCg_neon.c
    libfreerdp/primitives/neon/prim_YUV_neon.c
    libfreerdp/primitives/neon/prim_colors_neon.c
    libfreerdp/primitives/opencl/prim_YUV_opencl.c
    libfreerdp/primitives/prim_YCoCg.c
    libfreerdp/primitives/prim_YUV.c
    libfreerdp/primitives/prim_add.c
    libfreerdp/primitives/prim_alphaComp.c
    libfreerdp/primitives/prim_andor.c
    libfreerdp/primitives/prim_colors.c
    libfreerdp/primitives/prim_copy.c
    libfreerdp/primitives/prim_set.c
    libfreerdp/primitives/prim_shift.c
    libfreerdp/primitives/prim_sign.c
    libfreerdp/primitives/primitives.c
    libfreerdp/primitives/sse/prim_YCoCg_ssse3.c
    libfreerdp/primitives/sse/prim_YUV_sse4.1.c
    libfreerdp/primitives/sse/prim_add_sse3.c
    libfreerdp/primitives/sse/prim_alphaComp_sse3.c
    libfreerdp/primitives/sse/prim_andor_sse3.c
    libfreerdp/primitives/sse/prim_colors_sse2.c
    libfreerdp/primitives/sse/prim_copy_sse4_1.c
    libfreerdp/primitives/sse/prim_set_sse2.c
    libfreerdp/primitives/sse/prim_shift_sse3.c
    libfreerdp/primitives/sse/prim_sign_ssse3.c
    libfreerdp/utils/channel_pdu_tracker.c
    libfreerdp/utils/cliprdr_utils.c
    libfreerdp/utils/drdynvc.c
    libfreerdp/utils/encoded_types.c
    libfreerdp/utils/gfx.c
    libfreerdp/utils/helpers.c
    libfreerdp/utils/http.c
    libfreerdp/utils/passphrase.c
    libfreerdp/utils/pcap.c
    libfreerdp/utils/profiler.c
    libfreerdp/utils/rdpdr_utils.c
    libfreerdp/utils/ringbuffer.c
    libfreerdp/utils/signal.c
    libfreerdp/utils/signal_win32.c
    libfreerdp/utils/smartcard_call.c
    libfreerdp/utils/smartcard_operations.c
    libfreerdp/utils/smartcard_pack.c
    libfreerdp/utils/stopwatch.c
    libfreerdp/utils/string.c
    libfreerdp/utils/warnings.c)

list(APPEND SERVER_SOURCE
    channels/disp/disp_common.c
    channels/disp/server/disp_main.c
    channels/drdynvc/server/drdynvc_main.c
    channels/rdpdr/server/rdpdr_main.c
    channels/rdpgfx/rdpgfx_common.c
    channels/rdpgfx/server/rdpgfx_main.c
    channels/server/channels.c
    server/common/server.c)

list(APPEND CLIENT_SOURCE
    channels/client/addin.c
    channels/client/generic_dynvc.c
    client/common/aad_helper.c
    client/common/client.c
    client/common/client_cliprdr_file.c
    client/common/cmdline.c
    client/common/file.c
    client/common/geometry.c
    client/common/oauth2.c
    client/common/smartcard_cli.c)

set(FREERDP_CLIENT_CHANNELS ainput audin cliprdr disp drdynvc drive encomsp rail rdpdr rdpei rdpgfx rdpsnd)
set(_ainput_entries DVCPluginEntry)
set(_ainput_sources ainput/client/ainput_main.c)
set(_audin_entries DVCPluginEntry)
set(_audin_subsystems winmm)
set(_audin_sources audin/client/audin_main.c audin/client/winmm/audin_winmm.c)
set(_cliprdr_entries VirtualChannelEntryEx)
set(_cliprdr_sources cliprdr/client/cliprdr_format.c cliprdr/client/cliprdr_main.c cliprdr/cliprdr_common.c)
set(_disp_entries DVCPluginEntry)
set(_disp_sources disp/client/disp_main.c disp/disp_common.c)
set(_drdynvc_entries VirtualChannelEntryEx)
set(_drdynvc_sources drdynvc/client/drdynvc_main.c)
set(_drive_entries DeviceServiceEntry)
set(_drive_sources drive/client/drive_file.c drive/client/drive_main.c)
set(_encomsp_entries VirtualChannelEntryEx)
set(_encomsp_sources encomsp/client/encomsp_main.c)
set(_rail_entries VirtualChannelEntryEx)
set(_rail_sources rail/client/client_rails.c rail/client/rail_main.c rail/client/rail_orders.c rail/rail_common.c)
set(_rdpdr_entries VirtualChannelEntryEx)
set(_rdpdr_sources rdpdr/client/devman.c rdpdr/client/irp.c rdpdr/client/rdpdr_capabilities.c rdpdr/client/rdpdr_main.c)
set(_rdpei_entries DVCPluginEntry)
set(_rdpei_sources rdpei/client/rdpei_main.c rdpei/rdpei_common.c)
set(_rdpgfx_entries DVCPluginEntry)
set(_rdpgfx_sources rdpgfx/client/rdpgfx_codec.c rdpgfx/client/rdpgfx_main.c rdpgfx/rdpgfx_common.c)
set(_rdpsnd_entries VirtualChannelEntryEx DVCPluginEntry)
set(_rdpsnd_subsystems winmm fake)
set(_rdpsnd_sources rdpsnd/client/rdpsnd_main.c rdpsnd/common/rdpsnd_common.c
    rdpsnd/client/winmm/rdpsnd_winmm.c rdpsnd/client/fake/rdpsnd_fake.c)

set(_VirtualChannelEntryEx_type STATIC_ENTRY_VCEX)
set(_VirtualChannelEntryEx_member csevcex)
set(_VirtualChannelEntryEx_import "extern BOOL VCAPITYPE @(PCHANNEL_ENTRY_POINTS_EX,PVOID);")
set(_DVCPluginEntry_type STATIC_ENTRY_DVC)
set(_DVCPluginEntry_member csedvc)
set(_DVCPluginEntry_import "extern UINT VCAPITYPE @(IDRDYNVC_ENTRY_POINTS* pEntryPoints);")
set(_DeviceServiceEntry_type STATIC_ENTRY_DSE)
set(_DeviceServiceEntry_member csedse)
set(_DeviceServiceEntry_import "extern UINT VCAPITYPE @(PDEVICE_SERVICE_ENTRY_POINTS pEntryPoints);")

set(CLIENT_STATIC_TYPEDEFS "")
set(CLIENT_STATIC_ENTRY_IMPORTS "")
set(CLIENT_STATIC_SUBSYSTEM_IMPORTS "")
set(CLIENT_STATIC_ENTRY_TABLES "")
set(CLIENT_STATIC_SUBSYSTEM_TABLES "")
set(CLIENT_STATIC_ENTRY_TABLES_LIST "extern const STATIC_ENTRY_TABLE CLIENT_STATIC_ENTRY_TABLES[];\nconst STATIC_ENTRY_TABLE CLIENT_STATIC_ENTRY_TABLES[] =\n{")
set(CLIENT_STATIC_ADDIN_TABLE "extern const STATIC_ADDIN_TABLE CLIENT_STATIC_ADDIN_TABLE[];\nconst STATIC_ADDIN_TABLE CLIENT_STATIC_ADDIN_TABLE[] =\n{")
set(_client_channel_include_dirs channels/client)
foreach(_entry VirtualChannelEntryEx DVCPluginEntry DeviceServiceEntry)
    set(_table "")
    foreach(_channel ${FREERDP_CLIENT_CHANNELS})
        if(_entry IN_LIST _${_channel}_entries)
            string(REPLACE "@" "${_channel}_${_entry}" _import "${_${_entry}_import}")
            string(APPEND CLIENT_STATIC_ENTRY_IMPORTS "\n${_import}")
            string(APPEND _table "\n\t{ \"${_channel}\", ${_channel}_${_entry} },")
        endif()
    endforeach()
    string(APPEND CLIENT_STATIC_ENTRY_TABLES
        "\nextern const ${_${_entry}_type} CLIENT_${_entry}_TABLE[];\nconst ${_${_entry}_type} CLIENT_${_entry}_TABLE[] =\n{"
        "${_table}\n\t{ nullptr, nullptr }\n};")
    string(APPEND CLIENT_STATIC_ENTRY_TABLES_LIST
        "\n\t{ \"${_entry}\", { .${_${_entry}_member} = CLIENT_${_entry}_TABLE } },")
endforeach()
string(APPEND CLIENT_STATIC_ENTRY_TABLES_LIST "\n\t{ nullptr, { .cse = nullptr } }\n};")
foreach(_channel ${FREERDP_CLIENT_CHANNELS})
    string(TOUPPER "CLIENT_${_channel}_SUBSYSTEM_TABLE" _subsystem_table)
    string(APPEND CLIENT_STATIC_SUBSYSTEM_TABLES
        "\nextern const STATIC_SUBSYSTEM_ENTRY ${_subsystem_table}[];\nconst STATIC_SUBSYSTEM_ENTRY ${_subsystem_table}[] =\n{")
    foreach(_subsystem ${_${_channel}_subsystems})
        set(_subsystem_entry "${_subsystem}_freerdp_${_channel}_client_subsystem_entry")
        string(APPEND CLIENT_STATIC_SUBSYSTEM_IMPORTS "\nextern UINT VCAPITYPE ${_subsystem_entry}(void*);")
        string(APPEND CLIENT_STATIC_SUBSYSTEM_TABLES "\n\t{ \"${_subsystem}\", \"\", ${_subsystem_entry} },")
    endforeach()
    string(APPEND CLIENT_STATIC_SUBSYSTEM_TABLES "\n\t{ nullptr, nullptr, nullptr }\n};")
    foreach(_entry ${_${_channel}_entries})
        string(APPEND CLIENT_STATIC_ADDIN_TABLE
            "\n\t{ \"${_channel}\", \"${_entry}\", { .${_${_entry}_member} = ${_channel}_${_entry} }, ${_subsystem_table} },")
    endforeach()
    foreach(_source ${_${_channel}_sources})
        list(APPEND CLIENT_SOURCE channels/${_source})
        get_filename_component(_directory channels/${_source} DIRECTORY)
        list(APPEND _client_channel_include_dirs ${_directory})
    endforeach()
endforeach()
string(APPEND CLIENT_STATIC_ADDIN_TABLE "\n\t{ nullptr, nullptr, { .cse = nullptr }, nullptr }\n};")
configure_file(${FREERDP_SOURCE_DIR}/channels/client/tables.c.in ${CMAKE_CURRENT_BINARY_DIR}/tables.c)
list(REMOVE_DUPLICATES _client_channel_include_dirs)
list(TRANSFORM _client_channel_include_dirs PREPEND "${FREERDP_SOURCE_DIR}/")

list(TRANSFORM WINPR_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/")
list(TRANSFORM FREERDP_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/")
list(TRANSFORM SERVER_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/")
list(TRANSFORM CLIENT_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/")
set(WFREERDP_SOURCE wf_channels.c wf_client.c wf_cliprdr.c wf_defaults.c wf_event.c wf_floatbar.c wf_gdi.c wf_graphics.c
    wf_rail.c)
list(TRANSFORM WFREERDP_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/client/Windows/")

add_library(winpr ${WINPR_SOURCE})
add_library(freerdp ${FREERDP_SOURCE})
add_library(freerdp-server ${SERVER_SOURCE})
add_library(freerdp-client ${CLIENT_SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/tables.c)
add_library(wfreerdp ${WFREERDP_SOURCE})
target_include_directories(freerdp-server PRIVATE ${FREERDP_SOURCE_DIR}/channels/rdpgfx)
target_include_directories(freerdp PRIVATE ${OPENH264_SOURCE_DIR}/codec/api)
target_include_directories(freerdp-client PRIVATE ${_client_channel_include_dirs})
target_compile_definitions(freerdp-client PRIVATE [[CMAKE_EXECUTABLE_SUFFIX=".exe"]])
target_include_directories(wfreerdp SYSTEM PUBLIC ${FREERDP_SOURCE_DIR}/client/Windows)
target_compile_definitions(wfreerdp PRIVATE __STDC_NO_THREADS__=1 NONAMELESSUNION UNICODE _UNICODE WIN32_LEAN_AND_MEAN
    WINPR_DEFINE_ATTR_NODISCARD WITH_PROGRESS_BAR WITH_WINDOWS_CERT_STORE WITH_WIN_CONSOLE)

foreach(_target winpr freerdp freerdp-server freerdp-client wfreerdp)
    if(NOT MSVC)
        target_compile_options(${_target} PRIVATE -w -std=gnu11 -Wno-error=incompatible-pointer-types)
    endif()
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${_target} PRIVATE -fno-autolink -Wno-error=incompatible-function-pointer-types)
    endif()
    target_include_directories(${_target} SYSTEM PUBLIC include winpr/include
        ${FREERDP_SOURCE_DIR}/include ${FREERDP_SOURCE_DIR}/winpr/include)
    target_compile_definitions(${_target} PRIVATE
        [[WINPR_RESOURCE_ROOT=""]]
        [[WINPR_TIMEZONE_FILE=""]]
        [[EXT_PATH=""]])
    add_dependencies(${_target} psdk)
endforeach()

target_link_libraries(winpr libssl libcrypto)
target_link_libraries(freerdp winpr)
target_link_libraries(freerdp-server freerdp)
target_link_libraries(freerdp-client freerdp)
target_link_libraries(wfreerdp freerdp-client)
