/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests Windows.Foundation.Collections ValueSet and PropertySet
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"
#include <cguid.h>

struct map_handler
{
    IMapChangedEventHandler_HSTRING_IInspectable IMapChangedEventHandler_iface;
    LONG Calls;
    CollectionChange Change;
    WCHAR Key[32];
    IObservableMap_HSTRING_IInspectable *Sender;
};

static HRESULT WINAPI
map_handler_QueryInterface(IMapChangedEventHandler_HSTRING_IInspectable *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IAgileObject) ||
        IsEqualGUID(iid, &IID_IMapChangedEventHandler_HSTRING_IInspectable))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
map_handler_AddRef(IMapChangedEventHandler_HSTRING_IInspectable *iface)
{
    return 2;
}

static ULONG WINAPI
map_handler_Release(IMapChangedEventHandler_HSTRING_IInspectable *iface)
{
    return 1;
}

static HRESULT WINAPI
map_handler_Invoke(IMapChangedEventHandler_HSTRING_IInspectable *iface, IObservableMap_HSTRING_IInspectable *sender,
                   IMapChangedEventArgs_HSTRING *args)
{
    struct map_handler *Handler = CONTAINING_RECORD(iface, struct map_handler, IMapChangedEventHandler_iface);
    HSTRING Key = NULL;

    Handler->Calls++;
    Handler->Sender = sender;
    Handler->Change = 0xdead;
    Handler->Key[0] = 0;
    IMapChangedEventArgs_HSTRING_get_CollectionChanged(args, &Handler->Change);
    if (SUCCEEDED(IMapChangedEventArgs_HSTRING_get_Key(args, &Key)))
    {
        wcsncpy(Handler->Key, WindowsGetStringRawBuffer(Key, NULL), ARRAYSIZE(Handler->Key) - 1);
        WindowsDeleteString(Key);
    }
    return S_OK;
}

static IMapChangedEventHandler_HSTRING_IInspectableVtbl map_handler_vtbl =
{
    map_handler_QueryInterface,
    map_handler_AddRef,
    map_handler_Release,
    map_handler_Invoke,
};

static IInspectable *
CreateString(
    _In_ IPropertyValueStatics *Statics,
    _In_ const WCHAR *Text)
{
    IInspectable *Value = NULL;
    HSTRING String = CreateHString(Text);

    IPropertyValueStatics_CreateString(Statics, String, &Value);
    WindowsDeleteString(String);
    return Value;
}

enum { StreamConsumed, StreamUnused };

static DWORD WINAPI
ReadBoxedDouble(void *Parameter)
{
    IStream *Stream = Parameter;
    IPropertyValue *Property = NULL;
    DOUBLE Value = 0.0;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_SINGLETHREADED);
    ok(SUCCEEDED(hr), "STA initialization returned %#lx\n", hr);
    if (FAILED(hr))
        return StreamUnused;
    hr = CoGetInterfaceAndReleaseStream(Stream, &IID_IPropertyValue, (void **)&Property);
    ok(hr == S_OK && Property, "Unmarshaling returned %#lx, %p\n", hr, Property);
    if (SUCCEEDED(hr) && Property)
    {
        hr = IPropertyValue_GetDouble(Property, &Value);
        ok(hr == S_OK && Value == 0.8, "GetDouble returned %#lx, %.17g\n", hr, Value);
        IPropertyValue_Release(Property);
    }
    RoUninitialize();
    return StreamConsumed;
}

