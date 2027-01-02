# PROJECT:     LiberNT Build System
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build WinPR, FreeRDP and its server for the RDP server from the freerdp feed
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>

set(FREERDP_SOURCE_DIR "${LIBERNT_SOURCE_DIR}/submodules/freerdp")
if(NOT EXISTS "${FREERDP_SOURCE_DIR}/libfreerdp/core/freerdp.c")
    message(FATAL_ERROR "FreeRDP: the freerdp feed is not checked out. "
        "Run scripts/feeds update freerdp, or use -DRDPSERVER_FROM_SOURCE=OFF.")
endif()
set(OPENH264_SOURCE_DIR "${LIBERNT_SOURCE_DIR}/submodules/openh264")
if(NOT EXISTS "${OPENH264_SOURCE_DIR}/codec/api/wels/codec_api.h")
    message(FATAL_ERROR "FreeRDP: the openh264 feed is not checked out. "
        "Run scripts/feeds update openh264, or use -DRDPSERVER_FROM_SOURCE=OFF.")
endif()

find_program(FREERDP_GIT_EXECUTABLE git)
if(NOT FREERDP_GIT_EXECUTABLE)
    message(FATAL_ERROR "FreeRDP: Git is needed to apply submodules/freerdp-libernt.patch.")
endif()
set(_freerdp_patch "${LIBERNT_SOURCE_DIR}/submodules/freerdp-libernt.patch")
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
    -DCLIPBOARD_FILE_MAX_RECURSION=512
    -DSTREAMPOOL_SIZE_LIMIT=0x1000000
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
    winpr/libwinpr/sspi/CredSSP/ntlm_rguard.c
    winpr/libwinpr/sspi/CredSSP/tsrequest.c
    winpr/libwinpr/sspi/Kerberos/kerberos.c
    winpr/libwinpr/sspi/NTLM/ntlm.c
    winpr/libwinpr/sspi/NTLM/ntlm_av_pairs.c
    winpr/libwinpr/sspi/NTLM/ntlm_compute.c
    winpr/libwinpr/sspi/NTLM/ntlm_message.c
    winpr/libwinpr/sspi/Negotiate/negotiate.c
    winpr/libwinpr/sspi/Schannel/schannel.c
    winpr/libwinpr/sspi/Schannel/schannel_openssl.c
    winpr/libwinpr/sspi/TSSSP/tsssp.c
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
    winpr/libwinpr/timezone/TimeZoneIanaAliases.c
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
    winpr/libwinpr/utils/com.c
    winpr/libwinpr/utils/config-readers.c
    winpr/libwinpr/utils/debug.c
    winpr/libwinpr/utils/i18n.c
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
    libfreerdp/codec/sse/planar_sse2.c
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
    libfreerdp/core/aad_cloud.c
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
    libfreerdp/core/gateway/gateway.c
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
    libfreerdp/core/plugin_services.c
    libfreerdp/core/proxy.c
    libfreerdp/core/rdp.c
    libfreerdp/core/rdstls.c
    libfreerdp/core/redirection.c
    libfreerdp/core/remote_shadow.c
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
    libfreerdp/core/tsssp.c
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
    libfreerdp/primitives/neon/prim_add_neon.c
    libfreerdp/primitives/neon/prim_colors_neon.c
    libfreerdp/primitives/neon/prim_shift_neon.c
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

list(TRANSFORM WINPR_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/")
list(TRANSFORM FREERDP_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/")
list(TRANSFORM SERVER_SOURCE PREPEND "${FREERDP_SOURCE_DIR}/")

add_library(winpr ${WINPR_SOURCE})
add_library(freerdp ${FREERDP_SOURCE})
add_library(freerdp-server ${SERVER_SOURCE})
target_include_directories(freerdp-server PRIVATE ${FREERDP_SOURCE_DIR}/channels/rdpgfx)
target_include_directories(freerdp PRIVATE ${OPENH264_SOURCE_DIR}/codec/api)

foreach(_target winpr freerdp freerdp-server)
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
