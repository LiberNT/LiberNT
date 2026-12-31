/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The globals that the engine's own scripts keep when a document mode hides them from the page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define LNTWEB_KEPT_GLOBALS(X) \
    X(Map) X(Set) X(WeakMap) X(WeakSet) X(console) X(Proxy) X(Reflect) X(Symbol) X(Promise) X(WeakRef) X(Iterator) \
    X(Intl) X(ArrayBuffer) X(DataView) X(Uint8Array) X(Uint16Array) X(String) X(Number) X(Boolean) \
    X(RegExp) X(Error) X(TypeError) X(RangeError) X(SyntaxError) X(ReferenceError) X(EvalError) X(URIError) X(JSON) \
    X(Math) X(Date) X(Function) X(parseInt) X(parseFloat) X(isNaN) X(isFinite) X(encodeURI) X(decodeURI) \
    X(encodeURIComponent) X(decodeURIComponent) X(escape) X(unescape) X(Int8Array) X(Int16Array) X(Int32Array) \
    X(Uint8ClampedArray) X(Uint32Array) X(Float32Array) X(Float64Array)

#define LNTWEB_KEPT_PARAMETER(Name) #Name ","
#define LNTWEB_KEPT_ARGUMENT(Name) "globalThis." #Name ","

/* A page may replace the functions of Object and Array: the engine's scripts keep the original ones on constructors of their own */
#define LNTWEB_OWN_CONSTRUCTOR(Name)                                                                                   \
    "(function (Real, Kept, Construct) {"                                                                              \
    " const Own = function " #Name "() { return new.target && new.target !== Own"                                      \
    " ? Construct(Real, arguments, new.target) : Real.apply(undefined, arguments); };"                                 \
    " for (const Key of Kept.getOwnPropertyNames(Real))"                                                               \
    " if (Key !== 'length' && Key !== 'name')"                                                                         \
    " Kept.defineProperty(Own, Key, Key === 'prototype' ? { value: Real.prototype }"                                   \
    " : Kept.getOwnPropertyDescriptor(Real, Key));"                                                                    \
    " return Own; })(globalThis." #Name ", globalThis.Object, Reflect.construct)"

#define LNTWEB_SCOPE_BEGIN "(function (" LNTWEB_KEPT_GLOBALS(LNTWEB_KEPT_PARAMETER) "Object,Array) {"
#define LNTWEB_SCOPE_END                                                                                               \
    "\n})(" LNTWEB_KEPT_GLOBALS(LNTWEB_KEPT_ARGUMENT) LNTWEB_OWN_CONSTRUCTOR(Object) "," LNTWEB_OWN_CONSTRUCTOR(Array) ");"