static void
CheckPropertyMarshaler(HRESULT Result, IInspectable *Object, BOOL Transfer)
{
    IUnknown *Agile = NULL, *Outer = NULL, *Identity = NULL;
    IMarshal *Marshal = NULL;
    IStream *Stream = NULL;
    CLSID ClassId = {0};
    HANDLE Thread;
    HRESULT hr;

    ok(Result == S_OK && Object, "Creating the box returned %#lx, %p\n", Result, Object);
    if (FAILED(Result) || !Object)
        return;
    hr = IInspectable_QueryInterface(Object, &IID_IAgileObject, (void **)&Agile);
    ok(hr == S_OK && Agile, "IAgileObject returned %#lx, %p\n", hr, Agile);
    if (Agile)
        IUnknown_Release(Agile);
    hr = IInspectable_QueryInterface(Object, &IID_IMarshal, (void **)&Marshal);
    ok(hr == S_OK && Marshal, "IMarshal returned %#lx, %p\n", hr, Marshal);
    if (Marshal)
    {
        hr = IInspectable_QueryInterface(Object, &IID_IUnknown, (void **)&Outer);
        ok(hr == S_OK && Outer, "IUnknown returned %#lx, %p\n", hr, Outer);
        hr = IMarshal_QueryInterface(Marshal, &IID_IUnknown, (void **)&Identity);
        ok(hr == S_OK && Identity == Outer, "IMarshal returned %#lx, identity %p, expected %p\n", hr, Identity, Outer);
        if (Identity)
            IUnknown_Release(Identity);
        if (Outer)
            IUnknown_Release(Outer);
        hr = IMarshal_GetUnmarshalClass(Marshal, &IID_IInspectable, Object, MSHCTX_INPROC, NULL, MSHLFLAGS_NORMAL, &ClassId);
        ok(hr == S_OK && IsEqualGUID(&ClassId, &CLSID_InProcFreeMarshaler), "In-process class %s, hr %#lx\n", wine_dbgstr_guid(&ClassId), hr);
        IMarshal_Release(Marshal);
        if (Transfer)
        {
            hr = CoMarshalInterThreadInterfaceInStream(&IID_IPropertyValue, (IUnknown *)Object, &Stream);
            ok(hr == S_OK && Stream, "Marshaling returned %#lx, %p\n", hr, Stream);
        }
    }
    IInspectable_Release(Object);
    if (!Stream)
        return;

    Thread = CreateThread(NULL, 0, ReadBoxedDouble, Stream, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (Thread)
    {
        DWORD ExitCode;
        DWORD Wait = WaitForSingleObject(Thread, INFINITE);
        BOOL Done = Wait == WAIT_OBJECT_0 && GetExitCodeThread(Thread, &ExitCode);

        ok(Done, "STA exit status unavailable, wait %lu, error %lu\n", Wait, GetLastError());
        CloseHandle(Thread);
        if (!Done || ExitCode != StreamUnused)
            return;
    }

    /* Only the originating apartment can discard an unconsumed packet. */
    hr = CoReleaseMarshalData(Stream);
    ok_hr(hr, S_OK);
    IStream_Release(Stream);
}

START_TEST(PropertyValueMarshal)
{
    IPropertyValueStatics *Statics;
    IInspectable *Object = NULL;
    DOUBLE Value = 0.8;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = GetFactory(RuntimeClass_Windows_Foundation_PropertyValue, &IID_IPropertyValueStatics, (void **)&Statics);
    ok(hr == S_OK, "PropertyValue statics returned hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IPropertyValueStatics_CreateDouble(Statics, Value, &Object);
        CheckPropertyMarshaler(hr, Object, TRUE);
        Object = NULL;
        hr = IPropertyValueStatics_CreateDoubleArray(Statics, 1, &Value, &Object);
        CheckPropertyMarshaler(hr, Object, FALSE);
        IPropertyValueStatics_Release(Statics);
    }
    RoUninitialize();
}

static HRESULT
Insert(
    _In_ IMap_HSTRING_IInspectable *Map,
    _In_opt_ const WCHAR *KeyText,
    _In_opt_ IInspectable *Value,
    _Out_ boolean *Replaced)
{
    HSTRING Key = KeyText ? CreateHString(KeyText) : NULL;
    HRESULT hr;

    *Replaced = 0xcc;
    hr = IMap_HSTRING_IInspectable_Insert(Map, Key, Value, Replaced);
    WindowsDeleteString(Key);
    return hr;
}

static void
CheckClassName(
    _In_ IInspectable *Object,
    _In_ const WCHAR *Expected)
{
    HSTRING Name = NULL;
    HRESULT hr = IInspectable_GetRuntimeClassName(Object, &Name);

    ok(hr == S_OK, "GetRuntimeClassName returned hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(!wcscmp(WindowsGetStringRawBuffer(Name, NULL), Expected), "class name %ls, expected %ls\n",
           WindowsGetStringRawBuffer(Name, NULL), Expected);
        WindowsDeleteString(Name);
    }
}

