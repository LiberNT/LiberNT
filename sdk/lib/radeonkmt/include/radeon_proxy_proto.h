/*
 * PROJECT:     LiberNT Radeon DRM KVM Proxy Protocol
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared wire protocol between host radeon-drm-proxy (/dev/dri/renderD128)
 *              and guest LiberNT radeonkmt (no-reboot KVM GPU/UVD acceleration)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <stdint.h>

#define RDP_MAGIC               0x4D524452u /* "RDRM" little-endian */
#define RDP_VERSION             1u
#define RDP_DEFAULT_PORT        7645u
#define RDP_DEFAULT_HOST_IP     "10.0.2.2"
#define RDP_MAX_PAYLOAD         (64u * 1024u * 1024u)
#define RDP_IO_CHUNK_SIZE       (8u * 1024u * 1024u)
#define RDP_PREAD_DIFF_BLOCK    4096u
#define RDP_PREAD_DIFF_NO_DIFF  (1u << 0)
#define RDP_PREAD_BLK_RAW       0u
#define RDP_PREAD_BLK_RLE32     1u
#define RDP_MAX_CS_CHUNKS       16u
#define RDP_MAX_INFO_BYTES      128u

enum RdpCommand
{
    RDP_CMD_PING            = 1,
    RDP_CMD_VERSION         = 2,
    RDP_CMD_RADEON_INFO     = 3,
    RDP_CMD_GEM_INFO        = 4,
    RDP_CMD_GEM_CREATE      = 5,
    RDP_CMD_GEM_MMAP        = 6,
    RDP_CMD_GEM_WAIT_IDLE   = 7,
    RDP_CMD_GEM_BUSY        = 8,
    RDP_CMD_GEM_OP          = 9,
    RDP_CMD_GEM_SET_TILING  = 10,
    RDP_CMD_GEM_GET_TILING  = 11,
    RDP_CMD_GEM_SET_DOMAIN  = 12,
    RDP_CMD_GEM_VA          = 13,
    RDP_CMD_GEM_CLOSE       = 14,
    RDP_CMD_GEM_FLINK       = 15,
    RDP_CMD_GEM_OPEN        = 16,
    RDP_CMD_CS              = 17,
    RDP_CMD_BO_PWRITE       = 18,
    RDP_CMD_BO_PREAD        = 19,
    RDP_CMD_BO_PREAD_DIFF   = 20,
};

#if defined(_MSC_VER)
#pragma pack(push, 1)
#define RDP_PACKED
#else
#define RDP_PACKED __attribute__((packed))
#endif

typedef struct RDP_PACKED RdpHeader
{
    uint32_t magic;
    uint16_t version;
    uint16_t cmd;
    int32_t  status;      /* 0 on success, negative Linux errno on error */
    uint32_t payload_len;
} RdpHeader;

typedef struct RDP_PACKED RdpPingReply
{
    uint16_t vendor_id;
    uint16_t device_id;
    uint32_t uvd_working;
    uint64_t vram_size;
    uint64_t gtt_size;
} RdpPingReply;

typedef struct RDP_PACKED RdpVersionReply
{
    int32_t version_major;
    int32_t version_minor;
    int32_t version_patchlevel;
    char    name[32];
    char    date[32];
    char    desc[64];
} RdpVersionReply;

typedef struct RDP_PACKED RdpInfoReq
{
    uint32_t request;
    uint32_t value_size;  /* 4, 8, 64, or 128 */
    uint32_t in_u32;      /* input word for RING_WORKING / READ_REG / CRTC_FROM_ID */
    uint32_t pad;
} RdpInfoReq;

typedef struct RDP_PACKED RdpBoIoReq
{
    uint32_t handle;
    uint32_t length;
    uint64_t offset;
} RdpBoIoReq;

typedef struct RDP_PACKED RdpBoPreadDiffReq
{
    uint32_t handle;
    uint32_t length;
    uint64_t offset;
    uint32_t flags;
    uint32_t pad;
} RdpBoPreadDiffReq;

typedef struct RDP_PACKED RdpPreadDiffBlock
{
    uint32_t rel_off;   /* byte offset relative to req.offset */
    uint16_t raw_len;   /* decoded byte length (1..RDP_PREAD_DIFF_BLOCK) */
    uint16_t enc_len;   /* encoded byte length following this header */
    uint8_t  mode;      /* RDP_PREAD_BLK_RAW or RDP_PREAD_BLK_RLE32 */
    uint8_t  pad[3];
} RdpPreadDiffBlock;

typedef struct RDP_PACKED RdpCsReqHeader
{
    uint32_t num_chunks;
    uint32_t cs_id;
} RdpCsReqHeader;

typedef struct RDP_PACKED RdpCsChunkHeader
{
    uint32_t chunk_id;
    uint32_t length_dw;
} RdpCsChunkHeader;

typedef struct RDP_PACKED RdpCsReply
{
    uint32_t cs_id;
    uint32_t pad;
} RdpCsReply;

#if defined(_MSC_VER)
#pragma pack(pop)
#endif
