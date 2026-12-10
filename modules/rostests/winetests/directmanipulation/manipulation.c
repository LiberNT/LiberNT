#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <directmanipulation.h>
#include <wine/test.h>

START_TEST(manipulation)
{
    IDirectManipulationManager *manager;
    IDirectManipulationViewport *viewport;
    IDirectManipulationContent *content = NULL;
    IDirectManipulationUpdateManager *update;
    HWND window;
    RECT rect = {0,0,640,480}, result;
    float matrix[6];
    HRESULT hr;
    CoInitialize(NULL);
    window = CreateWindowW(L"STATIC", L"manual viewport", WS_POPUP, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    hr = CoCreateInstance(&CLSID_DirectManipulationManager, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IDirectManipulationManager, (void **)&manager);
    ok(hr == S_OK, "manager activation: %lx\n", hr);
    if (FAILED(hr)) goto done;
    hr = IDirectManipulationManager_Activate(manager, window);
    ok(hr == S_OK, "activate window: %lx\n", hr);
    hr = IDirectManipulationManager_GetUpdateManager(manager, &IID_IDirectManipulationUpdateManager, (void **)&update);
    ok(hr == S_OK, "update manager: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDirectManipulationUpdateManager_Update(update, NULL);
        ok(hr == S_FALSE, "update: %lx\n", hr);
        IDirectManipulationUpdateManager_Release(update);
    }
    hr = IDirectManipulationManager_CreateViewport(manager, NULL, window, &IID_IDirectManipulationViewport, (void **)&viewport);
    ok(hr == S_OK, "viewport: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDirectManipulationViewport_SetViewportRect(viewport, &rect);
        ok(hr == S_OK, "set rect: %lx\n", hr);
        hr = IDirectManipulationViewport_GetViewportRect(viewport, &result);
        ok(hr == S_OK && EqualRect(&rect, &result), "rect round trip: %lx\n", hr);
        hr = IDirectManipulationViewport_GetPrimaryContent(viewport, &IID_IDirectManipulationContent, (void **)&content);
        ok(hr == S_OK, "primary content: %lx\n", hr);
        if (FAILED(hr)) content = NULL;
        if (SUCCEEDED(hr))
        {
            hr = IDirectManipulationViewport_ZoomToRect(viewport, 0, 0, 320, 240, FALSE);
            ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_STATE), "zoom before enable: %lx\n", hr);
            hr = IDirectManipulationContent_GetContentTransform(content, matrix, 6);
            ok(hr == S_OK && matrix[0] == 1 && matrix[3] == 1, "transform before enable: %lx/%f/%f\n", hr, matrix[0], matrix[3]);
        }
        hr = IDirectManipulationViewport_ActivateConfiguration(viewport,
                DIRECTMANIPULATION_CONFIGURATION_INTERACTION | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_X |
                DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_Y | DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_INERTIA |
                DIRECTMANIPULATION_CONFIGURATION_RAILS_X | DIRECTMANIPULATION_CONFIGURATION_RAILS_Y |
                DIRECTMANIPULATION_CONFIGURATION_SCALING);
        ok(hr == S_OK, "activate pan and zoom configuration: %lx\n", hr);
        hr = IDirectManipulationViewport_SetViewportOptions(viewport,
                DIRECTMANIPULATION_VIEWPORT_OPTIONS_MANUALUPDATE | DIRECTMANIPULATION_VIEWPORT_OPTIONS_DISABLEPIXELSNAPPING);
        ok(hr == S_OK, "manual update without pixel snapping: %lx\n", hr);
        hr = IDirectManipulationViewport_SetViewportOptions(viewport, DIRECTMANIPULATION_VIEWPORT_OPTIONS_AUTODISABLE);
        ok(hr == S_OK, "auto disable: %lx\n", hr);
        hr = IDirectManipulationViewport_SetViewportOptions(viewport, DIRECTMANIPULATION_VIEWPORT_OPTIONS_INPUT);
        ok(hr == S_OK, "input: %lx\n", hr);
        hr = IDirectManipulationViewport_SetViewportOptions(viewport, DIRECTMANIPULATION_VIEWPORT_OPTIONS_EXPLICITHITTEST);
        ok(hr == S_OK, "explicit hit test: %lx\n", hr);
        hr = IDirectManipulationViewport_SetViewportOptions(viewport, 0x20);
        ok(hr == S_OK, "undefined option: %lx\n", hr);
        hr = IDirectManipulationViewport_SetViewportOptions(viewport,
                DIRECTMANIPULATION_VIEWPORT_OPTIONS_MANUALUPDATE | DIRECTMANIPULATION_VIEWPORT_OPTIONS_DISABLEPIXELSNAPPING);
        ok(hr == S_OK, "manual update without pixel snapping again: %lx\n", hr);
        hr = IDirectManipulationViewport_Enable(viewport);
        ok(hr == S_OK, "enable: %lx\n", hr);
        if (content)
        {
            hr = IDirectManipulationViewport_ZoomToRect(viewport, 0, 0, 320, 240, FALSE);
            ok(hr == S_FALSE, "zoom: %lx\n", hr);
            hr = IDirectManipulationContent_GetContentTransform(content, matrix, 6);
            ok(hr == S_OK && matrix[0] == 2 && matrix[3] == 2, "transform: %lx/%f/%f\n", hr, matrix[0], matrix[3]);
            IDirectManipulationContent_Release(content);
        }
        hr = IDirectManipulationViewport_Abandon(viewport);
        ok(hr == S_OK, "abandon: %lx\n", hr);
        IDirectManipulationViewport_Release(viewport);
    }
    IDirectManipulationManager_Deactivate(manager, window);
    IDirectManipulationManager_Release(manager);
done:
    DestroyWindow(window);
    CoUninitialize();
}