static IInspectable *
Activate(
    _In_ const WCHAR *ClassName)
{
    HSTRING Class = CreateHString(ClassName);
    IInspectable *Instance = NULL;
    HRESULT hr = RoActivateInstance(Class, &Instance);

    WindowsDeleteString(Class);
    ok(hr == S_OK, "%ls activation returned hr %#lx\n", ClassName, hr);
    return Instance;
}

static void
CheckKeys(
    _In_ IMap_HSTRING_IInspectable *Map,
    _In_ const WCHAR *const *Expected,
    _In_ UINT32 ExpectedCount)
{
    IIterable_IKeyValuePair_HSTRING_IInspectable *Iterable;
    IIterator_IKeyValuePair_HSTRING_IInspectable *Iterator;
    IKeyValuePair_HSTRING_IInspectable *Pair;
    boolean HasCurrent = FALSE;
    UINT32 Count = 0, Found = 0, i;
    HSTRING Key;

    if (FAILED(IMap_HSTRING_IInspectable_QueryInterface(Map, &IID_IIterable_IKeyValuePair_HSTRING_IInspectable,
                                                        (void **)&Iterable)))
    {
        ok(FALSE, "IIterable query failed\n");
        return;
    }
    if (SUCCEEDED(IIterable_IKeyValuePair_HSTRING_IInspectable_First(Iterable, &Iterator)))
    {
        IIterator_IKeyValuePair_HSTRING_IInspectable_get_HasCurrent(Iterator, &HasCurrent);
        while (HasCurrent)
        {
            Count++;
            if (SUCCEEDED(IIterator_IKeyValuePair_HSTRING_IInspectable_get_Current(Iterator, &Pair)))
            {
                if (SUCCEEDED(IKeyValuePair_HSTRING_IInspectable_get_Key(Pair, &Key)))
                {
                    for (i = 0; i < ExpectedCount; i++)
                    {
                        if (!wcscmp(WindowsGetStringRawBuffer(Key, NULL), Expected[i]))
                            Found++;
                    }
                    WindowsDeleteString(Key);
                }
                IKeyValuePair_HSTRING_IInspectable_Release(Pair);
            }
            IIterator_IKeyValuePair_HSTRING_IInspectable_MoveNext(Iterator, &HasCurrent);
        }
        IIterator_IKeyValuePair_HSTRING_IInspectable_Release(Iterator);
    }
    IIterable_IKeyValuePair_HSTRING_IInspectable_Release(Iterable);
    ok(Count == ExpectedCount && Found == ExpectedCount, "iterated %u keys, %u expected ones\n", Count, Found);
}

static IPropertyValue *
GetBoxedValue(HRESULT Result, IInspectable *Object)
{
    IPropertyValue *Property = NULL;
    HRESULT hr;

    ok(Result == S_OK && Object, "Creating the box returned %#lx, %p\n", Result, Object);
    if (SUCCEEDED(Result) && Object)
    {
        hr = IInspectable_QueryInterface(Object, &IID_IPropertyValue, (void **)&Property);
        ok(hr == S_OK && Property, "Querying IPropertyValue returned %#lx, %p\n", hr, Property);
        IInspectable_Release(Object);
    }
    return Property;
}

static void
CheckDoubleArray(IPropertyValueStatics *Statics, UINT32 Count)
{
    DOUBLE Input[] = { 0.8, -1.5 };
    DOUBLE *First = NULL, *Second = NULL;
    UINT32 Length = 42, SecondLength = 42;
    IInspectable *Object = NULL;
    IPropertyValue *Property;
    HRESULT hr;

    hr = IPropertyValueStatics_CreateDoubleArray(Statics, Count, Count ? Input : NULL, &Object);
    Property = GetBoxedValue(hr, Object);
    if (!Property)
        return;
    hr = IPropertyValue_GetDoubleArray(Property, &Length, &First);
    ok(hr == S_OK && Length == Count && First, "First read returned %#lx, %u, %p\n", hr, Length, First);
    if (First && Length == 2)
    {
        ok(First[0] == 0.8 && First[1] == -1.5, "Wrong initial values\n");
        First[0] = 3.25;
    }
    hr = IPropertyValue_GetDoubleArray(Property, &SecondLength, &Second);
    ok(hr == S_OK && SecondLength == Count && Second, "Second read returned %#lx, %u, %p\n", hr, SecondLength, Second);
    ok(First != Second, "Both reads returned %p\n", First);
    if (Second && SecondLength == 2)
        ok(Second[0] == 0.8 && Second[1] == -1.5, "First read modified the stored values\n");
    IPropertyValue_Release(Property);
    if (First && Second && First != Second)
    {
        CoTaskMemFree(First);
        if (SecondLength == 2)
            ok(Second[0] == 0.8 && Second[1] == -1.5, "Second result did not survive release\n");
        CoTaskMemFree(Second);
    }
}

