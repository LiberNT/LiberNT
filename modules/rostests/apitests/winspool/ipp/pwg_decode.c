/*
 * PROJECT:     LiberNT printing tests
 * LICENSE:     GPL-2.0-or-later
 * PURPOSE:     Independent CUPS reader. Write raw page samples to stdout.
 */
#include <cups/raster.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    cups_raster_t *Raster = cupsRasterOpen(0, CUPS_RASTER_READ);
    cups_page_header2_t H;
    unsigned char Row[4200 * 3];
    unsigned int Count = 0, Pages = 0, Y;
    int Status = 1;
    if (!Raster)
        return 1;
    while (cupsRasterReadHeader2(Raster, &H))
    {
        unsigned int C = H.cupsNumColors;
        if (!Count)
            Pages = H.cupsInteger[0];
        if (++Count > Pages || H.cupsInteger[0] != Pages ||
            memcmp(H.MediaClass, "PwgRaster", 10) ||
            H.HWResolution[0] != 300 || H.HWResolution[1] != 300 ||
            !H.cupsWidth || !H.cupsHeight || H.cupsWidth > 4200 || H.cupsHeight > 4200 ||
            (C != 1 && C != 3) || H.cupsBitsPerColor != 8 || H.cupsBitsPerPixel != C * 8 ||
            H.cupsColorSpace != (C == 1 ? CUPS_CSPACE_SW : CUPS_CSPACE_SRGB) ||
            H.cupsColorOrder != CUPS_ORDER_CHUNKED || H.cupsBytesPerLine != H.cupsWidth * C)
            goto Done;
        fprintf(stderr, "%u %u %u %u %u %d %d %.64s\n", H.cupsWidth, H.cupsHeight,
                C, H.Duplex, H.Tumble, (int)H.cupsInteger[1], (int)H.cupsInteger[2],
                H.cupsPageSizeName);
        for (Y = 0; Y < H.cupsHeight; ++Y)
            if (cupsRasterReadPixels(Raster, Row, H.cupsBytesPerLine) != H.cupsBytesPerLine ||
                fwrite(Row, 1, H.cupsBytesPerLine, stdout) != H.cupsBytesPerLine)
                goto Done;
    }
    Status = !Pages || Count != Pages;
Done:
    cupsRasterClose(Raster);
    return Status;
}
