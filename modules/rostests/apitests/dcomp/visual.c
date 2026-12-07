#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <guiddef.h>
#include <objbase.h>

typedef HRESULT (WINAPI *dcomposition_create_device2_fn)(IUnknown *, REFIID, void **);
typedef HRESULT (WINAPI *create_visual_fn)(void *, void **);
typedef HRESULT (WINAPI *set_object_fn)(void *, void *);
typedef ULONG (WINAPI *release_fn)(void *);

static const GUID iid_dcomposition_desktop_device =
    {0x5f4633fe, 0x1e08, 0x4cb8, {0x8c, 0x75, 0xce, 0x24, 0x33, 0x3f, 0x56, 0x02}};

START_TEST(visual_reset)
{
    dcomposition_create_device2_fn create_device;
    HMODULE dcomp;
    void **device_vtbl, **visual_vtbl;
    void *device = NULL, *visual = NULL;
    HRESULT hr;

    dcomp = LoadLibraryW(L"dcomp.dll");
    ok(dcomp != NULL, "LoadLibraryW failed, error %lu\n", GetLastError());
    if (!dcomp)
        return;

    create_device = (dcomposition_create_device2_fn)GetProcAddress(dcomp,
            "DCompositionCreateDevice2");
    ok(create_device != NULL, "DCompositionCreateDevice2 is unavailable\n");
    if (!create_device)
    {
        FreeLibrary(dcomp);
        return;
    }

    hr = create_device(NULL, &iid_dcomposition_desktop_device, &device);
    ok(hr == S_OK, "DCompositionCreateDevice2 returned %#lx\n", hr);
    ok(device != NULL, "DCompositionCreateDevice2 returned a NULL device\n");
    if (!device)
    {
        FreeLibrary(dcomp);
        return;
    }

    device_vtbl = *(void ***)device;
    hr = ((create_visual_fn)device_vtbl[6])(device, &visual);
    ok(hr == S_OK, "CreateVisual returned %#lx\n", hr);
    ok(visual != NULL, "CreateVisual returned a NULL visual\n");
    if (visual)
    {
        visual_vtbl = *(void ***)visual;
        hr = ((set_object_fn)visual_vtbl[7])(visual, NULL);
        ok(hr == S_OK, "SetTransform(NULL) returned %#lx\n", hr);
        hr = ((set_object_fn)visual_vtbl[13])(visual, NULL);
        ok(hr == S_OK, "SetClip(NULL) returned %#lx\n", hr);
        ((release_fn)visual_vtbl[2])(visual);
    }

    ((release_fn)device_vtbl[2])(device);
    FreeLibrary(dcomp);
}

typedef HRESULT (WINAPI *set_float_fn)(void *, float);
typedef HRESULT (WINAPI *set_bool_fn)(void *, BOOL);
typedef HRESULT (WINAPI *query_interface_fn)(void *, REFIID, void **);

static const GUID iid_dcomposition_visual3 =
    {0x2775f462, 0xb6c1, 0x4015, {0xb0, 0xbe, 0xb3, 0xe7, 0xd6, 0xa4, 0x97, 0x6d}};

START_TEST(visual3_overloads)
{
    static const float translation[16] =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        10.0f, 20.0f, 0.0f, 1.0f,
    };
    dcomposition_create_device2_fn create_device;
    void **device_vtbl, **visual_vtbl, **visual3_vtbl;
    void *device = NULL, *visual = NULL, *visual3 = NULL;
    HMODULE dcomp;
    HRESULT hr;

    dcomp = LoadLibraryW(L"dcomp.dll");
    ok(dcomp != NULL, "LoadLibraryW failed, error %lu\n", GetLastError());
    if (!dcomp)
        return;
    create_device = (dcomposition_create_device2_fn)GetProcAddress(dcomp, "DCompositionCreateDevice2");
    ok(create_device != NULL, "DCompositionCreateDevice2 is unavailable\n");
    if (!create_device)
    {
        FreeLibrary(dcomp);
        return;
    }
    hr = create_device(NULL, &iid_dcomposition_desktop_device, &device);
    ok(hr == S_OK, "DCompositionCreateDevice2 returned %#lx\n", hr);
    if (!device)
    {
        FreeLibrary(dcomp);
        return;
    }

    device_vtbl = *(void ***)device;
    hr = ((create_visual_fn)device_vtbl[6])(device, &visual);
    ok(hr == S_OK, "CreateVisual returned %#lx\n", hr);
    if (visual)
    {
        visual_vtbl = *(void ***)visual;
        hr = ((query_interface_fn)visual_vtbl[0])(visual, &iid_dcomposition_visual3, &visual3);
        ok(hr == S_OK, "QueryInterface(IDCompositionVisual3) returned %#lx\n", hr);
    }
    if (visual3)
    {
        visual3_vtbl = *(void ***)visual3;
        hr = ((set_float_fn)visual3_vtbl[28])(visual3, 0.0f);
        ok(hr == S_OK, "SetOffsetZ(0.0) returned %#lx\n", hr);
        hr = ((set_float_fn)visual3_vtbl[30])(visual3, 0.5f);
        ok(hr == S_OK, "SetOpacity(0.5) returned %#lx\n", hr);
        hr = ((set_object_fn)visual3_vtbl[31])(visual3, NULL);
        ok(hr == S_OK, "SetTransform(NULL transform) returned %#lx\n", hr);
        hr = ((set_object_fn)visual3_vtbl[32])(visual3, (void *)translation);
        ok(hr == S_OK, "SetTransform(translation matrix) returned %#lx\n", hr);
        hr = ((set_bool_fn)visual3_vtbl[33])(visual3, TRUE);
        ok(hr == S_OK, "SetVisible(TRUE) returned %#lx\n", hr);
        ((release_fn)visual3_vtbl[2])(visual3);
    }
    if (visual)
        ((release_fn)visual_vtbl[2])(visual);
    ((release_fn)device_vtbl[2])(device);
    FreeLibrary(dcomp);
}