static void
CheckArrayTypeMismatch(IPropertyValueStatics *Statics)
{
    IInspectable *Object = NULL;
    IPropertyValue *Property;
    DOUBLE Number = 0.8, *Numbers = &Number;
    HSTRING String = NULL, *Strings = &String;
    UINT32 Length = 42;
    HRESULT hr;

    hr = IPropertyValueStatics_CreateDouble(Statics, Number, &Object);
    Property = GetBoxedValue(hr, Object);
    if (!Property)
        return;

    hr = IPropertyValue_GetDoubleArray(Property, &Length, &Numbers);
    ok_hr(hr, TYPE_E_TYPEMISMATCH);
    ok(Length == 0, "GetDoubleArray returned length %u\n", Length);
    ok(Numbers == NULL, "GetDoubleArray returned %p\n", Numbers);

    Length = 42;
    hr = IPropertyValue_GetStringArray(Property, &Length, &Strings);
    ok_hr(hr, TYPE_E_TYPEMISMATCH);
    ok(Length == 0, "GetStringArray returned length %u\n", Length);
    ok(Strings == NULL, "GetStringArray returned %p\n", Strings);
    IPropertyValue_Release(Property);
}

START_TEST(PropertyValueArray)
{
    IPropertyValueStatics *Statics;
    IInspectable *Object = NULL;
    IPropertyValue *Property;
    HSTRING Input[2], *First = NULL, *Second = NULL;
    UINT32 Length = 0, SecondLength = 0;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = GetFactory(RuntimeClass_Windows_Foundation_PropertyValue, &IID_IPropertyValueStatics, (void **)&Statics);
    ok(hr == S_OK, "PropertyValue statics returned hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckArrayTypeMismatch(Statics);
        CheckDoubleArray(Statics, 2);
        CheckDoubleArray(Statics, 0);
        Input[0] = CreateHString(L"Test");
        Input[1] = NULL;
        hr = IPropertyValueStatics_CreateStringArray(Statics, 2, Input, &Object);
        WindowsDeleteString(Input[0]);
        Property = GetBoxedValue(hr, Object);
        if (Property)
        {
            hr = IPropertyValue_GetStringArray(Property, &Length, &First);
            ok(hr == S_OK && Length == 2 && First, "First read returned %#lx, %u, %p\n", hr, Length, First);
            hr = IPropertyValue_GetStringArray(Property, &SecondLength, &Second);
            ok(hr == S_OK && SecondLength == 2 && Second, "Second read returned %#lx, %u, %p\n", hr, SecondLength, Second);
            ok(First != Second, "Both string reads returned %p\n", First);
            if (First && Length == 2)
            {
                WindowsDeleteString(First[0]);
                WindowsDeleteString(First[1]);
            }
            if (First != Second)
            {
                CoTaskMemFree(First);
                IPropertyValue_Release(Property);
                if (Second && SecondLength == 2)
                {
                    ok_hstring(Second[0], L"Test");
                    ok_hstring(Second[1], L"");
                }
                CoTaskMemFree(Second);
            }
            else
            {
                if (Second && SecondLength == 2)
                {
                    WindowsDeleteString(Second[0]);
                    WindowsDeleteString(Second[1]);
                }
                IPropertyValue_Release(Property);
            }
        }
        IPropertyValueStatics_Release(Statics);
    }
    RoUninitialize();
}

