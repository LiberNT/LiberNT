/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests Windows.Management.Deployment.PackageManager activation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#define WIDL_using_Windows_ApplicationModel
#define WIDL_using_Windows_Management_Deployment
#include <windows.management.deployment.h>

static BOOL
IsAdministrator(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    BOOL Member = FALSE;
    PSID Admins;

    if (!AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Admins))
        return FALSE;
    if (!CheckTokenMembership(NULL, Admins, &Member))
        Member = FALSE;
    FreeSid(Admins);
    return Member;
}

static void
TestFindPackages(IPackageManager *Manager)
{
    IIterable_Package *Packages = NULL;
    IIterator_Package *Iterator = NULL;
    BOOL Admin = IsAdministrator();
    boolean HasCurrent;
    HRESULT hr;

    hr = IPackageManager_FindPackages(Manager, &Packages);
    ok(hr == (Admin ? S_OK : E_ACCESSDENIED), "FindPackages returned %#lx for %s\n", hr,
       Admin ? "an administrator" : "a caller that is not an administrator");
    if (hr != S_OK)
        return;

    ok(Packages != NULL, "FindPackages returned no list\n");
    if (!Packages)
        return;
    hr = IIterable_Package_First(Packages, &Iterator);
    ok(hr == S_OK, "First returned %#lx\n", hr);
    if (SUCCEEDED(hr) && Iterator)
    {
        hr = IIterator_Package_get_HasCurrent(Iterator, &HasCurrent);
        ok(hr == S_OK, "get_HasCurrent returned %#lx\n", hr);
        IIterator_Package_Release(Iterator);
    }
    IIterable_Package_Release(Packages);
}

START_TEST(PackageManager)
{
    IActivationFactory *Factory;
    IInspectable *Instance;
    IPackageManager *Manager;
    IPackageManager2 *Manager2;
    IAgileObject *Agile;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize failed, hr %#lx\n", hr);

    TraceActivatableClass(RuntimeClass_Windows_Management_Deployment_PackageManager);
    hr = GetFactory(RuntimeClass_Windows_Management_Deployment_PackageManager, &IID_IActivationFactory, (void **)&Factory);
    ok(hr == S_OK, "RoGetActivationFactory failed, hr %#lx\n", hr);
    if (FAILED(hr))
    {
        RoUninitialize();
        return;
    }

    Instance = NULL;
    hr = IActivationFactory_ActivateInstance(Factory, &Instance);
    ok(hr == S_OK, "ActivateInstance returned hr %#lx\n", hr);
    ok(Instance != NULL, "ActivateInstance returned no instance\n");
    if (SUCCEEDED(hr) && Instance)
    {
        hr = IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
        ok(hr == S_OK, "IPackageManager query failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            TestFindPackages(Manager);
            IPackageManager_Release(Manager);
        }

        hr = IInspectable_QueryInterface(Instance, &IID_IPackageManager2, (void **)&Manager2);
        ok(hr == S_OK, "IPackageManager2 query failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
            IPackageManager2_Release(Manager2);

        hr = IInspectable_QueryInterface(Instance, &IID_IAgileObject, (void **)&Agile);
        ok(hr == S_OK, "IAgileObject query failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
            IAgileObject_Release(Agile);

        IInspectable_Release(Instance);
    }

    IActivationFactory_Release(Factory);
    RoUninitialize();
}
