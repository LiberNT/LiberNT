/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DCE4/DCE5 (Evergreen / Northern Islands) AtomBIOS hardware modesetting
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <linux_compat.h>
#include <drm_compat.h>
#include <drm/radeon_drm.h>

#include "radeon.h"
#include "atom.h"
#include "atom-bits.h"
#include "evergreend.h"
#include "ni_reg.h"
#include "r500_reg.h"

#define DCE5_MAX_OUTPUTS 8

struct dce5_timing
{
    uint32_t width;
    uint32_t height;
    uint32_t clock_khz;
    uint16_t hdisplay;
    uint16_t hsync_start;
    uint16_t hsync_end;
    uint16_t htotal;
    uint16_t vdisplay;
    uint16_t vsync_start;
    uint16_t vsync_end;
    uint16_t vtotal;
    bool nhsync;
    bool nvsync;
};

struct dce5_output
{
    bool is_digital;
    bool linkb;
    uint8_t encoder_id;
    uint8_t dig_encoder;
    uint16_t connector_object_id;
    uint16_t device_tag;
    enum radeon_hpd_id hpd_id;
    bool connected;
};

/* Standard VESA / CEA-861 60 Hz progressive timings */
static const struct dce5_timing k_dce5_timings[] = {
    /* 800x600@60 (VESA DMT) */
    { 800, 600, 40000, 800, 840, 968, 1056, 600, 601, 605, 628, false, false },
    /* 1024x768@60 (VESA DMT) */
    { 1024, 768, 65000, 1024, 1048, 1184, 1344, 768, 771, 777, 806, true, true },
    /* 1280x720@60 (CEA-861 VIC 4) */
    { 1280, 720, 74250, 1280, 1390, 1430, 1650, 720, 725, 730, 750, false, false },
    /* 1280x1024@60 (VESA DMT) */
    { 1280, 1024, 108000, 1280, 1328, 1440, 1688, 1024, 1025, 1028, 1066, false, false },
    /* 1366x768@60 (VESA DMT) */
    { 1366, 768, 85500, 1366, 1436, 1579, 1792, 768, 771, 774, 798, false, false },
    /* 1600x900@60 (VESA CVT-RB) */
    { 1600, 900, 108000, 1600, 1624, 1704, 1800, 900, 901, 904, 1000, false, false },
    /* 1920x1080@60 (CEA-861 VIC 16) */
    { 1920, 1080, 148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, false, false },
};

static const u32 k_hpd_control_regs[6] = {
    DC_HPD1_CONTROL,
    DC_HPD2_CONTROL,
    DC_HPD3_CONTROL,
    DC_HPD4_CONTROL,
    DC_HPD5_CONTROL,
    DC_HPD6_CONTROL,
};

static unsigned radeon_dce5_gcd(unsigned a, unsigned b)
{
    while (b != 0)
    {
        unsigned t = a % b;
        a = b;
        b = t;
    }
    return a ? a : 1u;
}

static void avivo_reduce_ratio(unsigned *nom, unsigned *den,
                               unsigned nom_min, unsigned den_min)
{
    unsigned tmp;

    if (*nom == 0 || *den == 0)
        return;

    tmp = radeon_dce5_gcd(*nom, *den);
    *nom /= tmp;
    *den /= tmp;

    if (*nom < nom_min && *nom > 0)
    {
        tmp = DIV_ROUND_UP(nom_min, *nom);
        *nom *= tmp;
        *den *= tmp;
    }

    if (*den < den_min && *den > 0)
    {
        tmp = DIV_ROUND_UP(den_min, *den);
        *nom *= tmp;
        *den *= tmp;
    }
}

static void avivo_get_fb_ref_div(unsigned nom, unsigned den, unsigned post_div,
                                 unsigned fb_div_max, unsigned ref_div_max,
                                 unsigned *fb_div, unsigned *ref_div)
{
    if (post_div == 0)
        post_div = 1u;
    if (den == 0)
        den = 1u;

    ref_div_max = max(min(100u / post_div, ref_div_max), 1u);
    *ref_div = min(max(den / post_div, 1u), ref_div_max);
    *fb_div = (unsigned)DIV_ROUND_CLOSEST((uint64_t)nom * (*ref_div) * post_div, den);

    if (*fb_div > fb_div_max && *fb_div > 0)
    {
        *ref_div = (unsigned)(((uint64_t)(*ref_div) * fb_div_max) / (*fb_div));
        if (*ref_div == 0)
            *ref_div = 1u;
        *fb_div = fb_div_max;
    }
    if (*fb_div == 0)
        *fb_div = 1u;
}

/*
 * Real Avivo/Evergreen/NI pixel PLL divider solver (ported from Linux 6.12
 * drivers/gpu/drm/radeon/radeon_display.c:radeon_compute_pll_avivo).
 */
void radeon_compute_pll_avivo(struct radeon_pll *pll,
                              u32 freq,
                              u32 *dot_clock_p,
                              u32 *fb_div_p,
                              u32 *frac_fb_div_p,
                              u32 *ref_div_p,
                              u32 *post_div_p)
{
    unsigned target_clock;
    unsigned fb_div_min, fb_div_max, fb_div;
    unsigned post_div_min, post_div_max, post_div;
    unsigned ref_div_min, ref_div_max, ref_div;
    unsigned post_div_best, diff_best;
    unsigned nom, den;

    if (dot_clock_p) *dot_clock_p = 0;
    if (fb_div_p) *fb_div_p = 0;
    if (frac_fb_div_p) *frac_fb_div_p = 0;
    if (ref_div_p) *ref_div_p = 1;
    if (post_div_p) *post_div_p = 1;

    if (!pll || !freq || !pll->reference_freq ||
        !dot_clock_p || !fb_div_p || !frac_fb_div_p || !ref_div_p || !post_div_p)
    {
        return;
    }

    target_clock = (pll->flags & RADEON_PLL_USE_FRAC_FB_DIV) ? freq : (freq / 10u);
    if (target_clock == 0)
        return;

    fb_div_min = pll->min_feedback_div ? pll->min_feedback_div : 4u;
    fb_div_max = pll->max_feedback_div ? pll->max_feedback_div : 0x7ffu;

    if (pll->flags & RADEON_PLL_USE_FRAC_FB_DIV)
    {
        fb_div_min *= 10u;
        fb_div_max *= 10u;
    }

    if (pll->flags & RADEON_PLL_USE_REF_DIV)
        ref_div_min = pll->reference_div ? pll->reference_div : 1u;
    else
        ref_div_min = pll->min_ref_div ? pll->min_ref_div : 2u;

    if ((pll->flags & RADEON_PLL_USE_FRAC_FB_DIV) &&
        (pll->flags & RADEON_PLL_USE_REF_DIV))
        ref_div_max = pll->reference_div ? pll->reference_div : 1u;
    else if (pll->flags & RADEON_PLL_PREFER_MINM_OVER_MAXP)
        ref_div_max = min(pll->max_ref_div ? pll->max_ref_div : 0x3ffu, 7u);
    else
        ref_div_max = pll->max_ref_div ? pll->max_ref_div : 0x3ffu;

    if (ref_div_max < ref_div_min)
        ref_div_max = ref_div_min;

    if (pll->flags & RADEON_PLL_USE_POST_DIV)
    {
        post_div_min = pll->post_div ? pll->post_div : 1u;
        post_div_max = post_div_min;
    }
    else
    {
        unsigned vco_min, vco_max;
        unsigned min_pd = pll->min_post_div ? pll->min_post_div : 2u;
        unsigned max_pd = pll->max_post_div ? pll->max_post_div : 0x7fu;

        if (pll->flags & RADEON_PLL_IS_LCD)
        {
            vco_min = pll->lcd_pll_out_min;
            vco_max = pll->lcd_pll_out_max;
        }
        else
        {
            vco_min = pll->pll_out_min;
            vco_max = pll->pll_out_max;
        }
        if (vco_min == 0)
            vco_min = 64800u;
        if (vco_max < vco_min)
            vco_max = max(vco_min, 120000u);

        if (pll->flags & RADEON_PLL_USE_FRAC_FB_DIV)
        {
            vco_min *= 10u;
            vco_max *= 10u;
        }

        post_div_min = vco_min / target_clock;
        if ((uint64_t)target_clock * post_div_min < vco_min)
            ++post_div_min;
        if (post_div_min < min_pd)
            post_div_min = min_pd;

        post_div_max = vco_max / target_clock;
        if ((uint64_t)target_clock * post_div_max > vco_max && post_div_max > 0)
            --post_div_max;
        if (post_div_max > max_pd)
            post_div_max = max_pd;
        if (post_div_max < post_div_min)
            post_div_max = post_div_min;
    }

    nom = target_clock;
    den = pll->reference_freq;
    avivo_reduce_ratio(&nom, &den, fb_div_min, post_div_min);

    post_div_best = (pll->flags & RADEON_PLL_PREFER_MINM_OVER_MAXP) ?
                    post_div_min : post_div_max;
    diff_best = ~0u;

    for (post_div = post_div_min; post_div <= post_div_max; ++post_div)
    {
        unsigned cur_clock, diff;
        avivo_get_fb_ref_div(nom, den, post_div, fb_div_max, ref_div_max,
                             &fb_div, &ref_div);
        cur_clock = (unsigned)(((uint64_t)pll->reference_freq * fb_div) /
                               ((uint64_t)ref_div * post_div));
        diff = (target_clock > cur_clock) ? (target_clock - cur_clock) :
                                            (cur_clock - target_clock);
        if (diff < diff_best ||
            (diff == diff_best && !(pll->flags & RADEON_PLL_PREFER_MINM_OVER_MAXP)))
        {
            post_div_best = post_div;
            diff_best = diff;
        }
    }
    post_div = post_div_best;

    avivo_get_fb_ref_div(nom, den, post_div, fb_div_max, ref_div_max,
                         &fb_div, &ref_div);
    avivo_reduce_ratio(&fb_div, &ref_div, fb_div_min, ref_div_min);

    if ((pll->flags & RADEON_PLL_USE_FRAC_FB_DIV) && (fb_div % 10u))
    {
        unsigned min_frac_fb = max(fb_div_min, (9u - (fb_div % 10u)) * 20u + 50u);
        if (fb_div < min_frac_fb && fb_div > 0)
        {
            unsigned mult = DIV_ROUND_UP(min_frac_fb, fb_div);
            fb_div *= mult;
            ref_div *= mult;
        }
    }

    if (pll->flags & RADEON_PLL_USE_FRAC_FB_DIV)
    {
        *fb_div_p = fb_div / 10u;
        *frac_fb_div_p = fb_div % 10u;
    }
    else
    {
        *fb_div_p = fb_div;
        *frac_fb_div_p = 0;
    }

    if (ref_div == 0)
        ref_div = 1u;
    if (post_div == 0)
        post_div = 1u;

    *dot_clock_p = (u32)((((uint64_t)pll->reference_freq * (*fb_div_p) * 10ULL) +
                          ((uint64_t)pll->reference_freq * (*frac_fb_div_p))) /
                         ((uint64_t)ref_div * post_div * 10ULL));
    *ref_div_p = ref_div;
    *post_div_p = post_div;
}