static void
TestMap(
    _In_ const WCHAR *ClassName,
    _In_ IPropertyValueStatics *Statics)
{
    struct map_handler Handler = { { &map_handler_vtbl } };
    IObservableMap_HSTRING_IInspectable *Observable = NULL;
    IMap_HSTRING_IInspectable *Map = NULL;
    IInspectable *Instance, *Value, *Other, *Found;
    IPropertySet *PropertySet;
    EventRegistrationToken Token;
    IPropertyValue *Property;
    boolean Replaced;
    HSTRING Key, Text;
    UINT32 Size;
    HRESULT hr;

    TraceActivatableClass(ClassName);
    if (!(Instance = Activate(ClassName)))
        return;
    CheckClassName(Instance, ClassName);
    hr = IInspectable_QueryInterface(Instance, &IID_IPropertySet, (void **)&PropertySet);
    ok(hr == S_OK, "%ls: IPropertySet query returned hr %#lx\n", ClassName, hr);
    if (SUCCEEDED(hr))
        IPropertySet_Release(PropertySet);
    hr = IInspectable_QueryInterface(Instance, &IID_IObservableMap_HSTRING_IInspectable, (void **)&Observable);
    ok(hr == S_OK, "%ls: IObservableMap query returned hr %#lx\n", ClassName, hr);
    hr = IInspectable_QueryInterface(Instance, &IID_IMap_HSTRING_IInspectable, (void **)&Map);
    ok(hr == S_OK, "%ls: IMap query returned hr %#lx\n", ClassName, hr);
    if (!Map || !Observable)
        goto done;

    hr = IObservableMap_HSTRING_IInspectable_add_MapChanged(Observable, &Handler.IMapChangedEventHandler_iface, &Token);
    ok(hr == S_OK, "%ls: add_MapChanged returned hr %#lx\n", ClassName, hr);

    Value = CreateString(Statics, L"one");
    hr = Insert(Map, L"b", Value, &Replaced);
    ok(hr == S_OK && Replaced == FALSE, "%ls: Insert(b) returned hr %#lx replaced %u\n", ClassName, hr, Replaced);
    ok(Handler.Calls == 1 && Handler.Change == CollectionChange_ItemInserted && !wcscmp(Handler.Key, L"b"),
       "%ls: insert raised %ld calls, change %u, key %ls\n", ClassName, Handler.Calls, Handler.Change, Handler.Key);
    ok(Handler.Sender == Observable, "%ls: sender %p, expected %p\n", ClassName, Handler.Sender, Observable);
    hr = Insert(Map, L"b", Value, &Replaced);
    ok(hr == S_OK && Replaced == TRUE, "%ls: second Insert(b) returned hr %#lx replaced %u\n", ClassName, hr, Replaced);
    ok(Handler.Calls == 2 && Handler.Change == CollectionChange_ItemChanged && !wcscmp(Handler.Key, L"b"),
       "%ls: replace raised %ld calls, change %u, key %ls\n", ClassName, Handler.Calls, Handler.Change, Handler.Key);
    hr = Insert(Map, L"a", Value, &Replaced);
    ok(hr == S_OK && Replaced == FALSE, "%ls: Insert(a) returned hr %#lx replaced %u\n", ClassName, hr, Replaced);
    hr = Insert(Map, L"C", Value, &Replaced);
    ok(hr == S_OK && Replaced == FALSE, "%ls: Insert(C) returned hr %#lx replaced %u\n", ClassName, hr, Replaced);
    hr = Insert(Map, L"B", Value, &Replaced);
    ok(hr == S_OK && Replaced == FALSE, "%ls: Insert(B) returned hr %#lx replaced %u\n", ClassName, hr, Replaced);
    {
        static const WCHAR *const Keys[] = { L"B", L"C", L"a", L"b" };

        CheckKeys(Map, Keys, ARRAYSIZE(Keys));
    }

    Key = CreateHString(L"b");
    Found = NULL;
    hr = IMap_HSTRING_IInspectable_Lookup(Map, Key, &Found);
    ok(hr == S_OK && Found == Value, "%ls: Lookup(b) returned hr %#lx value %p, expected %p\n", ClassName, hr, Found,
       Value);
    if (Found && SUCCEEDED(IInspectable_QueryInterface(Found, &IID_IPropertyValue, (void **)&Property)))
    {
        Text = NULL;
        ok(IPropertyValue_GetString(Property, &Text) == S_OK && !wcscmp(WindowsGetStringRawBuffer(Text, NULL), L"one"),
           "%ls: value string %ls\n", ClassName, WindowsGetStringRawBuffer(Text, NULL));
        WindowsDeleteString(Text);
        IPropertyValue_Release(Property);
    }
    if (Found)
        IInspectable_Release(Found);
    hr = IMap_HSTRING_IInspectable_Remove(Map, Key);
    ok(hr == S_OK, "%ls: Remove(b) returned hr %#lx\n", ClassName, hr);
    ok(Handler.Change == CollectionChange_ItemRemoved && !wcscmp(Handler.Key, L"b"),
       "%ls: remove raised change %u, key %ls\n", ClassName, Handler.Change, Handler.Key);
    Found = (IInspectable *)(ULONG_PTR)0xdeadbeef;
    hr = IMap_HSTRING_IInspectable_Lookup(Map, Key, &Found);
    ok(hr == E_BOUNDS && Found == NULL, "%ls: Lookup(removed) returned hr %#lx value %p\n", ClassName, hr, Found);
    hr = IMap_HSTRING_IInspectable_Remove(Map, Key);
    ok(hr == E_BOUNDS, "%ls: Remove(missing) returned hr %#lx\n", ClassName, hr);
    WindowsDeleteString(Key);

    hr = Insert(Map, L"null", NULL, &Replaced);
    ok(hr == S_OK && Replaced == FALSE, "%ls: Insert(NULL value) returned hr %#lx replaced %u\n", ClassName, hr,
       Replaced);
    hr = Insert(Map, NULL, Value, &Replaced);
    ok(hr == S_OK, "%ls: Insert(empty key) returned hr %#lx\n", ClassName, hr);

    Other = Activate(RuntimeClass_Windows_Foundation_Collections_PropertySet);
    if (Other)
    {
        hr = Insert(Map, L"object", Other, &Replaced);
        ok(hr == S_OK && Replaced == FALSE, "%ls: Insert(PropertySet) returned hr %#lx replaced %u\n", ClassName, hr,
           Replaced);
        IInspectable_Release(Other);
    }
    Other = Activate(RuntimeClass_Windows_Foundation_Collections_ValueSet);
    if (Other)
    {
        hr = Insert(Map, L"nested", Other, &Replaced);
        ok(hr == S_OK && Replaced == FALSE, "%ls: Insert(ValueSet) returned hr %#lx replaced %u\n", ClassName, hr,
           Replaced);
        IInspectable_Release(Other);
    }

    Size = 0;
    IMap_HSTRING_IInspectable_get_Size(Map, &Size);
    ok(Size == 7, "%ls: size %u\n", ClassName, Size);
    hr = IMap_HSTRING_IInspectable_Clear(Map);
    ok(hr == S_OK, "%ls: Clear returned hr %#lx\n", ClassName, hr);
    ok(Handler.Change == CollectionChange_Reset && !Handler.Key[0], "%ls: clear raised change %u, key %ls\n",
       ClassName, Handler.Change, Handler.Key);
    Size = 0xdead;
    IMap_HSTRING_IInspectable_get_Size(Map, &Size);
    ok(Size == 0, "%ls: size after Clear %u\n", ClassName, Size);

    hr = IObservableMap_HSTRING_IInspectable_remove_MapChanged(Observable, Token);
    ok(hr == S_OK, "%ls: remove_MapChanged returned hr %#lx\n", ClassName, hr);
    Handler.Calls = 0;
    hr = Insert(Map, L"after", Value, &Replaced);
    ok(hr == S_OK && Handler.Calls == 0, "%ls: Insert after remove_MapChanged returned hr %#lx, %ld calls\n",
       ClassName, hr, Handler.Calls);
    hr = IObservableMap_HSTRING_IInspectable_add_MapChanged(Observable, NULL, &Token);
    ok(hr == E_INVALIDARG, "%ls: add_MapChanged(NULL) returned hr %#lx\n", ClassName, hr);
    if (Value)
        IInspectable_Release(Value);

done:
    if (Map)
        IMap_HSTRING_IInspectable_Release(Map);
    if (Observable)
        IObservableMap_HSTRING_IInspectable_Release(Observable);
    IInspectable_Release(Instance);
}

