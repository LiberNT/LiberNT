#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Extended-frame caption buttons must preserve the window's top edge
# COPYRIGHT:   Copyright 2026 ZorroDJ <ugo@mydsl.it>
import argparse
import ast
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', default='cc')
parser.add_argument('--gpu-only', action='store_true')
parser.add_argument('--hlsl-only', action='store_true')
args = parser.parse_args()
root = pathlib.Path(args.root)
source = (root / 'base/system/dwm/dwm.c').read_text()
frames = (root / 'base/system/dwm/framebuttons.c').read_text()


def extract(text, name):
    match = re.search(r'(?ms)^(?:static )?(?:void|ULONG|LONG|VOID)\n' + name + r'\(.*?^\}', text)
    if not match:
        raise RuntimeError(f'{name} not found')
    return match.group()


fixture = r'''
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef int64_t LONGLONG;
typedef size_t SIZE_T;
typedef uint8_t BYTE;
typedef int BOOL;
#define VOID void
#define TRUE 1
#define FALSE 0
#define DWM_CAPTION_BUTTONS 3
#define DWM_ANIM_TAPS 4
#define DWM_WINDOW_FRAME_ALPHA 1
#define DWM_WINDOW_PREMULTIPLIED_ALPHA 2
#define DWM_BACKDROP_MAIN 2
#define DWM_BACKDROP_TABBED 4
#define DWM_BACKDROP_TRANSIENT 3
#define DWM_BACKDROP_REGION_WINDOW 2
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
typedef struct { LONG left, top, right, bottom; } RECTL;
typedef struct {
    RECTL CaptionButtons[3];
    LONG cx, cy, ClientX, ClientY;
    ULONG ClientWidth, ClientHeight, Stride, CornerRadius, LayerFlags;
    ULONG BackdropNcExtendLeft, BackdropNcExtend, BackdropNcExtendRight, BackdropNcExtendBottom;
    ULONG BackdropType, BackdropRegion, BackdropColor, BackdropColorization, BackdropOpacity;
} DWM_WIN;
static LONG *g_animCols;
static const ULONG *TestButtons[3];
static ULONG ButtonColor;
static BOOL DwmEnsureAnimColumns(LONG width) {
    g_animCols = realloc(g_animCols, (size_t)width*3*sizeof(LONG));
    assert(g_animCols);
    return TRUE;
}
static ULONG DwmFrameKey(const DWM_WIN *w) { return ButtonColor; }
static const ULONG *DwmFrameButtonImage(const DWM_WIN *w, ULONG b, ULONG c) { return TestButtons[b]; }
static LONG DwmBackdropNcLeft(const DWM_WIN *w) { return 0; }
static LONG DwmBackdropNcBottom(const DWM_WIN *w) { return 0; }
static LONG DwmBackdropInteriorRight(const DWM_WIN *w) { return w->cx; }
static LONG DwmBackdropInteriorBottom(const DWM_WIN *w) { return w->cy; }
static ULONG DwmChannelDistance(ULONG a, ULONG b) { return 0; }
static ULONG DwmMaterialWeight(ULONG a, ULONG b) { return 0; }
static ULONG DwmFrameMaterial(ULONG s, ULONG u, const DWM_WIN *w, ULONG b, ULONG c, const ULONG *p) { return s; }
static void DwmBlendConstantGlass(ULONG *d, const ULONG *b, LONG n, ULONG c, ULONG k, ULONG o, ULONG w) { abort(); }
'''
harness = r'''
static int Failures;
#define CHECK(c, label) do { if (!(c)) { fprintf(stderr, "FAIL: %s\n", label); ++Failures; } } while (0)
static void Band(void) {
    DWM_WIN w = {{{1894,0,1986,42},{1842,0,1894,42},{1786,0,1842,42}},2000,1360,13,0};
    ULONG src[2000]={0}, under[2000], dst[2000], edge[2]={0x959595,0x596276};
    ULONG close[92*42], maximize[52*42], minimize[56*42];
    const ULONG *buttons[3]={close,maximize,minimize};
    const ULONG fills[]={0x202838,0x505860,0xc42b1c};
    for (unsigned mode=0;mode<3;++mode) {
        for (unsigned i=0;i<2000;++i) under[i]=0x102030;
        for (unsigned i=0;i<92*42;++i) close[i]=fills[mode];
        for (unsigned i=0;i<52*42;++i) maximize[i]=fills[mode];
        for (unsigned i=0;i<56*42;++i) minimize[i]=fills[mode];
        for (LONG row=0;row<2;++row) {
            DwmBlendFrameBand(dst,under,src,NULL,2000,0,row,&w,FALSE,0,0,fills[mode],buttons,255,edge,13);
            CHECK(dst[1785]==edge[row], "edge immediately before first button");
            CHECK(dst[1786]==edge[row] && dst[1842]==edge[row] && dst[1894]==edge[row],
                  "edge across minimize, maximize and close, including hot/pressed fills");
        }
        DwmBlendFrameBand(dst,under,src,NULL,2000,0,3,&w,FALSE,0,0,fills[mode],buttons,255,NULL,13);
        CHECK(dst[1786]==fills[mode] && dst[1894]==fills[mode], "button interiors unchanged");
        memcpy(dst,under,sizeof(dst));
        DwmBlendFrameBand(dst,under,src,NULL,1,1894,0,&w,FALSE,0,0,fills[mode],buttons,128,edge,13);
        CHECK(dst[0]==DwmCoverPixel(under[0],edge[0],128), "clipped alpha-blended edge under close");
    }
    w.CornerRadius=8;
    memcpy(dst,under,sizeof(dst));
    DwmBlendFrameBand(dst,under,src,NULL,2000,0,0,&w,FALSE,0,0,0x202838,buttons,255,edge,8);
    CHECK(dst[0]==under[0], "rounded corner coverage retained");
    CHECK(dst[1786]==edge[0], "edge outside rounded corner retained");
}
static void Scaled(void) {
    DWM_WIN w = {{{220,0,312,24},{194,0,220,24},{166,0,194,24}},320,96,8,0};
    ULONG pixels[320*96]={0}, under[640*192], out[640*192];
    ULONG close[92*24], maximize[26*24], minimize[28*24];
    const ULONG edge=0x959595;
    ButtonColor=0x202838;
    w.ClientWidth=304; w.ClientHeight=88; w.Stride=320*4;
    w.BackdropNcExtend=32; w.CornerRadius=8; w.LayerFlags=DWM_WINDOW_FRAME_ALPHA;
    for (unsigned i=0;i<92*24;++i) close[i]=ButtonColor;
    for (unsigned i=0;i<26*24;++i) maximize[i]=ButtonColor;
    for (unsigned i=0;i<28*24;++i) minimize[i]=ButtonColor;
    TestButtons[0]=close; TestButtons[1]=maximize; TestButtons[2]=minimize;
    for (unsigned y=0;y<96;++y) {
        for (unsigned x=0;x<8;++x) pixels[y*320+x] = x<2 ? edge : ButtonColor;
    }
    for (unsigned i=0;i<640*192;++i) under[i]=0x102030;
    for (LONG scale=1;scale<=2;++scale) {
        LONG width=320*scale, height=96*scale;
        memcpy(out,under,sizeof(out));
        DwmBlitScaled(out,width,0,0,width,height,(const BYTE*)pixels,320,96,w.Stride,
                      0,0,width,height,255,&w,NULL,8*scale);
        CHECK(out[250*scale]==edge && out[width*scale+250*scale]==edge, "scaled frame preserves outer edge under buttons");
        CHECK(out[4*scale*width+250*scale]==ButtonColor, "scaled button interior unchanged");
        CHECK(out[0]==under[0], "scaled corner remains clipped");
    }
    w.LayerFlags |= DWM_WINDOW_PREMULTIPLIED_ALPHA;
    memcpy(out,under,sizeof(out));
    DwmBlitScaled(out,320,0,0,320,96,(const BYTE*)pixels,320,96,w.Stride,
                  0,0,320,96,128,&w,NULL,8);
    CHECK(out[250]==DwmCoverPixel(under[250],edge,128), "premultiplied animated edge retains window alpha");
    w.LayerFlags=DWM_WINDOW_FRAME_ALPHA;
    w.BackdropType=DWM_BACKDROP_TRANSIENT; w.BackdropRegion=1;
    w.BackdropColor=0x28201c; w.BackdropColorization=0x332b27; w.BackdropOpacity=255;
    ButtonColor=0x272b33;
    for (unsigned i=0;i<92*24;++i) close[i]=ButtonColor;
    for (unsigned i=0;i<26*24;++i) maximize[i]=ButtonColor;
    for (unsigned i=0;i<28*24;++i) minimize[i]=ButtonColor;
    for (unsigned y=0;y<32;++y)
        for (unsigned x=8;x<166;++x) pixels[y*320+x]=0x1c2028;
    memcpy(out,under,sizeof(out));
    DwmBlitScaled(out,320,0,0,320,96,(const BYTE*)pixels,320,96,w.Stride,
                  0,0,320,96,255,&w,NULL,8);
    CHECK(out[4*320+100]==ButtonColor && out[4*320+250]==ButtonColor,
          "scaled inactive caption fill matches button palette");
}
static void Palette(void) {
    DWM_WIN w = {{{50,0,100,10},{0},{0}},200,100,0,0};
    ULONG source[200], under[200]={0}, dest[200], button[50*10];
    const ULONG *buttons[3]={button,NULL,NULL};
    const ULONG base[]={0x1c2028,0xfafafa};
    const ULONG inactive[]={0x272b33,0xf3f3f3};
    for (unsigned theme=0;theme<2;++theme)
        for (unsigned transition=0;transition<3;++transition) {
            ULONG key=transition==1 ? inactive[theme] : base[theme];
            for (unsigned x=0;x<200;++x) source[x]=x>=50 && x<100 ? 0 : base[theme];
            source[120]=0x658db7;
            for (unsigned i=0;i<50*10;++i) button[i]=key;
            DwmBlendFrameBand(dest,under,source,NULL,200,0,3,&w,FALSE,base[theme],inactive[theme],
                              key,buttons,255,NULL,0);
            CHECK(dest[20]==key && dest[70]==key, "active/inactive/reactivated caption matches button palette");
            CHECK(dest[120]==0x658db7, "non-key caption content retains its color");
            ULONG edge[]={base[theme]};
            DwmBlendFrameBand(dest,under,source,NULL,200,0,0,&w,FALSE,base[theme],inactive[theme],
                              key,buttons,255,edge,0);
            CHECK(dest[20]==base[theme] && dest[70]==base[theme], "real edge is not recolored as client fill");
        }
}
int main(void) {
    Band();
    Scaled();
    Palette();
    free(g_animCols);
    if (!Failures) puts("PASS: caption edge, palette transitions, content colors, clipping, alpha, corners and scaled frames");
    return Failures ? 1 : 0;
}
'''
functions = ''.join(extract(source, name) for name in [
    'DwmCornerAlpha', 'DwmEdgeLines', 'DwmClientTopEdge', 'DwmClientTopEdgePixel',
    'DwmDivideChannel255', 'DwmCoverPixel', 'DwmBlendFrameBand'])
