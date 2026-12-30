/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decoder entry points of a build without FFmpeg
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "gst_private.h"
#include "asf_decoder.h"

HRESULT asf_decoder_create(const struct wg_format *codec, const struct wg_format *output,
        struct asf_decoder **decoder)
{
    *decoder = NULL;
    return E_NOTIMPL;
}

void asf_decoder_destroy(struct asf_decoder *decoder)
{
}

HRESULT asf_decoder_decode(struct asf_decoder *decoder, const BYTE *data, DWORD size,
        BYTE **output, DWORD *output_size)
{
    *output = NULL;
    *output_size = 0;
    return E_NOTIMPL;
}

void asf_decoder_flush(struct asf_decoder *decoder)
{
}
