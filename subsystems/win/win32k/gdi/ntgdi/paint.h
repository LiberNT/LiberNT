#pragma once

BOOL APIENTRY FillSolid (SURFOBJ* Surface, RECTL* Dimensions, ULONG iColor);
BOOL APIENTRY FillPolygon ( DC* dc, SURFACE* pSurface, BRUSHOBJ* BrushObj, MIX RopMode, CONST PPOINT Points, INT Count, RECTL BoundRect );
BOOL FASTCALL IntFillPolygon(CLIPOBJ *ClipObj, SURFACE *psurf, BRUSHOBJ *BrushObj,
    CONST PPOINT Points, int Count, RECTL DestRect, POINTL *BrushOrigin, const RECTL *Clip);
BOOL FASTCALL IntPolygon(HDC,POINT *,int);