static const struct dce5_timing *dce5_find_timing(uint32_t width, uint32_t height)
{
    size_t i;

    for (i = 0; i < ARRAY_SIZE(k_dce5_timings); ++i)
    {
        if (k_dce5_timings[i].width == width && k_dce5_timings[i].height == height)
            return &k_dce5_timings[i];
    }
    return NULL;
}

static enum radeon_hpd_id dce5_hpd_from_gpio(struct radeon_device *rdev,
                                             const struct radeon_gpio_rec *gpio)
{
    if (!gpio || !gpio->valid)
        return RADEON_HPD_NONE;
    if (gpio->reg != EVERGREEN_DC_GPIO_HPD_A)
        return RADEON_HPD_NONE;

    switch (gpio->mask)
    {
        case (1u << 0):  return RADEON_HPD_1;
        case (1u << 8):  return RADEON_HPD_2;
        case (1u << 16): return RADEON_HPD_3;
        case (1u << 24): return RADEON_HPD_4;
        case (1u << 26): return RADEON_HPD_5;
        case (1u << 28): return RADEON_HPD_6;
        default:         return RADEON_HPD_NONE;
    }
}

static int dce5_pick_dig_encoder(uint8_t encoder_id, bool linkb)
{
    switch (encoder_id)
    {
        case ENCODER_OBJECT_ID_INTERNAL_UNIPHY:  return linkb ? 1 : 0;
        case ENCODER_OBJECT_ID_INTERNAL_UNIPHY1: return linkb ? 3 : 2;
        case ENCODER_OBJECT_ID_INTERNAL_UNIPHY2: return linkb ? 5 : 4;
        default: return -1;
    }
}

/*
 * Bounds-checked AtomBIOS Object_Header display path discovery.
 * Every table offset, path length, and variable-length record is validated
 * against tbl_end before dereference or pointer advance.
 */
