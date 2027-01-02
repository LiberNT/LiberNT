add_executable(d2d1_apitest ArcRotation.c BitmapCost.c ClearTypeComposite.c cleartype.rc BitmapSourceEffect.c BlendTransform.c BuiltinEffects.c ColorContext.c CommandList.c CubicCurves.c DrawTargets.c EffectDraw.c ImageComposite.c EffectGraph.c EffectImpl.c FillMesh.c GradientStops.c GeometryOps.c Layer.c Path.c PrimitiveBlend.c PrivateFactory.c ShapeGeometry.c SharedBitmap.c SubresourceSurface.c SvgDocument.c TargetSupport.c TextAtlas.c testlist.c)
set_module_type(d2d1_apitest win32cui)
add_importlibs(d2d1_apitest d2d1 d3d11 dwrite psapi ole32 msvcrt kernel32)
add_rostests_file(TARGET d2d1_apitest)