static void
CheckPropertyDouble(HRESULT Result, IInspectable *Object, PropertyType Type, HRESULT Expected, DOUBLE Number)
{
    IPropertyValue *Property = NULL;
    PropertyType Actual = PropertyType_Empty;
    DOUBLE Value = -1.0;
    HRESULT hr;

    ok(Result == S_OK && Object, "Creating type %d returned %#lx, %p\n", Type, Result, Object);
    if (FAILED(Result) || !Object)
        return;
    hr = IInspectable_QueryInterface(Object, &IID_IPropertyValue, (void **)&Property);
    IInspectable_Release(Object);
    ok(hr == S_OK && Property, "Type %d returned %#lx, %p for IPropertyValue\n", Type, hr, Property);
    if (FAILED(hr) || !Property)
        return;
    hr = IPropertyValue_GetDouble(Property, &Value);
    ok(hr == Expected, "Type %d returned %#lx, expected %#lx\n", Type, hr, Expected);
    ok(Value == Number, "Type %d gave %.17g, expected %.17g\n", Type, Value, Number);
    hr = IPropertyValue_get_Type(Property, &Actual);
    ok(hr == S_OK && Actual == Type, "After GetDouble type %d became %d, hr %#lx\n", Type, Actual, hr);
    IPropertyValue_Release(Property);
}