static int dce5_discover_outputs(struct radeon_device *rdev,
                                 struct dce5_output *outputs,
                                 int max_outputs)
{
    struct atom_context *ctx;
    int index = GetIndexIntoMasterTable(DATA, Object_Header);
    uint16_t size = 0, data_offset = 0;
    uint8_t frev = 0, crev = 0;
    const uint8_t *bios;
    const uint8_t *tbl_base, *tbl_end;
    const ATOM_OBJECT_HEADER *hdr;
    uint16_t path_off, con_off;
    const uint8_t *path_ptr, *con_ptr;
    unsigned num_paths, num_cons, i, j;
    int count = 0;

    if (!rdev || !outputs || max_outputs <= 0)
        return 0;
    ctx = rdev->mode_info.atom_context;
    if (!ctx || !ctx->bios || rdev->bios_size == 0)
        return 0;

    if (!atom_parse_data_header(ctx, index, &size, &frev, &crev, &data_offset))
        return 0;
    if (crev < 2)
        return 0;

    bios = (const uint8_t *)ctx->bios;
    if ((size_t)data_offset >= rdev->bios_size ||
        size < sizeof(ATOM_OBJECT_HEADER) ||
        (size_t)size > rdev->bios_size - data_offset)
    {
        return 0;
    }

    tbl_base = bios + data_offset;
    tbl_end = tbl_base + size;
    hdr = (const ATOM_OBJECT_HEADER *)tbl_base;

    path_off = le16_to_cpu(hdr->usDisplayPathTableOffset);
    con_off = le16_to_cpu(hdr->usConnectorObjectTableOffset);
    if ((size_t)path_off >= size || (size_t)con_off >= size)
        return 0;

    path_ptr = tbl_base + path_off;
    con_ptr = tbl_base + con_off;
    if ((size_t)(tbl_end - path_ptr) < offsetof(ATOM_DISPLAY_OBJECT_PATH_TABLE, asDispPath) ||
        (size_t)(tbl_end - con_ptr) < offsetof(ATOM_CONNECTOR_OBJECT_TABLE, asObjects))
    {
        return 0;
    }

    num_paths = ((const ATOM_DISPLAY_OBJECT_PATH_TABLE *)path_ptr)->ucNumOfDispPath;
    num_cons = ((const ATOM_CONNECTOR_OBJECT_TABLE *)con_ptr)->ucNumberOfObjects;

    path_ptr += offsetof(ATOM_DISPLAY_OBJECT_PATH_TABLE, asDispPath);
    for (i = 0; i < num_paths && count < max_outputs; ++i)
    {
        const ATOM_DISPLAY_OBJECT_PATH *path;
        uint16_t path_size, dev_tag, conn_obj;
        uint8_t conn_id;
        unsigned num_objs;
        uint16_t found_enc_obj = 0;
        uint8_t found_enc_id = 0;
        bool is_digital = false;
        enum radeon_hpd_id hpd_id = RADEON_HPD_NONE;

        if ((size_t)(tbl_end - path_ptr) < 8)
            break;
        path = (const ATOM_DISPLAY_OBJECT_PATH *)path_ptr;
        path_size = le16_to_cpu(path->usSize);
        if (path_size < 8 || (size_t)(tbl_end - path_ptr) < path_size)
            break;

        dev_tag = le16_to_cpu(path->usDeviceTag);
        conn_obj = le16_to_cpu(path->usConnObjectId);
        conn_id = (uint8_t)((conn_obj & OBJECT_ID_MASK) >> OBJECT_ID_SHIFT);

        if ((le16_to_cpu(hdr->usDeviceSupport) & dev_tag) == 0 ||
            dev_tag == ATOM_DEVICE_CV_SUPPORT ||
            (dev_tag & ATOM_DEVICE_TV_SUPPORT) != 0)
        {
            path_ptr += path_size;
            continue;
        }

        num_objs = (path_size - 8u) / 2u;
        for (j = 0; j < num_objs; ++j)
        {
            uint16_t obj = le16_to_cpu(path->usGraphicObjIds[j]);
            uint8_t obj_type = (uint8_t)((obj & OBJECT_TYPE_MASK) >> OBJECT_TYPE_SHIFT);
            uint8_t enc_id = (uint8_t)((obj & OBJECT_ID_MASK) >> OBJECT_ID_SHIFT);

            if (obj_type != GRAPH_OBJECT_TYPE_ENCODER)
                continue;

            if (enc_id == ENCODER_OBJECT_ID_INTERNAL_UNIPHY ||
                enc_id == ENCODER_OBJECT_ID_INTERNAL_UNIPHY1 ||
                enc_id == ENCODER_OBJECT_ID_INTERNAL_UNIPHY2)
            {
                /* Skip DisplayPort-only connectors unless TMDS-capable */
                if (conn_id == CONNECTOR_OBJECT_ID_DISPLAYPORT ||
                    conn_id == CONNECTOR_OBJECT_ID_eDP)
                    continue;
                found_enc_obj = obj;
                found_enc_id = enc_id;
                is_digital = true;
                break;
            }
            if (enc_id == ENCODER_OBJECT_ID_INTERNAL_KLDSCP_DAC1 ||
                enc_id == ENCODER_OBJECT_ID_INTERNAL_DAC1)
            {
                if (dev_tag & ATOM_DEVICE_CRT_SUPPORT)
                {
                    found_enc_obj = obj;
                    found_enc_id = enc_id;
                    is_digital = false;
                    break;
                }
            }
        }

        if (found_enc_obj != 0)
        {
            /* Look up HPD pin from connector object records (strictly bounded) */
            const uint8_t *obj_iter = con_ptr + offsetof(ATOM_CONNECTOR_OBJECT_TABLE, asObjects);
            for (j = 0; j < num_cons; ++j)
            {
                const ATOM_OBJECT *cobj;
                if ((size_t)(tbl_end - obj_iter) < sizeof(ATOM_OBJECT))
                    break;
                cobj = (const ATOM_OBJECT *)obj_iter;
                obj_iter += sizeof(ATOM_OBJECT);

                if (le16_to_cpu(cobj->usObjectID) != conn_obj)
                    continue;

                uint16_t rec_off = le16_to_cpu(cobj->usRecordOffset);
                if ((size_t)rec_off < size)
                {
                    const uint8_t *rec = tbl_base + rec_off;
                    unsigned guard;
                    for (guard = 0; guard < 64; ++guard)
                    {
                        const ATOM_COMMON_RECORD_HEADER *rh;
                        if ((size_t)(tbl_end - rec) < sizeof(ATOM_COMMON_RECORD_HEADER))
                            break;
                        rh = (const ATOM_COMMON_RECORD_HEADER *)rec;
                        if (rh->ucRecordSize < sizeof(ATOM_COMMON_RECORD_HEADER) ||
                            rh->ucRecordType == 0 ||
                            rh->ucRecordType > ATOM_MAX_OBJECT_RECORD_NUMBER ||
                            (size_t)(tbl_end - rec) < rh->ucRecordSize)
                        {
                            break;
                        }
                        if (rh->ucRecordType == ATOM_HPD_INT_RECORD_TYPE &&
                            rh->ucRecordSize >= sizeof(ATOM_HPD_INT_RECORD))
                        {
                            const ATOM_HPD_INT_RECORD *hrec = (const ATOM_HPD_INT_RECORD *)rec;
                            struct radeon_gpio_rec gpio =
                                radeon_atombios_lookup_gpio(rdev, hrec->ucHPDIntGPIOID);
                            hpd_id = dce5_hpd_from_gpio(rdev, &gpio);
                        }
                        rec += rh->ucRecordSize;
                    }
                }
                break;
            }

            {
                struct dce5_output *out = &outputs[count];
                bool linkb = (((found_enc_obj & ENUM_ID_MASK) >> ENUM_ID_SHIFT) == 2u);
                int dig_enc = is_digital ? dce5_pick_dig_encoder(found_enc_id, linkb) : -1;

                if (!is_digital || dig_enc >= 0)
                {
                    memset(out, 0, sizeof(*out));
                    out->is_digital = is_digital;
                    out->linkb = linkb;
                    out->encoder_id = found_enc_id;
                    out->dig_encoder = is_digital ? (uint8_t)dig_enc : 0;
                    out->connector_object_id = conn_id;
                    out->device_tag = dev_tag;
                    out->hpd_id = hpd_id;

                    if (is_digital && (unsigned)hpd_id < ARRAY_SIZE(k_hpd_control_regs))
                    {
                        u32 hpd_reg = k_hpd_control_regs[hpd_id];
                        u32 hpd_int_reg = DC_HPD1_INT_CONTROL + (u32)hpd_id * 0x0cU;
                        u32 cur = RREG32(hpd_reg);
                        /* Keep HPD interrupts masked and acked when polling sense */
                        WREG32(hpd_int_reg, DC_HPDx_INT_ACK | DC_HPDx_RX_INT_ACK);
                        if (!(cur & DC_HPDx_EN))
                        {
                            WREG32(hpd_reg,
                                   DC_HPDx_CONNECTION_TIMER(0x9c4) |
                                   DC_HPDx_RX_INT_TIMER(0xfa) |
                                   DC_HPDx_EN);
                            udelay(200);
                            WREG32(hpd_int_reg, DC_HPDx_INT_ACK | DC_HPDx_RX_INT_ACK);
                        }
                        out->connected = radeon_hpd_sense(rdev, hpd_id);
                    }
                    count++;
                }
            }
        }

        path_ptr += path_size;
    }

    return count;
}

