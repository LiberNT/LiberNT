#define STANDALONE
#include <apitest.h>

extern void func_ArcRotation(void);
extern void func_BitmapCost(void);
extern void func_BitmapSourceEffect(void);
extern void func_BlendTransform(void);
extern void func_BuiltinEffects(void);
extern void func_ClearTypeComposite(void);
extern void func_ColorContext(void);
extern void func_CommandList(void);
extern void func_CubicCurves(void);
extern void func_DrawTargets(void);
extern void func_EffectDraw(void);
extern void func_ImageComposite(void);
extern void func_EffectGraph(void);
extern void func_GradientStops(void);
extern void func_EffectImpl(void);
extern void func_FillMesh(void);
extern void func_GeometryOps(void);
extern void func_Layer(void);
extern void func_Path(void);
extern void func_PrimitiveBlend(void);
extern void func_PrivateFactory(void);
extern void func_ShapeGeometry(void);
extern void func_SharedBitmap(void);
extern void func_SubresourceSurface(void);
extern void func_SvgDocument(void);
extern void func_TargetSupport(void);
extern void func_TextAtlas(void);

const struct test winetest_testlist[] =
{
    { "ArcRotation", func_ArcRotation },
    { "BitmapCost", func_BitmapCost },
    { "BitmapSourceEffect", func_BitmapSourceEffect },
    { "BlendTransform", func_BlendTransform },
    { "BuiltinEffects", func_BuiltinEffects },
    { "ClearTypeComposite", func_ClearTypeComposite },
    { "ColorContext", func_ColorContext },
    { "CommandList", func_CommandList },
    { "CubicCurves", func_CubicCurves },
    { "DrawTargets", func_DrawTargets },
    { "EffectDraw", func_EffectDraw },
    { "ImageComposite", func_ImageComposite },
    { "EffectGraph", func_EffectGraph },
    { "GradientStops", func_GradientStops },
    { "EffectImpl", func_EffectImpl },
    { "FillMesh", func_FillMesh },
    { "GeometryOps", func_GeometryOps },
    { "Layer", func_Layer },
    { "Path", func_Path },
    { "PrimitiveBlend", func_PrimitiveBlend },
    { "PrivateFactory", func_PrivateFactory },
    { "ShapeGeometry", func_ShapeGeometry },
    { "SharedBitmap", func_SharedBitmap },
    { "SubresourceSurface", func_SubresourceSurface },
    { "SvgDocument", func_SvgDocument },
    { "TargetSupport", func_TargetSupport },
    { "TextAtlas", func_TextAtlas },

    { 0, 0 }
};