START_TEST(PropertyValueDouble)
{
    IPropertyValueStatics *Statics;
    IInspectable *Object;
    DOUBLE Element = 0.8;
    HSTRING Text;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = GetFactory(RuntimeClass_Windows_Foundation_PropertyValue, &IID_IPropertyValueStatics, (void **)&Statics);
    ok(hr == S_OK, "PropertyValue statics returned hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
#define CHECK_DOUBLE(Method, Input, Status, Expected) do {                         \
            Object = NULL;                                                        \
            hr = IPropertyValueStatics_Create##Method(Statics, Input, &Object);    \
            CheckPropertyDouble(hr, Object, PropertyType_##Method, Status, Expected); \
        } while (0)
        CHECK_DOUBLE(UInt8, 255, S_OK, 255.0);
        CHECK_DOUBLE(Int16, -32768, S_OK, -32768.0);
        CHECK_DOUBLE(UInt16, 65535, S_OK, 65535.0);
        CHECK_DOUBLE(Int32, -1234567, S_OK, -1234567.0);
        CHECK_DOUBLE(UInt32, 0xffffffffu, S_OK, 4294967295.0);
        CHECK_DOUBLE(Int64, -9007199254740992LL, S_OK, -9007199254740992.0);
        CHECK_DOUBLE(Int64, -9007199254740993LL, DISP_E_OVERFLOW, 0.0);
        CHECK_DOUBLE(Int64, -9007199254740994LL, S_OK, -9007199254740994.0);
        CHECK_DOUBLE(Int64, (-9223372036854775807LL - 1), S_OK, -9223372036854775808.0);
        CHECK_DOUBLE(Int64, 9223372036854775807LL, DISP_E_OVERFLOW, 0.0);
        CHECK_DOUBLE(UInt64, 9007199254740993ULL, DISP_E_OVERFLOW, 0.0);
        CHECK_DOUBLE(UInt64, 0xfffffffffffff800ULL, S_OK, 18446744073709549568.0);
        CHECK_DOUBLE(UInt64, 0xffffffffffffffffULL, DISP_E_OVERFLOW, 0.0);
        CHECK_DOUBLE(Single, -1.25f, S_OK, -1.25);
        CHECK_DOUBLE(Double, Element, S_OK, Element);
        CHECK_DOUBLE(Char16, L'8', TYPE_E_TYPEMISMATCH, 0.0);
        CHECK_DOUBLE(Boolean, TRUE, TYPE_E_TYPEMISMATCH, 0.0);
        hr = WindowsCreateString(L"0.8", 3, &Text);
        ok(hr == S_OK, "WindowsCreateString returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            CHECK_DOUBLE(String, Text, TYPE_E_TYPEMISMATCH, 0.0);
            WindowsDeleteString(Text);
        }
#undef CHECK_DOUBLE
        Object = NULL;
        hr = IPropertyValueStatics_CreateDoubleArray(Statics, 1, &Element, &Object);
        CheckPropertyDouble(hr, Object, PropertyType_DoubleArray, TYPE_E_TYPEMISMATCH, 0.0);
        IPropertyValueStatics_Release(Statics);
    }
    RoUninitialize();
}

