/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify Contrast theme visual style restoration expands REG_EXPAND_SZ
 *              paths, falls back to default Aero on failure, and propagates errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "contraststyle.h"

typedef struct
{
    int expand_calls;
    int apply_calls;
    int fail_first_apply;
    int fail_all_apply;
    int last_color_present;
    int last_size_present;
    wchar_t last_style[256];
    wchar_t last_color[64];
    wchar_t last_size[64];
} MOCK_CTX;

static int
mock_expand(const wchar_t *input, wchar_t *output, size_t output_cap, void *vctx)
{
    MOCK_CTX *ctx = (MOCK_CTX *)vctx;
    const wchar_t *prefix = L"%SystemRoot%";
    size_t prefix_len = wcslen(prefix);

    ctx->expand_calls++;
    if (wcsncmp(input, prefix, prefix_len) == 0)
    {
        const wchar_t *sysroot = L"C:\\Windows";
        size_t need = wcslen(sysroot) + wcslen(input + prefix_len) + 1;
        if (need > output_cap)
            return 0;
        wcscpy(output, sysroot);
        wcscat(output, input + prefix_len);
        return 1;
    }
    if (wcslen(input) + 1 > output_cap)
        return 0;
    wcscpy(output, input);
    return 1;
}

static int
mock_apply(const wchar_t *style, const wchar_t *color, const wchar_t *size, void *vctx)
{
    MOCK_CTX *ctx = (MOCK_CTX *)vctx;

    ctx->apply_calls++;
    ctx->last_color_present = color != NULL;
    ctx->last_size_present = size != NULL;
    wcsncpy(ctx->last_style, style ? style : L"", sizeof(ctx->last_style) / sizeof(ctx->last_style[0]) - 1);
    ctx->last_style[sizeof(ctx->last_style) / sizeof(ctx->last_style[0]) - 1] = L'\0';
    wcsncpy(ctx->last_color, color ? color : L"", sizeof(ctx->last_color) / sizeof(ctx->last_color[0]) - 1);
    ctx->last_color[sizeof(ctx->last_color) / sizeof(ctx->last_color[0]) - 1] = L'\0';
    wcsncpy(ctx->last_size, size ? size : L"", sizeof(ctx->last_size) / sizeof(ctx->last_size[0]) - 1);
    ctx->last_size[sizeof(ctx->last_size) / sizeof(ctx->last_size[0]) - 1] = L'\0';

    if (ctx->fail_all_apply)
        return 0;
    if (ctx->fail_first_apply && ctx->apply_calls == 1)
        return 0;
    /* Simulate LoadLibraryExW failing on unexpanded environment variables. */
    if (style && wcschr(style, L'%') != NULL)
        return 0;
    return 1;
}

static int failures = 0;

static void
check(int cond, const char *msg)
{
    if (!cond)
    {
        fprintf(stderr, "FAIL: %s\n", msg);
        failures++;
    }
}

int
main(void)
{
    MOCK_CTX ctx;
    int ok;

    /* 1. Windows 11 default REG_EXPAND_SZ DllName expands before SetSystemVisualStyle. */
    memset(&ctx, 0, sizeof(ctx));
    ok = ContrastRestoreVisualStyleCore(
        L"%SystemRoot%\\resources\\themes\\Aero\\Aero.msstyles",
        L"NormalColor",
        L"NormalSize",
        L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles",
        mock_expand,
        mock_apply,
        &ctx);
    check(ok == 1, "expanded REG_EXPAND_SZ DllName should succeed");
    check(ctx.expand_calls == 1, "expand should be called once for %SystemRoot% path");
    check(ctx.apply_calls == 1, "apply should succeed on first attempt after expansion");
    check(wcscmp(ctx.last_style, L"C:\\Windows\\resources\\themes\\Aero\\Aero.msstyles") == 0,
          "expanded path should be passed to SetSystemVisualStyle");
    check(wcscmp(ctx.last_color, L"NormalColor") == 0, "saved color should be preserved");
    check(wcscmp(ctx.last_size, L"NormalSize") == 0, "saved size should be preserved");

    /* 2. Already-expanded path skips expansion and applies directly. */
    memset(&ctx, 0, sizeof(ctx));
    ok = ContrastRestoreVisualStyleCore(
        L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles",
        L"Normal Color",
        L"Normal Size",
        L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles",
        mock_expand,
        mock_apply,
        &ctx);
    check(ok == 1, "plain path should succeed");
    check(ctx.expand_calls == 0, "plain path should not invoke expand");
    check(ctx.apply_calls == 1, "plain path should apply once");

    /* 3. Failing saved style (e.g. removed custom .msstyles or invalid color) falls back to default Aero. */
    memset(&ctx, 0, sizeof(ctx));
    ctx.fail_first_apply = 1;
    ok = ContrastRestoreVisualStyleCore(
        L"C:\\Windows\\Resources\\Themes\\Custom\\missing.msstyles",
        L"BadColor",
        L"BadSize",
        L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles",
        mock_expand,
        mock_apply,
        &ctx);
    check(ok == 1, "fallback to default Aero should succeed when saved style fails");
    check(ctx.apply_calls == 2, "should retry once with fallback Aero");
    check(wcscmp(ctx.last_style, L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles") == 0,
          "fallback should pass default Aero path");
    check(!ctx.last_color_present, "fallback should pass NULL color");
    check(!ctx.last_size_present, "fallback should pass NULL size");

    /* 4. Empty saved style goes straight to default Aero fallback. */
    memset(&ctx, 0, sizeof(ctx));
    ok = ContrastRestoreVisualStyleCore(
        L"",
        L"",
        L"",
        L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles",
        mock_expand,
        mock_apply,
        &ctx);
    check(ok == 1, "empty saved style should use default Aero fallback");
    check(ctx.apply_calls == 1, "empty saved style should only invoke apply once");
    check(wcscmp(ctx.last_style, L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles") == 0,
          "empty saved style should apply default Aero");

    /* 5. Total failure propagates 0 so caller keeps ContrastPalette for retry. */
    memset(&ctx, 0, sizeof(ctx));
    ctx.fail_all_apply = 1;
    ok = ContrastRestoreVisualStyleCore(
        L"%SystemRoot%\\resources\\themes\\Aero\\Aero.msstyles",
        L"NormalColor",
        L"NormalSize",
        L"C:\\Windows\\Resources\\Themes\\Aero\\aero.msstyles",
        mock_expand,
        mock_apply,
        &ctx);
    check(ok == 0, "total failure should return 0");
    check(ctx.apply_calls == 2, "total failure should try saved then fallback");

    if (failures == 0)
        printf("PASS: systemsettings.contrast_style (5 cases)\n");
    return failures ? 1 : 0;
}
