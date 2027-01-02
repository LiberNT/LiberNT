/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Preserve loader behavior on architectures without an image catalog provider
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <nvs/include/miimage.h>
const MI_IMAGE_CATALOG_OPERATIONS *MiGetImageCatalogOperations(VOID)
{
    return NULL;
}
