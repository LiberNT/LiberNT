  3 stdcall -private GetProxyDllInfo(ptr ptr)
400 stub @
402 stub @
403 stub @
404 stub @
405 stub @
406 stub @
407 stub @
408 stub @
409 stub @
410 stub @
411 stub @
412 stub @
413 stub @
414 stub @
415 stub @
416 stub @
417 stub @
418 stub @
420 stub @
421 stub @
422 stub @

@ stub ClearPropVariantArray
@ stub ClearVariantArray
@ stdcall -private DllCanUnloadNow()
@ stdcall -private DllGetClassObject(ptr ptr ptr)
@ stdcall -private DllRegisterServer()
@ stdcall -private DllUnregisterServer()
@ stub InitPropVariantFromBooleanVector
@ stdcall InitPropVariantFromBuffer(ptr long ptr)
@ stdcall InitPropVariantFromCLSID(ptr ptr)
@ stub InitPropVariantFromDoubleVector
@ stdcall InitPropVariantFromFileTime(ptr ptr)
@ stub InitPropVariantFromFileTimeVector
@ stdcall InitPropVariantFromGUIDAsString(ptr ptr)
@ stub InitPropVariantFromInt16Vector
@ stub InitPropVariantFromInt32Vector
@ stub InitPropVariantFromInt64Vector
@ stdcall InitPropVariantFromPropVariantVectorElem(ptr long ptr)
@ stub InitPropVariantFromResource
@ stub InitPropVariantFromStrRet
@ stdcall InitPropVariantFromStringAsVector(wstr ptr)
@ stdcall InitPropVariantFromStringVector(ptr long ptr)
@ stub InitPropVariantFromUInt16Vector
@ stub InitPropVariantFromUInt32Vector
@ stub InitPropVariantFromUInt64Vector
@ stdcall InitPropVariantVectorFromPropVariant(ptr ptr)
@ stdcall InitVariantFromBooleanArray(ptr long ptr)
@ stdcall InitVariantFromBuffer(ptr long ptr)
@ stdcall InitVariantFromDoubleArray(ptr long ptr)
@ stdcall InitVariantFromFileTime(ptr ptr)
@ stdcall InitVariantFromFileTimeArray(ptr long ptr)
@ stdcall InitVariantFromGUIDAsString(ptr ptr)
@ stdcall InitVariantFromInt16Array(ptr long ptr)
@ stdcall InitVariantFromInt32Array(ptr long ptr)
@ stdcall InitVariantFromInt64Array(ptr long ptr)
@ stdcall InitVariantFromResource(ptr long ptr)
@ stub InitVariantFromStrRet
@ stdcall InitVariantFromStringArray(ptr long ptr)
@ stdcall InitVariantFromUInt16Array(ptr long ptr)
@ stdcall InitVariantFromUInt32Array(ptr long ptr)
@ stdcall InitVariantFromUInt64Array(ptr long ptr)
@ stdcall InitVariantFromVariantArrayElem(ptr long ptr)
@ stdcall PSCoerceToCanonicalValue(ptr ptr)
@ stdcall PSCreateAdapterFromPropertyStore(ptr ptr ptr)
@ stub PSCreateDelayedMultiplexPropertyStore
@ stdcall PSCreateMemoryPropertyStore(ptr ptr)
@ stdcall PSCreateMultiplexPropertyStore(ptr long ptr ptr)
@ stdcall PSCreatePropertyChangeArray(ptr ptr ptr long ptr ptr)
@ stdcall PSCreatePropertyStoreFromObject(ptr long ptr ptr)
@ stub PSCreatePropertyStoreFromPropertySetStorage
@ stdcall PSCreateSimplePropertyChange(long ptr ptr ptr ptr)
@ stdcall PSEnumeratePropertyDescriptions(long ptr ptr)
@ stdcall PSFormatForDisplay(ptr ptr long ptr long)
@ stdcall PSFormatForDisplayAlloc(ptr ptr long ptr)
@ stdcall PSFormatPropertyValue(ptr ptr long ptr)
@ stub PSGetItemPropertyHandler
@ stub PSGetItemPropertyHandlerWithCreateObject
@ stdcall PSGetNameFromPropertyKey(ptr ptr)
@ stdcall PSGetNamedPropertyFromPropertyStorage(ptr long wstr ptr)
@ stdcall PSGetPropertyDescription(ptr ptr ptr)
@ stdcall PSGetPropertyDescriptionByName(wstr ptr ptr)
@ stdcall PSGetPropertyDescriptionListFromString(wstr ptr ptr)
@ stdcall PSGetPropertyFromPropertyStorage(ptr long ptr ptr)
@ stdcall PSGetPropertyKeyFromName(wstr ptr)
@ stdcall PSGetPropertySystem(ptr ptr)
@ stub PSGetPropertyValue
@ stdcall PSLookupPropertyHandlerCLSID(wstr ptr)
@ stdcall PSPropertyBag_WriteDWORD(ptr wstr long)
@ stdcall PSPropertyKeyFromString(wstr ptr)
@ stdcall PSRefreshPropertySchema()
@ stdcall PSRegisterPropertySchema(wstr)
@ stub PSSetPropertyValue
@ stdcall PSStringFromPropertyKey(ptr ptr long)
@ stdcall PSUnregisterPropertySchema(wstr)
@ stdcall PropVariantChangeType(ptr ptr long long)
@ stdcall PropVariantCompareEx(ptr ptr long long)
@ stdcall PropVariantGetBooleanElem(ptr long ptr)
@ stdcall PropVariantGetDoubleElem(ptr long ptr)
@ stdcall PropVariantGetElementCount(ptr)
@ stdcall PropVariantGetFileTimeElem(ptr long ptr)
@ stdcall PropVariantGetInt16Elem(ptr long ptr)
@ stdcall PropVariantGetInt32Elem(ptr long ptr)
@ stdcall PropVariantGetInt64Elem(ptr long ptr)
@ stdcall PropVariantGetStringElem(ptr long ptr)
@ stdcall PropVariantGetUInt16Elem(ptr long ptr)
@ stdcall PropVariantGetUInt32Elem(ptr long ptr)
@ stdcall PropVariantGetUInt64Elem(ptr long ptr)
@ stdcall PropVariantToBSTR(ptr ptr)
@ stdcall PropVariantToBoolean(ptr ptr)
@ stub PropVariantToBooleanVector
@ stub PropVariantToBooleanVectorAlloc
@ stdcall PropVariantToBooleanWithDefault(ptr long)
@ stdcall PropVariantToBuffer(ptr ptr long)
@ stdcall PropVariantToDouble(ptr ptr)
@ stub PropVariantToDoubleVector
@ stub PropVariantToDoubleVectorAlloc
@ stdcall PropVariantToDoubleWithDefault(ptr double)
@ stdcall PropVariantToFileTime(ptr long ptr)
@ stub PropVariantToFileTimeVector
@ stub PropVariantToFileTimeVectorAlloc
@ stdcall PropVariantToGUID(ptr ptr)
@ stdcall PropVariantToInt16(ptr ptr)
@ stub PropVariantToInt16Vector
@ stub PropVariantToInt16VectorAlloc
@ stdcall PropVariantToInt16WithDefault(ptr long)
@ stdcall PropVariantToInt32(ptr ptr)
@ stub PropVariantToInt32Vector
@ stub PropVariantToInt32VectorAlloc
@ stdcall PropVariantToInt32WithDefault(ptr long)
@ stdcall PropVariantToInt64(ptr ptr)
@ stub PropVariantToInt64Vector
@ stub PropVariantToInt64VectorAlloc
@ stdcall PropVariantToInt64WithDefault(ptr int64)
@ stub PropVariantToStrRet
@ stdcall PropVariantToString(ptr ptr long)
@ stdcall PropVariantToStringAlloc(ptr ptr)
@ stdcall PropVariantToStringVector(ptr ptr long ptr)
@ stdcall PropVariantToStringVectorAlloc(ptr ptr ptr)
@ stdcall PropVariantToStringWithDefault(ptr wstr)
@ stdcall PropVariantToUInt16(ptr ptr)
@ stub PropVariantToUInt16Vector
@ stub PropVariantToUInt16VectorAlloc
@ stdcall PropVariantToUInt16WithDefault(ptr long)
@ stdcall PropVariantToUInt32(ptr ptr)
@ stdcall PropVariantToUInt32Vector(ptr ptr long ptr)
@ stub PropVariantToUInt32VectorAlloc
@ stdcall PropVariantToUInt32WithDefault(ptr long)
@ stdcall PropVariantToUInt64(ptr ptr)
@ stub PropVariantToUInt64Vector
@ stub PropVariantToUInt64VectorAlloc
@ stdcall PropVariantToUInt64WithDefault(ptr int64)
@ stdcall PropVariantToVariant(ptr ptr)
@ stdcall StgDeserializePropVariant(ptr long ptr)
@ stdcall StgSerializePropVariant(ptr ptr ptr)
@ stdcall VariantCompare(ptr ptr)
@ stub VariantGetBooleanElem
@ stub VariantGetDoubleElem
@ stub VariantGetElementCount
@ stub VariantGetInt16Elem
@ stub VariantGetInt32Elem
@ stub VariantGetInt64Elem
@ stub VariantGetStringElem
@ stub VariantGetUInt16Elem
@ stub VariantGetUInt32Elem
@ stub VariantGetUInt64Elem
@ stdcall VariantToBoolean(ptr ptr)
@ stub VariantToBooleanArray
@ stub VariantToBooleanArrayAlloc
@ stdcall VariantToBooleanWithDefault(ptr long)
@ stdcall VariantToBuffer(ptr ptr long)
@ stub VariantToDosDateTime
@ stdcall VariantToDouble(ptr ptr)
@ stub VariantToDoubleArray
@ stub VariantToDoubleArrayAlloc
@ stdcall VariantToDoubleWithDefault(ptr double)
@ stub VariantToFileTime
@ stdcall VariantToGUID(ptr ptr)
@ stdcall VariantToInt16(ptr ptr)
@ stub VariantToInt16Array
@ stub VariantToInt16ArrayAlloc
@ stdcall VariantToInt16WithDefault(ptr long)
@ stdcall VariantToInt32(ptr ptr)
@ stub VariantToInt32Array
@ stub VariantToInt32ArrayAlloc
@ stdcall VariantToInt32WithDefault(ptr long)
@ stdcall VariantToInt64(ptr ptr)
@ stub VariantToInt64Array
@ stub VariantToInt64ArrayAlloc
@ stdcall VariantToInt64WithDefault(ptr int64)
@ stdcall VariantToPropVariant(ptr ptr)
@ stub VariantToStrRet
@ stdcall VariantToString(ptr ptr long)
@ stub VariantToStringAlloc
@ stub VariantToStringArray
@ stub VariantToStringArrayAlloc
@ stdcall VariantToStringWithDefault(ptr wstr)
@ stdcall VariantToUInt16(ptr ptr)
@ stub VariantToUInt16Array
@ stub VariantToUInt16ArrayAlloc
@ stdcall VariantToUInt16WithDefault(ptr long)
@ stdcall VariantToUInt32(ptr ptr)
@ stub VariantToUInt32Array
@ stub VariantToUInt32ArrayAlloc
@ stdcall VariantToUInt32WithDefault(ptr long)
@ stdcall VariantToUInt64(ptr ptr)
@ stub VariantToUInt64Array
@ stub VariantToUInt64ArrayAlloc
@ stdcall VariantToUInt64WithDefault(ptr int64)