static void dce5_atom_lock_crtc0(struct radeon_device *rdev, int lock)
{
    int index = GetIndexIntoMasterTable(COMMAND, UpdateCRTC_DoubleBufferRegisters);
    ENABLE_CRTC_PS_ALLOCATION args;

    memset(&args, 0, sizeof(args));
    args.ucCRTC = 0;
    args.ucEnable = (uint8_t)lock;
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_enable_crtc0(struct radeon_device *rdev, int state)
{
    int index = GetIndexIntoMasterTable(COMMAND, EnableCRTC);
    ENABLE_CRTC_PS_ALLOCATION args;

    memset(&args, 0, sizeof(args));
    args.ucCRTC = 0;
    args.ucEnable = (uint8_t)state;
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_enable_crtc0_memreq(struct radeon_device *rdev, int state)
{
    int index = GetIndexIntoMasterTable(COMMAND, EnableCRTCMemReq);
    ENABLE_CRTC_PS_ALLOCATION args;

    memset(&args, 0, sizeof(args));
    args.ucCRTC = 0;
    args.ucEnable = (uint8_t)state;
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_blank_crtc0(struct radeon_device *rdev, int state)
{
    int index = GetIndexIntoMasterTable(COMMAND, BlankCRTC);
    BLANK_CRTC_PS_ALLOCATION args;

    memset(&args, 0, sizeof(args));
    args.ucCRTC = 0;
    args.ucBlanking = (uint8_t)state;
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_overscan_crtc0(struct radeon_device *rdev)
{
    int index = GetIndexIntoMasterTable(COMMAND, SetCRTC_OverScan);
    SET_CRTC_OVERSCAN_PS_ALLOCATION args;

    memset(&args, 0, sizeof(args));
    args.ucCRTC = 0;
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_disable_scaler0(struct radeon_device *rdev)
{
    int index = GetIndexIntoMasterTable(COMMAND, EnableScaler);
    ENABLE_SCALER_PS_ALLOCATION args;

    memset(&args, 0, sizeof(args));
    args.ucScaler = 0;
    args.ucEnable = ATOM_SCALER_DISABLE;
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_set_dtd_timing_crtc0(struct radeon_device *rdev,
                                           const struct dce5_timing *t)
{
    int index = GetIndexIntoMasterTable(COMMAND, SetCRTC_UsingDTDTiming);
    SET_CRTC_USING_DTD_TIMING_PARAMETERS args;
    uint16_t misc = 0;

    memset(&args, 0, sizeof(args));
    args.usH_Size = cpu_to_le16(t->hdisplay);
    args.usH_Blanking_Time = cpu_to_le16((uint16_t)(t->htotal - t->hdisplay));
    args.usV_Size = cpu_to_le16(t->vdisplay);
    args.usV_Blanking_Time = cpu_to_le16((uint16_t)(t->vtotal - t->vdisplay));
    args.usH_SyncOffset = cpu_to_le16((uint16_t)(t->hsync_start - t->hdisplay));
    args.usH_SyncWidth = cpu_to_le16((uint16_t)(t->hsync_end - t->hsync_start));
    args.usV_SyncOffset = cpu_to_le16((uint16_t)(t->vsync_start - t->vdisplay));
    args.usV_SyncWidth = cpu_to_le16((uint16_t)(t->vsync_end - t->vsync_start));
    if (t->nvsync)
        misc |= ATOM_VSYNC_POLARITY;
    if (t->nhsync)
        misc |= ATOM_HSYNC_POLARITY;
    args.susModeMiscInfo.usAccess = cpu_to_le16(misc);
    args.ucCRTC = 0;
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_disable_ss_ppll1(struct radeon_device *rdev)
{
    union {
        ENABLE_SPREAD_SPECTRUM_ON_PPLL_V2 v2;
        ENABLE_SPREAD_SPECTRUM_ON_PPLL_V3 v3;
    } args;
    int index = GetIndexIntoMasterTable(COMMAND, EnableSpreadSpectrumOnPPLL);
    u32 ss_cntl;

    ss_cntl = RREG32(EVERGREEN_P1PLL_SS_CNTL);
    ss_cntl &= ~EVERGREEN_PxPLL_SS_EN;
    WREG32(EVERGREEN_P1PLL_SS_CNTL, ss_cntl);

    memset(&args, 0, sizeof(args));
    if (ASIC_IS_DCE5(rdev))
    {
        args.v3.ucSpreadSpectrumType = ATOM_PPLL_SS_TYPE_V3_P1PLL;
        args.v3.ucEnable = ATOM_DISABLE;
    }
    else
    {
        args.v2.ucSpreadSpectrumType = ATOM_PPLL_SS_TYPE_V2_P1PLL;
        args.v2.ucEnable = ATOM_DISABLE;
    }
    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static u32 dce5_atom_adjust_pll(struct radeon_device *rdev,
                                const struct dce5_output *out,
                                u32 clock_khz,
                                uint32_t *pll_flags,
                                uint32_t *ref_div_override,
                                uint32_t *post_div_override)
{
    union {
        ADJUST_DISPLAY_PLL_PS_ALLOCATION v1;
        ADJUST_DISPLAY_PLL_PS_ALLOCATION_V3 v3;
    } args;
    uint8_t frev = 0, crev = 0;
    int index = GetIndexIntoMasterTable(COMMAND, AdjustDisplayPll);
    u32 adjusted_clock = clock_khz;
    uint8_t enc_mode = out->is_digital ? ATOM_ENCODER_MODE_DVI : ATOM_ENCODER_MODE_CRT;

    *pll_flags = RADEON_PLL_PREFER_LOW_REF_DIV;
    if (ASIC_IS_DCE41(rdev))
        *pll_flags |= RADEON_PLL_USE_FRAC_FB_DIV;
    if (clock_khz > 165000u)
        *pll_flags |= RADEON_PLL_USE_FRAC_FB_DIV;
    *ref_div_override = 0;
    *post_div_override = 0;

    if (!atom_parse_cmd_header(rdev->mode_info.atom_context, index, &frev, &crev))
        return adjusted_clock;

    memset(&args, 0, sizeof(args));
    if (frev == 1 && (crev == 1 || crev == 2))
    {
        args.v1.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
        args.v1.ucTransmitterID = out->encoder_id;
        args.v1.ucEncodeMode = enc_mode;
        atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
        if (le16_to_cpu(args.v1.usPixelClock) != 0)
            adjusted_clock = (u32)le16_to_cpu(args.v1.usPixelClock) * 10u;
    }
    else if (frev == 1 && crev == 3)
    {
        args.v3.sInput.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
        args.v3.sInput.ucTransmitterID = out->encoder_id;
        args.v3.sInput.ucEncodeMode = enc_mode;
        args.v3.sInput.ucDispPllConfig = out->is_digital ? DISPPLL_CONFIG_COHERENT_MODE : 0;
        args.v3.sInput.ucExtTransmitterID = 0;
        atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
        if (le32_to_cpu(args.v3.sOutput.ulDispPllFreq) != 0)
            adjusted_clock = le32_to_cpu(args.v3.sOutput.ulDispPllFreq) * 10u;
        if (args.v3.sOutput.ucRefDiv)
        {
            *pll_flags |= RADEON_PLL_USE_FRAC_FB_DIV | RADEON_PLL_USE_REF_DIV;
            *ref_div_override = args.v3.sOutput.ucRefDiv;
        }
        if (args.v3.sOutput.ucPostDiv)
        {
            *pll_flags |= RADEON_PLL_USE_FRAC_FB_DIV | RADEON_PLL_USE_POST_DIV;
            *post_div_override = args.v3.sOutput.ucPostDiv;
        }
    }

    return adjusted_clock;
}

static int dce5_atom_program_ppll1(struct radeon_device *rdev,
                                   const struct dce5_output *out,
                                   u32 clock_khz,
                                   u32 ref_div, u32 fb_div,
                                   u32 frac_fb_div, u32 post_div)
{
    union {
        PIXEL_CLOCK_PARAMETERS_V5 v5;
        PIXEL_CLOCK_PARAMETERS_V6 v6;
    } args;
    uint8_t frev = 0, crev = 0;
    int index = GetIndexIntoMasterTable(COMMAND, SetPixelClock);
    uint8_t enc_mode = out->is_digital ? ATOM_ENCODER_MODE_DVI : ATOM_ENCODER_MODE_CRT;

    if (!atom_parse_cmd_header(rdev->mode_info.atom_context, index, &frev, &crev))
        return -EINVAL;

    memset(&args, 0, sizeof(args));
    if (frev == 1 && crev == 5)
    {
        args.v5.ucCRTC = 0;
        args.v5.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
        args.v5.ucRefDiv = (uint8_t)ref_div;
        args.v5.usFbDiv = cpu_to_le16((uint16_t)fb_div);
        args.v5.ulFbDivDecFrac = cpu_to_le32(frac_fb_div * 100000u);
        args.v5.ucPostDiv = (uint8_t)post_div;
        args.v5.ucMiscInfo = 0;
        args.v5.ucTransmitterID = out->encoder_id;
        args.v5.ucEncoderMode = enc_mode;
        args.v5.ucPpll = ATOM_PPLL1;
    }
    else if (frev == 1 && crev == 6)
    {
        args.v6.ulDispEngClkFreq = cpu_to_le32((0u << 24) | (clock_khz / 10u));
        args.v6.ucRefDiv = (uint8_t)ref_div;
        args.v6.usFbDiv = cpu_to_le16((uint16_t)fb_div);
        args.v6.ulFbDivDecFrac = cpu_to_le32(frac_fb_div * 100000u);
        args.v6.ucPostDiv = (uint8_t)post_div;
        args.v6.ucMiscInfo = 0;
        args.v6.ucTransmitterID = out->encoder_id;
        args.v6.ucEncoderMode = enc_mode;
        args.v6.ucPpll = ATOM_PPLL1;
    }
    else
    {
        DRM_ERROR("radeon_dce5: unsupported SetPixelClock table rev %u.%u\n", frev, crev);
        return -ENOTSUPP;
    }

    return atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_select_crtc0_source(struct radeon_device *rdev,
                                          const struct dce5_output *out)
{
    union {
        SELECT_CRTC_SOURCE_PS_ALLOCATION v1;
        SELECT_CRTC_SOURCE_PARAMETERS_V2 v2;
    } args;
    uint8_t frev = 0, crev = 0;
    int index = GetIndexIntoMasterTable(COMMAND, SelectCRTC_Source);

    if (!atom_parse_cmd_header(rdev->mode_info.atom_context, index, &frev, &crev))
        return;

    memset(&args, 0, sizeof(args));
    if (frev == 1 && crev >= 2)
    {
        args.v2.ucCRTC = 0;
        args.v2.ucEncodeMode = out->is_digital ? ATOM_ENCODER_MODE_DVI : ATOM_ENCODER_MODE_CRT;
        if (out->is_digital)
        {
            static const uint8_t dig_ids[6] = {
                ASIC_INT_DIG1_ENCODER_ID, ASIC_INT_DIG2_ENCODER_ID,
                ASIC_INT_DIG3_ENCODER_ID, ASIC_INT_DIG4_ENCODER_ID,
                ASIC_INT_DIG5_ENCODER_ID, ASIC_INT_DIG6_ENCODER_ID
            };
            args.v2.ucEncoderID = (out->dig_encoder < 6) ?
                                  dig_ids[out->dig_encoder] : ASIC_INT_DIG1_ENCODER_ID;
        }
        else
        {
            args.v2.ucEncoderID = ASIC_INT_DAC1_ENCODER_ID;
        }
    }
    else
    {
        args.v1.ucCRTC = 0;
        args.v1.ucDevice = out->is_digital ? ATOM_DEVICE_DFP1_INDEX : ATOM_DEVICE_CRT1_INDEX;
    }

    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_dig_encoder_setup(struct radeon_device *rdev,
                                        const struct dce5_output *out,
                                        u32 clock_khz,
                                        int action,
                                        int panel_mode)
{
    union {
        DIG_ENCODER_CONTROL_PARAMETERS_V3 v3;
        DIG_ENCODER_CONTROL_PARAMETERS_V4 v4;
    } args;
    uint8_t frev = 0, crev = 0;
    int index = GetIndexIntoMasterTable(COMMAND, DIGxEncoderControl);

    if (!atom_parse_cmd_header(rdev->mode_info.atom_context, index, &frev, &crev))
        return;

    memset(&args, 0, sizeof(args));
    if (frev == 1 && (crev == 2 || crev == 3))
    {
        args.v3.ucAction = (uint8_t)action;
        args.v3.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
        if (action == ATOM_ENCODER_CMD_SETUP_PANEL_MODE)
            args.v3.ucPanelMode = (uint8_t)panel_mode;
        else
            args.v3.ucEncoderMode = ATOM_ENCODER_MODE_DVI;
        args.v3.ucLaneNum = 4;
        args.v3.acConfig.ucDigSel = out->dig_encoder;
        args.v3.ucBitPerColor = PANEL_8BIT_PER_COLOR;
    }
    else if (frev == 1 && crev == 4)
    {
        args.v4.ucAction = (uint8_t)action;
        args.v4.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
        if (action == ATOM_ENCODER_CMD_SETUP_PANEL_MODE)
            args.v4.ucPanelMode = (uint8_t)panel_mode;
        else
            args.v4.ucEncoderMode = ATOM_ENCODER_MODE_DVI;
        args.v4.ucLaneNum = 4;
        args.v4.acConfig.ucDigSel = out->dig_encoder;
        args.v4.ucBitPerColor = PANEL_8BIT_PER_COLOR;
        args.v4.ucHPD_ID = (out->hpd_id <= RADEON_HPD_6) ? (uint8_t)(out->hpd_id + 1) : 0;
    }
    else
    {
        return;
    }

    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_uniphy_transmitter(struct radeon_device *rdev,
                                         const struct dce5_output *out,
                                         u32 clock_khz,
                                         int action)
{
    union {
        DIG_TRANSMITTER_CONTROL_PARAMETERS_V3 v3;
        DIG_TRANSMITTER_CONTROL_PARAMETERS_V4 v4;
    } args;
    uint8_t frev = 0, crev = 0;
    int index = GetIndexIntoMasterTable(COMMAND, UNIPHYTransmitterControl);
    uint8_t tx_sel = 0;
    uint8_t enc_sel = (action == ATOM_TRANSMITTER_ACTION_INIT) ? 0 : (out->dig_encoder & 1u);

    if (!atom_parse_cmd_header(rdev->mode_info.atom_context, index, &frev, &crev))
        return;

    switch (out->encoder_id)
    {
        case ENCODER_OBJECT_ID_INTERNAL_UNIPHY:  tx_sel = 0; break;
        case ENCODER_OBJECT_ID_INTERNAL_UNIPHY1: tx_sel = 1; break;
        case ENCODER_OBJECT_ID_INTERNAL_UNIPHY2: tx_sel = 2; break;
        default: return;
    }

    memset(&args, 0, sizeof(args));
    if (frev == 1 && crev == 3)
    {
        args.v3.ucAction = (uint8_t)action;
        if (action == ATOM_TRANSMITTER_ACTION_INIT)
            args.v3.usInitInfo = cpu_to_le16(out->connector_object_id);
        else
            args.v3.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
        args.v3.ucLaneNum = 4;
        if (out->linkb)
            args.v3.acConfig.ucLinkSel = 1;
        args.v3.acConfig.ucEncoderSel = enc_sel;
        args.v3.acConfig.ucRefClkSource = ATOM_PPLL1;
        args.v3.acConfig.ucTransmitterSel = tx_sel;
        args.v3.acConfig.fCoherentMode = 1;
    }
    else if (frev == 1 && crev == 4)
    {
        args.v4.ucAction = (uint8_t)action;
        if (action == ATOM_TRANSMITTER_ACTION_INIT)
            args.v4.usInitInfo = cpu_to_le16(out->connector_object_id);
        else
            args.v4.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
        args.v4.ucLaneNum = 4;
        if (out->linkb)
            args.v4.acConfig.ucLinkSel = 1;
        args.v4.acConfig.ucEncoderSel = enc_sel;
        args.v4.acConfig.ucRefClkSource = ATOM_PPLL1;
        args.v4.acConfig.ucTransmitterSel = tx_sel;
        args.v4.acConfig.fCoherentMode = 1;
    }
    else
    {
        return;
    }

    atom_execute_table(rdev->mode_info.atom_context, index, (uint32_t *)&args, sizeof(args));
}

static void dce5_atom_dac1_control(struct radeon_device *rdev,
                                   u32 clock_khz,
                                   int action)
{
    DAC_ENCODER_CONTROL_PS_ALLOCATION enc_args;
    int enc_index = GetIndexIntoMasterTable(COMMAND, DAC1EncoderControl);

    memset(&enc_args, 0, sizeof(enc_args));
    enc_args.ucAction = (uint8_t)action;
    enc_args.ucDacStandard = ATOM_DAC1_PS2;
    enc_args.usPixelClock = cpu_to_le16((uint16_t)(clock_khz / 10u));
    atom_execute_table(rdev->mode_info.atom_context, enc_index,
                       (uint32_t *)&enc_args, sizeof(enc_args));

    if (!ASIC_IS_DCE5(rdev))
    {
        DISPLAY_DEVICE_OUTPUT_CONTROL_PS_ALLOCATION out_args;
        int out_index = GetIndexIntoMasterTable(COMMAND, DAC1OutputControl);

        memset(&out_args, 0, sizeof(out_args));
        out_args.ucAction = (uint8_t)action;
        atom_execute_table(rdev->mode_info.atom_context, out_index,
                           (uint32_t *)&out_args, sizeof(out_args));
    }
}

static void dce5_load_linear_lut_crtc0(struct radeon_device *rdev)
{
    u32 i;

    if (ASIC_IS_DCE5(rdev))
    {
        msleep(10);
        WREG32(NI_INPUT_CSC_CONTROL,
               NI_INPUT_CSC_GRPH_MODE(NI_INPUT_CSC_BYPASS) |
               NI_INPUT_CSC_OVL_MODE(NI_INPUT_CSC_BYPASS));
        WREG32(NI_PRESCALE_GRPH_CONTROL, NI_GRPH_PRESCALE_BYPASS);
        WREG32(NI_PRESCALE_OVL_CONTROL, NI_OVL_PRESCALE_BYPASS);
        WREG32(NI_INPUT_GAMMA_CONTROL,
               NI_GRPH_INPUT_GAMMA_MODE(NI_INPUT_GAMMA_USE_LUT) |
               NI_OVL_INPUT_GAMMA_MODE(NI_INPUT_GAMMA_USE_LUT));
    }

    WREG32(EVERGREEN_DC_LUT_CONTROL, 0);
    WREG32(EVERGREEN_DC_LUT_BLACK_OFFSET_BLUE, 0);
    WREG32(EVERGREEN_DC_LUT_BLACK_OFFSET_GREEN, 0);
    WREG32(EVERGREEN_DC_LUT_BLACK_OFFSET_RED, 0);
    WREG32(EVERGREEN_DC_LUT_WHITE_OFFSET_BLUE, 0xffff);
    WREG32(EVERGREEN_DC_LUT_WHITE_OFFSET_GREEN, 0xffff);
    WREG32(EVERGREEN_DC_LUT_WHITE_OFFSET_RED, 0xffff);
    WREG32(EVERGREEN_DC_LUT_RW_MODE, 0);
    WREG32(EVERGREEN_DC_LUT_WRITE_EN_MASK, 0x00000007);
    WREG32(EVERGREEN_DC_LUT_RW_INDEX, 0);

    for (i = 0; i < 256; ++i)
    {
        /* Identity 8-bit -> 10-bit ramp: c10 = (i << 2) | (i >> 6) */
        u32 c10 = (i << 2) | (i >> 6);
        WREG32(EVERGREEN_DC_LUT_30_COLOR, (c10 << 20) | (c10 << 10) | c10);
    }

    if (ASIC_IS_DCE5(rdev))
    {
        WREG32(NI_DEGAMMA_CONTROL,
               NI_GRPH_DEGAMMA_MODE(NI_DEGAMMA_BYPASS) |
               NI_OVL_DEGAMMA_MODE(NI_DEGAMMA_BYPASS) |
               NI_ICON_DEGAMMA_MODE(NI_DEGAMMA_BYPASS) |
               NI_CURSOR_DEGAMMA_MODE(NI_DEGAMMA_BYPASS));
        WREG32(NI_GAMUT_REMAP_CONTROL,
               NI_GRPH_GAMUT_REMAP_MODE(NI_GAMUT_REMAP_BYPASS) |
               NI_OVL_GAMUT_REMAP_MODE(NI_GAMUT_REMAP_BYPASS));
        WREG32(NI_REGAMMA_CONTROL,
               NI_GRPH_REGAMMA_MODE(NI_REGAMMA_BYPASS) |
               NI_OVL_REGAMMA_MODE(NI_REGAMMA_BYPASS));
        WREG32(NI_OUTPUT_CSC_CONTROL,
               NI_OUTPUT_CSC_GRPH_MODE(NI_OUTPUT_CSC_BYPASS) |
               NI_OUTPUT_CSC_OVL_MODE(NI_OUTPUT_CSC_BYPASS));
        WREG32(0x6940, 0);
    }
}

static void dce5_program_lb_and_watermarks_crtc0(struct radeon_device *rdev,
                                                 const struct dce5_timing *t)
{
    u32 i;
    u32 line_time_ns;
    u32 latency_wm_ns = 8000u; /* conservative ~8 us latency watermark */
    u32 priority_mark;
    u32 arb3, tmp;

    /* Assign whole paired line buffer to CRTC0 (CRTC1 disabled). */
    WREG32(DC_LB_MEMORY_SPLIT, 2u);
    if (ASIC_IS_DCE41(rdev) || ASIC_IS_DCE5(rdev))
    {
        WREG32(PIPE0_DMIF_BUFFER_CONTROL, DMIF_BUFFERS_ALLOCATED(2u));
        for (i = 0; i < rdev->usec_timeout; ++i)
        {
            if (RREG32(PIPE0_DMIF_BUFFER_CONTROL) & DMIF_BUFFERS_ALLOCATED_COMPLETED)
                break;
            udelay(1);
        }
    }

    line_time_ns = (u32)(((uint64_t)t->htotal * 1000000ULL) / t->clock_khz);
    if (line_time_ns > 65535u)
        line_time_ns = 65535u;
    if (latency_wm_ns >= line_time_ns && line_time_ns > 1000u)
        latency_wm_ns = line_time_ns / 2u;

    /* Program both watermark sets A and B so display FIFO never underflows at 1080p32. */
    arb3 = RREG32(PIPE0_ARBITRATION_CONTROL3);
    tmp = (arb3 & ~LATENCY_WATERMARK_MASK(3u)) | LATENCY_WATERMARK_MASK(1u);
    WREG32(PIPE0_ARBITRATION_CONTROL3, tmp);
    WREG32(PIPE0_LATENCY_CONTROL,
           LATENCY_LOW_WATERMARK(latency_wm_ns) |
           LATENCY_HIGH_WATERMARK(line_time_ns));

    tmp = (RREG32(PIPE0_ARBITRATION_CONTROL3) & ~LATENCY_WATERMARK_MASK(3u)) |
          LATENCY_WATERMARK_MASK(2u);
    WREG32(PIPE0_ARBITRATION_CONTROL3, tmp);
    WREG32(PIPE0_LATENCY_CONTROL,
           LATENCY_LOW_WATERMARK(latency_wm_ns) |
           LATENCY_HIGH_WATERMARK(line_time_ns));
    WREG32(PIPE0_ARBITRATION_CONTROL3, arb3);

    priority_mark = (u32)(((uint64_t)latency_wm_ns * t->clock_khz) / 16000000ULL);
    priority_mark &= PRIORITY_MARK_MASK;
    WREG32(PRIORITY_A_CNT, priority_mark);
    WREG32(PRIORITY_B_CNT, priority_mark);
}

int radeon_dce5_set_mode(struct radeon_device *rdev,
                         uint32_t width,
                         uint32_t height,
                         uint32_t pitch_bytes,
                         uint64_t fb_vram_offset,
                         bool *tx_inited)
{
    const struct dce5_timing *t;
    struct dce5_output outputs[DCE5_MAX_OUTPUTS];
    struct dce5_output fallback_out;
    const struct dce5_output *selected = NULL;
    int num_outputs, i;
    uint64_t fb_bytes, fb_location;
    uint32_t pitch_pixels;
    uint32_t pll_flags = 0, ref_override = 0, post_override = 0;
    u32 adjusted_clock, dot_clock = 0, fb_div = 0, frac_fb_div = 0, ref_div = 0, post_div = 0;
    struct radeon_pll pll;
    int ret;

    if (!rdev || !rdev->rmmio || !rdev->is_atom_bios || !rdev->mode_info.atom_context)
        return -ENODEV;
    if (!ASIC_IS_DCE4(rdev) || ASIC_IS_DCE6(rdev))
        return -ENOTSUPP;

    t = dce5_find_timing(width, height);
    if (!t)
        return -EINVAL;

    if ((pitch_bytes & 3u) != 0 || pitch_bytes < width * 4u)
        return -EINVAL;
    pitch_pixels = pitch_bytes / 4u;
    if ((pitch_pixels & 63u) != 0)
        return -EINVAL;
    if ((fb_vram_offset & 0xFFULL) != 0)
        return -EINVAL;

    fb_bytes = (uint64_t)pitch_bytes * (uint64_t)height;
    if (fb_bytes == 0 ||
        fb_vram_offset > rdev->mc.visible_vram_size ||
        fb_bytes > rdev->mc.visible_vram_size - fb_vram_offset)
    {
        return -EINVAL;
    }

    if (rdev->clock.p1pll.reference_freq == 0)
        return -EINVAL;

    num_outputs = dce5_discover_outputs(rdev, outputs, DCE5_MAX_OUTPUTS);

    /* Priority 1: connected digital HDMI/DVI output (HPD sense asserted). */
    for (i = 0; i < num_outputs; ++i)
    {
        if (outputs[i].is_digital && outputs[i].connected)
        {
            selected = &outputs[i];
            break;
        }
    }
    /* Priority 2: VGA DAC1 (works for VGA monitors and headless VNC). */
    if (!selected)
    {
        for (i = 0; i < num_outputs; ++i)
        {
            if (!outputs[i].is_digital)
            {
                selected = &outputs[i];
                break;
            }
        }
    }
    /* Priority 3: first digital output (for DVI/HDMI-only boards). */
    if (!selected && num_outputs > 0)
        selected = &outputs[0];

    if (!selected)
    {
        memset(&fallback_out, 0, sizeof(fallback_out));
        fallback_out.is_digital = false;
        fallback_out.encoder_id = ENCODER_OBJECT_ID_INTERNAL_KLDSCP_DAC1;
        fallback_out.hpd_id = RADEON_HPD_NONE;
        selected = &fallback_out;
    }

    /* One-time UNIPHY transmitter init matching radeon_atom_encoder_init(). */
    if (tx_inited && !*tx_inited)
    {
        for (i = 0; i < num_outputs; ++i)
        {
            if (outputs[i].is_digital)
                dce5_atom_uniphy_transmitter(rdev, &outputs[i], 0, ATOM_TRANSMITTER_ACTION_INIT);
        }
        *tx_inited = true;
    }

    /* Validate SetPixelClock command table revision before touching any display hardware. */
    {
        uint8_t spc_frev = 0, spc_crev = 0;
        int spc_idx = GetIndexIntoMasterTable(COMMAND, SetPixelClock);
        if (!atom_parse_cmd_header(rdev->mode_info.atom_context, spc_idx, &spc_frev, &spc_crev) ||
            spc_frev != 1 || (spc_crev != 5 && spc_crev != 6))
        {
            DRM_ERROR("radeon_dce5: unsupported SetPixelClock table rev %u.%u\n",
                      spc_frev, spc_crev);
            return -ENOTSUPP;
        }
    }

    /* Compute PLL dividers before touching display hardware so invalid clocks abort cleanly. */
    adjusted_clock = dce5_atom_adjust_pll(rdev, selected, t->clock_khz,
                                          &pll_flags, &ref_override, &post_override);
    pll = rdev->clock.p1pll;
    pll.flags = pll_flags;
    pll.reference_div = ref_override;
    pll.post_div = post_override;
    radeon_compute_pll_avivo(&pll, adjusted_clock, &dot_clock,
                             &fb_div, &frac_fb_div, &ref_div, &post_div);
    if (fb_div == 0 || ref_div == 0 || post_div == 0)
    {
        DRM_ERROR("radeon_dce5: PLL solver failed for %ux%u (%u kHz)\n",
                  width, height, t->clock_khz);
        return -EINVAL;
    }

    /* 1. Quiesce outputs and lock CRTC0 before re-programming clocks and timing. */
    dce5_atom_lock_crtc0(rdev, ATOM_ENABLE);
    if (num_outputs > 0)
    {
        for (i = 0; i < num_outputs; ++i)
        {
            if (outputs[i].is_digital)
                dce5_atom_uniphy_transmitter(rdev, &outputs[i], t->clock_khz,
                                             ATOM_TRANSMITTER_ACTION_DISABLE);
            else
                dce5_atom_dac1_control(rdev, t->clock_khz, ATOM_DISABLE);
        }
    }
    else
    {
        if (selected->is_digital)
            dce5_atom_uniphy_transmitter(rdev, selected, t->clock_khz,
                                         ATOM_TRANSMITTER_ACTION_DISABLE);
        else
            dce5_atom_dac1_control(rdev, t->clock_khz, ATOM_DISABLE);
    }
    dce5_atom_blank_crtc0(rdev, ATOM_ENABLE);
    dce5_atom_enable_crtc0_memreq(rdev, ATOM_DISABLE);
    dce5_atom_enable_crtc0(rdev, ATOM_DISABLE);

    /* 2. Route CRTC0 to selected encoder and configure FMT for 8-bpc digital output. */
    dce5_atom_select_crtc0_source(rdev, selected);
    if (selected->is_digital)
        WREG32(FMT_BIT_DEPTH_CONTROL, FMT_TRUNCATE_EN | FMT_TRUNCATE_DEPTH);

    /* 3. Program PPLL1 pixel clock for CRTC0. */
    dce5_atom_disable_ss_ppll1(rdev);
    ret = dce5_atom_program_ppll1(rdev, selected, t->clock_khz,
                                  ref_div, fb_div, frac_fb_div, post_div);
    if (ret)
    {
        DRM_ERROR("radeon_dce5: SetPixelClock failed (%d)\n", ret);
        dce5_atom_enable_crtc0(rdev, ATOM_ENABLE);
        dce5_atom_enable_crtc0_memreq(rdev, ATOM_ENABLE);
        dce5_atom_blank_crtc0(rdev, ATOM_DISABLE);
        dce5_atom_lock_crtc0(rdev, ATOM_DISABLE);
        if (selected->is_digital)
            dce5_atom_uniphy_transmitter(rdev, selected, t->clock_khz, ATOM_TRANSMITTER_ACTION_ENABLE);
        else
            dce5_atom_dac1_control(rdev, t->clock_khz, ATOM_ENABLE);
        return ret;
    }

    /* 4. Program CRTC0 DTD timings. */
    dce5_atom_set_dtd_timing_crtc0(rdev, t);

    /* 5. Program GRPH0 linear 32-bpp XRGB8888 scanout surface. */
    fb_location = rdev->mc.vram_start + fb_vram_offset;
    WREG32(AVIVO_D1VGA_CONTROL, 0);
    WREG32(EVERGREEN_CUR_CONTROL, 0);
    WREG32(EVERGREEN_GRPH_FLIP_CONTROL, 0);
    WREG32(EVERGREEN_GRPH_PRIMARY_SURFACE_ADDRESS_HIGH, upper_32_bits(fb_location));
    WREG32(EVERGREEN_GRPH_SECONDARY_SURFACE_ADDRESS_HIGH, upper_32_bits(fb_location));
    WREG32(EVERGREEN_GRPH_PRIMARY_SURFACE_ADDRESS,
           (u32)fb_location & EVERGREEN_GRPH_SURFACE_ADDRESS_MASK);
    WREG32(EVERGREEN_GRPH_SECONDARY_SURFACE_ADDRESS,
           (u32)fb_location & EVERGREEN_GRPH_SURFACE_ADDRESS_MASK);
    WREG32(EVERGREEN_GRPH_CONTROL,
           EVERGREEN_GRPH_DEPTH(EVERGREEN_GRPH_DEPTH_32BPP) |
           EVERGREEN_GRPH_FORMAT(EVERGREEN_GRPH_FORMAT_ARGB8888));
    WREG32(EVERGREEN_GRPH_SWAP_CONTROL,
           EVERGREEN_GRPH_ENDIAN_SWAP(EVERGREEN_GRPH_ENDIAN_NONE));
    WREG32_P(EVERGREEN_GRPH_LUT_10BIT_BYPASS_CONTROL, 0, ~EVERGREEN_LUT_10BIT_BYPASS_EN);
    WREG32(EVERGREEN_GRPH_SURFACE_OFFSET_X, 0);
    WREG32(EVERGREEN_GRPH_SURFACE_OFFSET_Y, 0);
    WREG32(EVERGREEN_GRPH_X_START, 0);
    WREG32(EVERGREEN_GRPH_Y_START, 0);
    WREG32(EVERGREEN_GRPH_X_END, width);
    WREG32(EVERGREEN_GRPH_Y_END, height);
    WREG32(EVERGREEN_GRPH_PITCH, pitch_pixels);
    WREG32(EVERGREEN_GRPH_ENABLE, 1);
    WREG32(EVERGREEN_DESKTOP_HEIGHT, height);
    WREG32(EVERGREEN_VIEWPORT_START, 0);
    WREG32(EVERGREEN_VIEWPORT_SIZE, (width << 16) | ((height + 1u) & ~1u));
    WREG32(EVERGREEN_MASTER_UPDATE_MODE, 0);

    /* 6. Update line buffer split and FIFO watermarks for the new mode. */
    dce5_program_lb_and_watermarks_crtc0(rdev, t);

    /* 7. Overscan, scaler, and progressive data format. */
    dce5_atom_overscan_crtc0(rdev);
    dce5_atom_disable_scaler0(rdev);
    WREG32(EVERGREEN_DATA_FORMAT, 0);

    /* 8. Enable CRTC0, unblank, load linear LUT, and release double-buffer lock. */
    dce5_atom_enable_crtc0(rdev, ATOM_ENABLE);
    dce5_atom_enable_crtc0_memreq(rdev, ATOM_ENABLE);
    dce5_atom_blank_crtc0(rdev, ATOM_DISABLE);
    dce5_load_linear_lut_crtc0(rdev);
    dce5_atom_lock_crtc0(rdev, ATOM_DISABLE);

    /* 9. Enable the selected physical output encoder/transmitter. */
    if (selected->is_digital)
    {
        dce5_atom_dig_encoder_setup(rdev, selected, t->clock_khz, ATOM_ENCODER_CMD_SETUP, 0);
        if (ASIC_IS_DCE41(rdev) || ASIC_IS_DCE5(rdev))
        {
            dce5_atom_dig_encoder_setup(rdev, selected, t->clock_khz,
                                        ATOM_ENCODER_CMD_SETUP_PANEL_MODE,
                                        DP_PANEL_MODE_EXTERNAL_DP_MODE);
        }
        dce5_atom_uniphy_transmitter(rdev, selected, t->clock_khz, ATOM_TRANSMITTER_ACTION_ENABLE);
    }
    else
    {
        dce5_atom_dac1_control(rdev, t->clock_khz, ATOM_ENABLE);
    }

    DRM_INFO("radeon_dce5: CRTC0 %ux%u@60 32bpp linear pitch=%upx fb=0x%llx "
             "pll=%u.%u/%u/%u (%u kHz) out=%s(enc=0x%02x dig=%u hpd=%d conn=%d)\n",
             width, height, pitch_pixels, (unsigned long long)fb_location,
             fb_div, frac_fb_div, ref_div, post_div, dot_clock * 10u,
             selected->is_digital ? "TMDS" : "VGA",
             selected->encoder_id, selected->dig_encoder,
             (int)selected->hpd_id, selected->connected ? 1 : 0);
    return 0;
}

void radeon_dce5_flip_crtc0(struct radeon_device *rdev,
                            uint64_t fb_vram_offset,
                            uint32_t pitch_bytes,
                            bool async)
{
    uint64_t fb_location;
    uint32_t pitch_pixels;
    uint32_t tmp;

    if (!rdev || !rdev->rmmio || pitch_bytes == 0 || (pitch_bytes & 255u) != 0)
        return;

    fb_location = rdev->mc.vram_start + fb_vram_offset;
    pitch_pixels = pitch_bytes >> 2;

    /* Lock CRTC0 GRPH double-buffered registers so pitch + 64-bit address
     * latch atomically on the next VBlank (or HBlank when async == true). */
    tmp = RREG32(EVERGREEN_GRPH_UPDATE);
    tmp |= EVERGREEN_GRPH_UPDATE_LOCK;
    WREG32(EVERGREEN_GRPH_UPDATE, tmp);

    WREG32(EVERGREEN_GRPH_FLIP_CONTROL,
           async ? EVERGREEN_GRPH_SURFACE_UPDATE_H_RETRACE_EN : 0);
    WREG32(EVERGREEN_GRPH_PITCH, pitch_pixels);
    WREG32(EVERGREEN_GRPH_PRIMARY_SURFACE_ADDRESS_HIGH, upper_32_bits(fb_location));
    WREG32(EVERGREEN_GRPH_SECONDARY_SURFACE_ADDRESS_HIGH, upper_32_bits(fb_location));
    WREG32(EVERGREEN_GRPH_PRIMARY_SURFACE_ADDRESS,
           (uint32_t)fb_location & EVERGREEN_GRPH_SURFACE_ADDRESS_MASK);
    WREG32(EVERGREEN_GRPH_SECONDARY_SURFACE_ADDRESS,
           (uint32_t)fb_location & EVERGREEN_GRPH_SURFACE_ADDRESS_MASK);

    tmp &= ~EVERGREEN_GRPH_UPDATE_LOCK;
    WREG32(EVERGREEN_GRPH_UPDATE, tmp);
    (void)RREG32(EVERGREEN_GRPH_PRIMARY_SURFACE_ADDRESS);
}

void radeon_dce5_set_cursor_crtc0(struct radeon_device *rdev,
                                  bool visible,
                                  uint64_t cursor_vram_offset,
                                  int32_t x,
                                  int32_t y,
                                  uint32_t hot_x,
                                  uint32_t hot_y,
                                  uint32_t mode_w,
                                  uint32_t mode_h,
                                  bool flush_hdp)
{
    int64_t left, top;
    uint32_t xorigin = 0, yorigin = 0;
    uint64_t cur_location;
    uint32_t control;

    if (!rdev || !rdev->rmmio)
        return;

    if (flush_hdp && rdev->asic && rdev->asic->mmio_hdp_flush)
        rdev->asic->mmio_hdp_flush(rdev);

    if (!visible || mode_w == 0 || mode_h == 0 ||
        hot_x >= 64u || hot_y >= 64u ||
        (cursor_vram_offset & 0xFFFu) != 0)
    {
        WREG32(EVERGREEN_CUR_UPDATE, EVERGREEN_CURSOR_UPDATE_LOCK);
        WREG32(EVERGREEN_CUR_CONTROL, 0);
        WREG32(EVERGREEN_CUR_UPDATE, 0);
        (void)RREG32(EVERGREEN_CUR_CONTROL);
        return;
    }

    left = (int64_t)x - (int64_t)hot_x;
    top = (int64_t)y - (int64_t)hot_y;
    if (left >= (int64_t)mode_w || top >= (int64_t)mode_h ||
        left <= -64 || top <= -64)
    {
        WREG32(EVERGREEN_CUR_UPDATE, EVERGREEN_CURSOR_UPDATE_LOCK);
        WREG32(EVERGREEN_CUR_CONTROL, 0);
        WREG32(EVERGREEN_CUR_UPDATE, 0);
        (void)RREG32(EVERGREEN_CUR_CONTROL);
        return;
    }

    if (left < 0)
    {
        xorigin = (uint32_t)(-left);
        if (xorigin > 63u)
            xorigin = 63u;
        left = 0;
    }
    if (top < 0)
    {
        yorigin = (uint32_t)(-top);
        if (yorigin > 63u)
            yorigin = 63u;
        top = 0;
    }

    cur_location = rdev->mc.vram_start + cursor_vram_offset;
    control = EVERGREEN_CURSOR_EN |
              EVERGREEN_CURSOR_MODE(EVERGREEN_CURSOR_24_8_UNPRE_MULT) |
              EVERGREEN_CURSOR_URGENT_CONTROL(EVERGREEN_CURSOR_URGENT_1_2);

    WREG32(EVERGREEN_CUR_UPDATE, EVERGREEN_CURSOR_UPDATE_LOCK);
    WREG32(EVERGREEN_CUR_HOT_SPOT, (xorigin << 16) | (yorigin & 0xFFFFu));
    WREG32(EVERGREEN_CUR_POSITION, (((uint32_t)left & 0xFFFFu) << 16) | ((uint32_t)top & 0xFFFFu));
    WREG32(EVERGREEN_CUR_SIZE, ((64u - 1u) << 16) | (64u - 1u));
    WREG32(EVERGREEN_CUR_SURFACE_ADDRESS_HIGH, upper_32_bits(cur_location));
    WREG32(EVERGREEN_CUR_SURFACE_ADDRESS,
           (uint32_t)cur_location & EVERGREEN_CUR_SURFACE_ADDRESS_MASK);
    WREG32(EVERGREEN_CUR_CONTROL, control);
    WREG32(EVERGREEN_CUR_UPDATE, 0);
    (void)RREG32(EVERGREEN_CUR_CONTROL);
}
