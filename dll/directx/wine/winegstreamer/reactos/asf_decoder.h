/*
 * PROJECT:     LiberNT Windows Media reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decoding of compressed ASF streams for the Windows Media reader
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

struct asf_decoder;

HRESULT asf_decoder_create(const struct wg_format *codec, const struct wg_format *output,
        struct asf_decoder **decoder);
void asf_decoder_destroy(struct asf_decoder *decoder);
HRESULT asf_decoder_decode(struct asf_decoder *decoder, const BYTE *data, DWORD size,
        BYTE **output, DWORD *output_size);
void asf_decoder_flush(struct asf_decoder *decoder);