START_TEST(ValueSet)
{
    IPropertyValueStatics *Statics;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize failed, hr %#lx\n", hr);
    hr = GetFactory(RuntimeClass_Windows_Foundation_PropertyValue, &IID_IPropertyValueStatics, (void **)&Statics);
    ok(hr == S_OK, "PropertyValue statics returned hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestMap(RuntimeClass_Windows_Foundation_Collections_ValueSet, Statics);
        TestMap(RuntimeClass_Windows_Foundation_Collections_PropertySet, Statics);
        IPropertyValueStatics_Release(Statics);
    }
    RoUninitialize();
}

static void
CheckBoxedName(HRESULT Result, IInspectable *Object, PCWSTR Expected)
{
    ok(Result == S_OK && Object, "Creating %ls returned %#lx, %p\n", Expected, Result, Object);
    if (SUCCEEDED(Result) && Object)
    {
        CheckClassName(Object, Expected);
        IInspectable_Release(Object);
    }
}

START_TEST(PropertyValueName)
{
    IPropertyValueStatics *Statics;
    IInspectable *Object;
    HSTRING Text;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = GetFactory(RuntimeClass_Windows_Foundation_PropertyValue, &IID_IPropertyValueStatics, (void **)&Statics);
    ok(hr == S_OK, "PropertyValue statics returned hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
#define CHECK_BOX(Method, Type, Name) do {                                             \
            Type Value = {0};                                                          \
            Object = NULL;                                                             \
            hr = IPropertyValueStatics_Create##Method(Statics, Value, &Object);         \
            CheckBoxedName(hr, Object, L"Windows.Foundation.IReference`1<" Name L">");  \
            Object = NULL;                                                             \
            hr = IPropertyValueStatics_Create##Method##Array(Statics, 1, &Value, &Object); \
            CheckBoxedName(hr, Object, L"Windows.Foundation.IReferenceArray`1<" Name L">"); \
        } while (0)
        CHECK_BOX(UInt8, BYTE, L"UInt8");
        CHECK_BOX(Int16, INT16, L"Int16");
        CHECK_BOX(UInt16, UINT16, L"UInt16");
        CHECK_BOX(Int32, INT32, L"Int32");
        CHECK_BOX(UInt32, UINT32, L"UInt32");
        CHECK_BOX(Int64, INT64, L"Int64");
        CHECK_BOX(UInt64, UINT64, L"UInt64");
        CHECK_BOX(Single, FLOAT, L"Single");
        CHECK_BOX(Double, DOUBLE, L"Double");
        CHECK_BOX(Char16, WCHAR, L"Char16");
        CHECK_BOX(Boolean, boolean, L"Boolean");
        CHECK_BOX(Guid, GUID, L"Guid");
        CHECK_BOX(DateTime, DateTime, L"Windows.Foundation.DateTime");
        CHECK_BOX(TimeSpan, TimeSpan, L"Windows.Foundation.TimeSpan");
        CHECK_BOX(Point, Point, L"Windows.Foundation.Point");
        CHECK_BOX(Size, Size, L"Windows.Foundation.Size");
        CHECK_BOX(Rect, Rect, L"Windows.Foundation.Rect");
#undef CHECK_BOX

        Text = CreateHString(L"text");
        Object = NULL;
        hr = IPropertyValueStatics_CreateString(Statics, Text, &Object);
        CheckBoxedName(hr, Object, L"Windows.Foundation.IReference`1<String>");
        Object = NULL;
        hr = IPropertyValueStatics_CreateStringArray(Statics, 1, &Text, &Object);
        WindowsDeleteString(Text);
        CheckBoxedName(hr, Object, L"Windows.Foundation.IReferenceArray`1<String>");
        IPropertyValueStatics_Release(Statics);
    }
    RoUninitialize();
}