functions += extract(frames, 'DwmFrameInterior')
functions += extract(source, 'DwmBlitScaled')
with tempfile.TemporaryDirectory() as temporary:
    directory = pathlib.Path(temporary)
    if args.hlsl_only:
        header = (root / 'base/system/dwm/gpud3dshader.h').read_text()
        shader = ''.join(ast.literal_eval(part) for part in re.findall(r'"(?:\\.|[^"\\])*"', header))
        test = directory / 'caption-edge.hlsl'
        test.write_text(shader)
        subprocess.run(['glslangValidator', '-D', '-V', '-S', 'frag', '-e', 'WindowPS',
                        '-o', str(directory / 'caption-edge.spv'), str(test)], check=True)
        print('PASS: actual DWM HLSL WindowPS compilation')
        raise SystemExit(0)
    if args.gpu_only:
        template = pathlib.Path(__file__).with_name('dwm-caption-edge-gl.c.in').read_text()
        test = directory / 'caption-edge-gl.c'
        executable = directory / 'caption-edge-gl'
        test.write_text(template.replace('@MATERIAL_HEADER@', str((root / 'base/system/dwm/gpumaterial.h').resolve())))
        subprocess.run([args.cc, '-std=c11', str(test), '-lEGL', '-lGL', '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
        raise SystemExit(0)
    test = directory / 'caption-edge.c'
    executable = directory / 'caption-edge'
    test.write_text(fixture + functions + harness)
    subprocess.run([args.cc, '-std=c11', '-fsanitize=address,undefined',
                    str(test), '-lm', '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
