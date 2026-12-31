/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Browser globals on top of linkedom, bridged to the native view through __lnt
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2016 Jacek Caban for CodeWeavers (the IE_*_MEMBERS tables, after Wine's documentmode.js, LGPL-2.1-or-later)
 */

(function () {
    "use strict";
    let URL, URLSearchParams, elementMatches;
    const N = globalThis.__lnt;
    const g = globalThis;
    const ieLayoutSource = g.__lntIeLayout || {};
    delete g.__lntIeLayout;
    let windowEvents = null, windowAttach = null, windowDetach = null;
    const windowTargets = new WeakSet();
    const evt = target => target === g && windowEvents ? windowEvents : target;
    const hasInstanceKey = Symbol.hasInstance, toPrimitiveKey = Symbol.toPrimitive;
    /* the page has no JSON below document mode 8; the set-up keeps its own */
    const JSON = g.JSON;
    const functionCall = Function.prototype.call, functionApply = Function.prototype.apply, nativeSplit = g.String.prototype.split;
    const languageGlobals = new Set(Object.getOwnPropertyNames(globalThis));
    const ownNames = Object.getOwnPropertyNames, getOwnDesc = Object.getOwnPropertyDescriptor, getProto = Object.getPrototypeOf;
    const defineProp = Object.defineProperty, setProto = Object.setPrototypeOf, reflectConstruct = Reflect.construct;
    const objectTag = g.Object.prototype.toString;
    g.__lntClassName = o => objectTag.call(o).slice(8, -1);
    const storageStrings = new WeakMap();
    const storageString = (event, name) => storageStrings.has(event) ? storageStrings.get(event)[name] : event[name];
    /* The mode of the window's document is cached: the language wrappers ask for it on every call */
    let scriptLegacyFlag = null;
    const methodViewSet = new WeakSet();
    /* The replacement of a language function stays a function below mode 9, where page methods are host objects */
    const nativeSources = new WeakMap();
    /* Tells a method that hostMethod handed out from a value that is no function */
    const engineClasses = new Map();
    const engineClass = name => engineClasses.get(name) ?? g[name];
    const ownClass = name => engineClasses.get(name) ?? (Object.prototype.hasOwnProperty.call(g, name) ? g[name] : null);
    const pageFunction = v => typeof v === "function" || (typeof v === "object" && v !== null && methodViewSet.has(v));

    const console = {};
    /* the console of IE has no table, countReset or timeLog: Wine's es5 console reads that calling them raises */
    for (const name of ["log", "info", "warn", "error", "debug", "trace", "dir", "dirxml", "group", "groupCollapsed",
                        "groupEnd", "time", "timeEnd", "count", "assert", "clear"])
        console[name] = () => {};
    g.console = console;

    const refs = new Map();
    const refIds = new WeakMap();
    let nextRef = (Number(N.refBase) || 0) + 1;
    g.__lntRef = object => {
        if (!refIds.has(object)) { refIds.set(object, nextRef); refs.set(nextRef++, object); }
        return refIds.get(object);
    };
    g.__lntDeref = id => refs.get(id);
    {
        const start = Date.now(), timing = {};
        for (const name of ["navigationStart", "unloadEventStart", "unloadEventEnd", "redirectStart", "redirectEnd", "fetchStart",
                            "domainLookupStart", "domainLookupEnd", "connectStart", "connectEnd", "requestStart", "responseStart",
                            "responseEnd", "domLoading", "domInteractive", "domContentLoadedEventStart", "domContentLoadedEventEnd",
                            "domComplete", "loadEventStart", "loadEventEnd", "msFirstPaint"])
            timing[name] = 0;
        Object.defineProperty(g, "performance", { configurable: true, enumerable: true, writable: true,
            value: { now: () => Date.now() - start, timing, mark() {}, measure() {}, getEntriesByName: () => [],
                     navigation: { type: 0, redirectCount: 0, toString: () => "[object PerformanceNavigation]" },
                     toString: () => "[object Performance]" } });
    }
    g.__lntCall = (id, args) => {
        const fn = refs.get(id);
        return typeof fn === "function" ? fn.apply(g, args) : undefined;
    };

    const OP = { call: 0, get: 1, put: 2, describe: 3, enumerate: 4, next: 5, release: 6, object: 7, callThis: 8, xmlDocument: 9, windowClosing: 10, sink: 11, callEx: 12,
                 plugin: 13, pluginEvents: 14, pluginActivate: 15, pluginAmbient: 16, pluginObject: 17, foreignScript: 18, foreignGlobal: 19, storageEvent: 20, parentWindow: 21, className: 22 };
    let foreignUsed = false, pageScripts = 0;
    const runForeign = (...args) => {
        foreignUsed = true;
        return N.external(OP.foreignScript, ...args);
    };
    /* FIXME: foreign globals are visible to JS only while a script element runs, not to timers or event handlers */
    const foreignHas = name => foreignUsed && pageScripts > 0 && typeof name === "string" && !name.startsWith("__lnt") && N.external(OP.foreignGlobal, 0, name) === true;
    const foreignValue = name => new Proxy(function () {}, {
        apply: (target, self, args) => N.external(OP.foreignGlobal, 3, name, ...args.map(plain)),
        get: (target, key) => {
            const v = N.external(OP.foreignGlobal, 1, name);
            if (key === Symbol.toPrimitive)
                return () => v !== null && typeof v === "object" ? String(v) : v;
            if (v === null || v === undefined)
                return undefined;
            const member = Object(v)[key];
            return typeof member === "function" ? member.bind(v) : member;
        },
    });
    const replacedMembers = new Set();
    const hostProxies = new Map();
    const hostIds = new WeakMap();
    const deferredValues = new WeakMap();
    const plain = value => deferredValues.has(value) ? deferredValues.get(value)() : value;
    const invoke = (op, handle, name, args, discarded) => N.external(discarded ? op | 0x100 : op, handle, name, ...args.map(plain));
    const deferred = (handle, name, done = false, value = undefined) => {
        const read = () => {
            if (!done) { value = N.external(OP.get, handle, name); done = true; }
            return value;
        };
        const proxy = new Proxy(function () {}, {
            apply: (target, self, args) => invoke(OP.call, handle, name, args, N.discarded()),
            get: (target, key) => {
                if (typeof key === "string" && key.startsWith("__lnt"))
                    return undefined;
                if (key === Symbol.toPrimitive)
                    return () => { const v = read(); return v !== null && typeof v === "object" ? String(v) : v; };
                if (key === "toJSON" || key === "valueOf")
                    return () => read();
                if (key === "toString")
                    return () => String(read());
                const v = read();
                if (v === null || v === undefined)
                    return undefined;
                const member = Object(v)[key];
                return typeof member === "function" && !hostIds.has(v) ? member.bind(v) : member;
            },
            set: (target, key, item) => { const v = read(); if (v !== null && v !== undefined) v[key] = item; return true; },
            has: (target, key) => { const v = read(); return v !== null && typeof v === "object" && key in v; },
        });
        deferredValues.set(proxy, read);
        return proxy;
    };
    /* only what the type information of the object tells stays true: other members come and go */
    const describe = (handle, kinds, name) => {
        const kind = N.external(OP.describe, handle, name);
        if (kind === 0)
            kinds.delete(name);
        else
            kinds.set(name, kind);
        return kind;
    };
    const pageParts = new WeakMap();
    const pagePart = value => {
        if (!pageParts.has(value))
            pageParts.set(value, N.external(OP.describe, hostIds.get(value), "") === true);
        return pageParts.get(value);
    };
    const hostKinds = new WeakMap();
    const member = (handle, kinds, name, called = false) => {
        const kind = kinds.get(name) || describe(handle, kinds, name);
        if (kind === 1)
            return (...args) => invoke(OP.call, handle, name, args, N.discarded());
        if (kind === 2)
            return N.external(OP.get, handle, name);
        if (kind === 3) {
            if (called || N.methodRead(false))
                return deferred(handle, name);
            let value;
            /* a method answers the read of a property with an error: the call of what is returned here finds it */
            try { value = N.external(OP.get, handle, name); } catch (e) {
                switch (describe(handle, kinds, name)) {
                    case 0: return undefined;
                    case 2: throw e;
                    default: return deferred(handle, name);
                }
            }
            /* FIXME: another object of the host is not known to be a function or not, so it is never equal to itself */
            return hostIds.has(value) && !pagePart(value) ? deferred(handle, name, true, value) : value;
        }
        return undefined;
    };
    g.__lntHost = handle => {
        let proxy = hostProxies.get(handle);
        if (!proxy) {
            const kinds = new Map();
            proxy = new Proxy({}, {
                get: (target, name) => name === Symbol.toStringTag ? N.external(OP.className, handle, "")
                    : typeof name === "string" && name !== "then" && !name.startsWith("__lnt") ? member(handle, kinds, name) : undefined,
                set: (target, name, value) => { if (typeof name === "string") N.external(OP.put, handle, name, plain(value)); return true; },
                has: (target, name) => {
                    if (typeof name !== "string" || name.startsWith("__lnt"))
                        return false;
                    return kinds.get(name) === 1 || kinds.get(name) === 2 || describe(handle, kinds, name) !== 0;
                },
                getPrototypeOf: () => null,
                getOwnPropertyDescriptor: (target, name) => name in proxy ? { configurable: true, enumerable: true, get: () => proxy[name],
                                                                             set: v => { proxy[name] = v; } } : undefined,
            });
            hostProxies.set(handle, proxy);
            hostIds.set(proxy, handle);
            hostKinds.set(proxy, kinds);
        }
        return proxy;
    };
    g.__lntHostId = value => hostIds.get(plain(value));
    /* of the names that differ in case only the name as written comes first, then the one furthest up the prototypes */
    g.__lntFoldedName = (o, name) => {
        if (o === null || o === undefined || name in Object(o))
            return null;
        let found = null;
        for (let p = Object(o); p; p = Object.getPrototypeOf(p))
            found = Object.getOwnPropertyNames(p).find(n => n.toLowerCase() === name.toLowerCase()) ?? found;
        return found;
    };
    Object.defineProperty(g, "__lntOwnNames", { configurable: true, value: () => Object.getOwnPropertyNames(g).filter(n => !n.startsWith("__lnt")).join("\n") });
    Object.defineProperty(g, "external", { configurable: true, enumerable: true, get: () => N.external(OP.object, 0, ""), set: () => {} });

    g.Enumerator = class Enumerator {
        constructor(collection) {
            const source = plain(collection);
            const handle = hostIds.get(source);
            this.items = [];
            this.index = 0;
            if (handle !== undefined) {
                const iterator = N.external(OP.enumerate, handle, "");
                try {
                    for (;;) {
                        const [end, value] = N.external(OP.next, iterator, "");
                        if (end)
                            break;
                        this.items.push(value);
                    }
                } finally {
                    N.external(OP.release, iterator, "");
                }
            } else if (source !== null && source !== undefined) {
                /* from mode 9 on a collection of elements has no enumerator: "Object not a collection" (documentmode.js builtin_obj) */
                if (documentMode(g.document) >= 9 && source instanceof engineClass("NodeList"))
                    throw scriptError(g.TypeError, 0x1c3);
                if (typeof source[Symbol.iterator] === "function")
                    this.items = Array.from(source);
                else if (typeof source.length === "number")
                    for (let i = 0; i < source.length; i++)
                        this.items.push(pageFunction(source.item) ? source.item(i) : source[i]);
            }
        }
        atEnd() { return this.index >= this.items.length; }
        item() { return this.index < this.items.length ? this.items[this.index] : undefined; }
        moveFirst() { this.index = 0; }
        moveNext() { if (this.index < this.items.length) this.index++; }
    };
    Object.defineProperty(g, "Enumerator", { enumerable: false });

    const errorNumbers = new WeakMap(), BaseError = g.Error, ErrorString = g.String, defineErrorProperty = g.Object.defineProperty;
    const ERROR_NUMBERS = [
        [g.ReferenceError, /is not defined$/, 0x1391],
        [g.TypeError, /^(not a function|.* is not a function|Getter must be a function|Setter must be a function)$/, 0x138a],
        [g.TypeError, /^the object does not have this method$/, 0x1b6],
        [g.TypeError, /^cannot (read|set) property .* of (undefined|null)$/, 0x138f],
        [g.TypeError, /^(.* is )?not a constructor$/, 0x1bd],
        [g.TypeError, /^not a boolean$/, 0x1392],
        [g.TypeError, /^not a Date object$/, 0x138e],
        [g.TypeError, /^not a number$/, 0x1389],
        [g.TypeError, /^not a string$/, 0x138d],
        [g.TypeError, /^RegExp object expected$/, 0x1398],
        [g.TypeError, /^ArrayBuffer object expected$/, 0x15e4],
        [g.TypeError, /^DataView object expected$/, 0x13df],
        [g.TypeError, /^(Cannot convert undefined or null to object|cannot convert to object|null or undefined are forbidden|not an object|(Map|Set|WeakMap|WeakSet) object expected|Property description must be an object)$/, 0x138f],
        [g.TypeError, /^property is not configurable$/, 0x13d6],
        [g.TypeError, /^property is not writable$/, 0x13d7],
        [g.TypeError, /^Invalid property descriptor\. Cannot both specify accessors and a value or writable attribute$/, 0x1bd],
        [g.TypeError, /^Invalid property descriptor\. Cannot both specify accessors and a writable attribute$/, 0x13ac],
        [g.SyntaxError, /^Bad escaped character in JSON /, 0x3f6],
        [g.TypeError, /^invalid property access$/, 0x1bd],
        [g.TypeError, /^invalid 'instanceof' right operand$/, 0x138a],
        [g.RangeError, /^invalid array length$/, 0x13a5],
        [g.SyntaxError, /^nothing to repeat$/, 0x139a],
    ];
    const scriptError = (Kind, code) => {
        const error = new Kind();
        errorNumbers.set(error, (0x800a0000 | code) | 0);
        return error;
    };
    Object.defineProperty(BaseError.prototype, "number", {
        configurable: true,
        get() {
            if (errorNumbers.has(this))
                return errorNumbers.get(this);
            if (!(this instanceof BaseError))
                return undefined;
            for (const [Kind, pattern, code] of ERROR_NUMBERS)
                if (this instanceof Kind && pattern.test(ErrorString(this.message)))
                    return (0x800a0000 | code) | 0;
            return 0;
        },
        set(value) { defineErrorProperty(this, "number", { configurable: true, enumerable: true, writable: true, value }); },
    });
    (() => {
        const scriptMode = () => { try { return g.document ? documentMode(g.document) : 11; } catch (e) { return 11; } };
        const scriptLegacy = () => scriptLegacyFlag === null ? scriptLegacyFlag = scriptMode() < 9 : scriptLegacyFlag;
        const ObjectCtor = g.Object;
        for (const name of ["freeze", "getPrototypeOf", "isExtensible", "isFrozen", "isSealed", "keys", "preventExtensions", "seal"]) {
            const plain = ObjectCtor[name];
            if (typeof plain !== "function")
                continue;
            Object.defineProperty(ObjectCtor, name, { configurable: true, writable: true, enumerable: false, value: { [name](o) {
                if ((o === null || (typeof o !== "object" && typeof o !== "function")) && !browserPage)
                    throw scriptError(g.TypeError, scriptMode() < 9 ? 0x1b6 : 0x138f);
                return plain.call(this, o);
            } }[name] });
        }
        const stringSplit = g.String.prototype.split;
        Object.defineProperty(g.String.prototype, "split", { configurable: true, writable: true, enumerable: false, value: { split(separator, limit) {
            if (separator === undefined && this !== null && this !== undefined && !browserPage)
                return [String(this)];
            return stringSplit.call(this, separator, limit);
        } }.split });
        Object.defineProperty(g.Function.prototype, "apply", { configurable: true, writable: true, enumerable: false, value: { apply(self, args) {
            /* the old JScript takes the arguments only from an array, an arguments object or a host object with a length */
            if (scriptLegacy() && args !== null && args !== undefined && (typeof args === "object" || typeof args === "function") && !Array.isArray(args) &&
                objectTag.call(args) !== "[object Arguments]" && !(typeof args.length === "number" && g.__lntInterfaces(args)))
                throw scriptError(g.TypeError, 0x13a4);
            return functionApply.call(this, self, args);
        } }.apply });
        Object.defineProperty(g.Function.prototype.apply, "toString", { configurable: true, writable: true,
            value: { toString() { return "\nfunction apply() {\n    [native code]\n}\n"; } }.toString });
        const functionToString = g.Function.prototype.toString;
        /* below document mode 9 a method of the page is a host object: the toString of functions refuses it */
        Object.defineProperty(g.Function.prototype, "toString", { configurable: true, writable: true, enumerable: false, value: { toString() {
            if (legacyToStringMode() && methodViewSet.has(this)) {
                const error = scriptError(g.TypeError, 0x138a);
                error.message = "Function.prototype.toString: 'this' is not a Function object";
                throw error;
            }
            const source = nativeSources.get(this);
            return source !== undefined ? source : functionToString.call(this);
        } }.toString });
        Object.defineProperty(g.Function.prototype.toString, "toString", { configurable: true, writable: true,
            value: { toString() { return "\nfunction toString() {\n    [native code]\n}\n"; } }.toString });
        const objectValueOf = g.Object.prototype.valueOf;
        /* below document mode 10 the valueOf of Object hands its object back as it is, null too */
        Object.defineProperty(g.Object.prototype, "valueOf", { configurable: true, writable: true, enumerable: false, value: { valueOf() {
            if ((this === null || this === undefined) && scriptMode() < 10)
                return this;
            return objectValueOf.call(this);
        } }.valueOf });
        Object.defineProperty(g.Object.prototype.valueOf, "toString", { configurable: true, writable: true,
            value: { toString() { return nativeText("valueOf"); } }.toString });
        /* The separators of the user's locale: thousands, decimal and list */
        const separators = () => ({
            group: typeof N.thousandsSeparator === "string" ? N.thousandsSeparator : ",",
            decimal: typeof N.decimalSeparator === "string" ? N.decimalSeparator : ".",
            list: typeof N.listSeparator === "string" ? N.listSeparator : ","
        });
        /* The old JScript keeps two decimals; mode 11 of Windows 11 keeps at most three and drops the zeros at the end */
        const localeNumber = (value, decimals, keep, infinity) => {
            if (value !== value)
                return "NaN";
            if (value === Infinity || value === -Infinity)
                return (value < 0 ? "-" : "") + infinity;
            const negative = value < 0, [mantissa, exponent = "0"] = String(Math.abs(value)).split("e");
            let [whole, fraction = ""] = mantissa.split(".");
            let digits = whole + fraction, point = whole.length + +exponent;
            if (point <= 0) {
                digits = "0".repeat(1 - point) + digits;
                point = 1;
            } else if (point > digits.length)
                digits += "0".repeat(point - digits.length);
            fraction = digits.slice(point);
            const kept = fraction.slice(0, decimals), rest = fraction.slice(decimals);
            let scaled = (digits.slice(0, point) + kept).padEnd(point + decimals, "0");
            if (rest.length && rest[0] >= "5") {
                /* one more at the last kept place */
                const d = scaled.split("");
                let i = d.length - 1;
                while (i >= 0 && d[i] === "9")
                    d[i--] = "0";
                if (i < 0)
                    d.unshift("1");
                else
                    d[i] = String(+d[i] + 1);
                scaled = d.join("");
            }
            const cut = scaled.length - decimals;
            let fractionText = scaled.slice(cut);
            if (!keep)
                fractionText = fractionText.replace(/0+$/, "");
            return (negative ? "-" : "") + scaled.slice(0, cut).replace(/\B(?=(\d{3})+(?!\d))/g, separators().group) +
                (fractionText ? separators().decimal + fractionText : "");
        };
        const numberProto = g.Number.prototype, numberValueOf = numberProto.valueOf;
        Object.defineProperty(numberProto, "toLocaleString", { configurable: true, writable: true, enumerable: false, value: { toLocaleString() {
            /* Windows 11 refuses anything else: JS_E_WRONG_THIS in mode 11, JS_E_NUMBER_EXPECTED before it */
            if (this === numberProto || (typeof this !== "number" && objectTag.call(this) !== "[object Number]")) {
                const error = scriptError(g.TypeError, scriptMode() < 11 ? 0x1389 : 0x13fc);
                error.message = "Number.prototype.toLocaleString: 'this' is not a Number object";
                throw error;
            }
            const value = typeof this === "number" ? this : numberValueOf.call(this);
            return scriptMode() < 11 ? localeNumber(value, 2, true, "Infinity") : localeNumber(value, 3, false, "\u221e");
        } }.toLocaleString });
        nativeSources.set(numberProto.toLocaleString, "\nfunction toLocaleString() {\n    [native code]\n}\n");
        const localeText = o => {
            const method = o.toLocaleString;
            if (typeof method !== "function")
                throw scriptError(g.TypeError, 0x138a);
            return method.call(o);
        };
        Object.defineProperty(g.Array.prototype, "toLocaleString", { configurable: true, writable: true, enumerable: false, value: { toLocaleString() {
            /* The list separator and a space join the parts; holes, null and undefined are empty (Windows 11, every mode) */
            if (this === null || this === undefined) {
                const error = scriptError(g.TypeError, 0x138f);
                error.message = "Cannot convert undefined or null to object";
                throw error;
            }
            const array = Object(this), parts = [];
            for (let i = 0, n = array.length >>> 0; i < n; i++) {
                if (!(i in array))
                    parts.push("");
                else {
                    const element = array[i];
                    parts.push(element === null || element === undefined ? "" : typeof element === "number" ? localeNumber(element, 2, true, "Infinity") :
                               typeof element === "string" || typeof element === "boolean" ? String(element) : localeText(Object(element)));
                }
            }
            return parts.join(separators().list + " ");
        } }.toLocaleString });
        nativeSources.set(g.Array.prototype.toLocaleString, "\nfunction toLocaleString() {\n    [native code]\n}\n");
        const regexpProto = g.RegExp.prototype, regexpToString = regexpProto.toString;
        const sourceGet = Object.getOwnPropertyDescriptor(regexpProto, "source").get;
        Object.defineProperty(regexpProto, "toString", { configurable: true, writable: true, enumerable: false, value: { toString() {
            if (this !== regexpProto) {
                try { sourceGet.call(this); } catch (e) { throw scriptError(g.TypeError, 0x1398); }
            }
            return regexpToString.call(this);
        } }.toString });
        return true;
    })();
    const protoAccessor = Object.getOwnPropertyDescriptor(Object.prototype, "__proto__");
    if (protoAccessor && protoAccessor.set && protoAccessor.configurable) {
        const protoSet = protoAccessor.set;
        Object.defineProperty(Object.prototype, "__proto__", { configurable: true, enumerable: protoAccessor.enumerable, get: protoAccessor.get,
            set: Object.getOwnPropertyDescriptor({ set __proto__(v) {
                try { protoSet.call(this, v); }
                catch (e) {
                    if (e instanceof g.TypeError && /^circular prototype chain$/.test(ErrorString(e.message)))
                        throw scriptError(g.TypeError, 0x13b0);
                    if (e instanceof g.TypeError && /^object is not extensible$/.test(ErrorString(e.message)))
                        throw scriptError(g.TypeError, 0x13b6);
                    throw e;
                }
                return v;
            } }, "__proto__").set });
    }
    const EnumeratorClass = g.Enumerator;
    for (const name of ["atEnd", "item", "moveFirst", "moveNext"]) {
        const method = EnumeratorClass.prototype[name];
        Object.defineProperty(EnumeratorClass.prototype, name, { configurable: true, writable: true, value: { [name](...args) {
            if (!(this instanceof EnumeratorClass))
                throw scriptError(g.TypeError, 0x1397);
            return method.apply(this, args);
        } }[name] });
    }
    const globalFunction = (name, value) => Object.defineProperty(g, name, { configurable: true, enumerable: false, writable: true, value });
    globalFunction("ScriptEngine", function ScriptEngine() { return "JScript"; });
    globalFunction("ScriptEngineMajorVersion", function ScriptEngineMajorVersion() { return 5; });
    globalFunction("ScriptEngineMinorVersion", function ScriptEngineMinorVersion() { return 8; });
    globalFunction("ScriptEngineBuildVersion", function ScriptEngineBuildVersion() { return 16475; });
    function VBArray() { throw scriptError(g.TypeError, 0x1395); }
    for (const name of ["dimensions", "getItem", "lbound", "toArray", "ubound"])
        Object.defineProperty(VBArray.prototype, name, { configurable: true, writable: true,
            value: { [name]() { throw scriptError(g.TypeError, 0x1395); } }[name] });
    globalFunction("VBArray", VBArray);
    /* FIXME: ActiveXObject never creates the object; it always fails as a blocked creation does */
    globalFunction("ActiveXObject", function ActiveXObject(progid) { throw scriptError(g.Error, 0x1ad); });

    const EVENTS = {
        abort: 0, activate: 1, afterprint: 0, afterupdate: 1, beforeactivate: 3, beforecopy: 3, beforecut: 3,
        beforedeactivate: 3, beforeeditfocus: 3, beforepaste: 3, beforeprint: 0, beforeunload: 2, beforeupdate: 3, blur: 0,
        cellchange: 1, change: 1, click: 3, contextmenu: 3, controlselect: 3, copy: 3, cut: 3, dataavailable: 1,
        datasetchanged: 1, datasetcomplete: 1, dblclick: 3, deactivate: 1, drag: 3, dragend: 1, dragenter: 3, dragleave: 1,
        dragover: 3, dragstart: 3, drop: 3, error: 0, errorupdate: 1, filterchange: 0, focus: 0, focusin: 1, focusout: 1,
        hashchange: 0, help: 3, input: 1, keydown: 3, keypress: 3, keyup: 3, layoutcomplete: 0, load: 0, losecapture: 0, message: 0,
        mousedown: 3, mouseenter: 0, mouseleave: 0, mousemove: 3, mouseout: 3, mouseover: 3, mouseup: 3, mousewheel: 3,
        move: 1, moveend: 1, movestart: 3, page: 0, paste: 3, popstate: 0, propertychange: 0, readystatechange: 0, reset: 3,
        resize: 0, resizeend: 1, resizestart: 3, rowenter: 1, rowexit: 3, rowsdelete: 1, rowsinserted: 1, scroll: 1,
        select: 1, selectionchange: 0, selectstart: 3, stop: 0, submit: 3, unload: 0,
    };
    const WINDOW_EVENTS = ["load", "unload", "beforeunload", "focus", "blur", "resize", "scroll", "help", "hashchange",
                           "popstate", "beforeprint", "afterprint", "message"];
    const BODY_TO_WINDOW = new Set(["afterprint", "beforeprint", "beforeunload", "blur", "focus", "load", "resize", "scroll",
                                    "unload", "hashchange", "popstate"]);
    const eventName = type => String(type).replace(/^on/i, "").toLowerCase();
    const quirks = () => !g.document || documentMode(g.document) < 9;
    const bodyForwards = type => BODY_TO_WINDOW.has(type) && (type !== "scroll" || quirks());
    const isEventNode = o => o === g || (o !== null && typeof o === "object" && typeof o.nodeType === "number" &&
                                         pageFunction(o.addEventListener));
    const eventOwner = (target, type) => target !== g && target.nodeType === 1 && bodyForwards(type) &&
                                         /^(body|frameset)$/.test(target.localName) ? g : target;
    const hubs = new WeakMap();
    const sources = new WeakMap();
    const ieFired = new WeakSet();
    const ieViews = new WeakMap();
    const ieViewSet = new WeakSet();
    const internalListeners = new WeakSet();
    const listenerSetup = new WeakSet();
    const windowViews = new WeakMap();
    const ieView = event => {
        if (event === null || typeof event !== "object")
            return event;
        let view = ieViews.get(event);
        if (!view) {
            view = new Proxy(event, {
                get: (t, k) => { if (k === "__lntTarget") return t; const v = Reflect.get(t, k, t); return typeof v === "function" ? v.bind(t) : v; },
                set: (t, k, v) => Reflect.set(t, k, v, t),
            });
            ieViews.set(event, view);
            ieViewSet.add(view);
            tagged(view, "IHTMLEventObj,IHTMLEventObj2,IHTMLEventObj3,IHTMLEventObj4,IHTMLEventObj5,IHTMLEventObj6");
        }
        return view;
    };
    const handlerEvent = event => ieFired.has(event) ? ieView(event) : event;
    const ieCopy = view => {
        const event = view.__lntTarget;
        return tagged(new Proxy(event, {
            get: (t, k) => { if (k === "__lntTarget") return t; const v = Reflect.get(t, k, t); return typeof v === "function" ? v.bind(t) : v; },
            set: (t, k, v) => Reflect.set(t, k, v, t),
        }), "IHTMLEventObj,IHTMLEventObj2,IHTMLEventObj3,IHTMLEventObj4,IHTMLEventObj5,IHTMLEventObj6");
    };
    const sinkTargets = new WeakSet();
    g.__lntSinkListen = id => {
        const target = id ? refs.get(id) : g.document;
        if (!target || !pageFunction(evt(target).addEventListener) || sinkTargets.has(target))
            return;
        sinkTargets.add(target);
        for (const type of Object.keys(EVENTS)) {
            const listener = event => {
                const previous = g.event;
                g.event = event;
                try {
                    if (N.external(OP.sink, id, type, ieView(event)) === false && event.cancelable)
                        event.preventDefault();
                }
                finally { g.event = previous; }
            };
            internalListeners.add(listener);
            evt(target).addEventListener(type, listener);
        }
    };
    const settle = (event, result) => {
        if (typeof result === "string" && event.type === "beforeunload") {
            try { event.returnValue = result; } catch (e) {}
        }
        if ((result === false || event.returnValue === false) && event.cancelable)
            event.preventDefault();
    };
    const eventStates = new WeakMap();
    const eventState = event => {
        let state = eventStates.get(event);
        if (!state)
            eventStates.set(event, state = { type: "", bubbles: false, cancelable: false, timeStamp: Date.now(), open: true, trusted: false, running: false,
                                             phase: 0, target: null, current: null, prevented: false, refused: false, stopped: false, immediate: false, fields: {} });
        return state;
    };
    const listenerLists = new WeakMap();
    let windowTarget = null;
    const listenerOwner = target => target === g && windowTarget ? windowTarget : target;
    const listenersOf = (target, type, create) => {
        const owner = listenerOwner(target);
        let byType = listenerLists.get(owner);
        if (!byType && create)
            listenerLists.set(owner, byType = new Map());
        if (!byType)
            return [];
        if (!byType.has(type) && create)
            byType.set(type, []);
        return byType.get(type) || [];
    };
    const addListener = (target, type, fn, capture, once) => {
        if (fn === null || (typeof fn !== "function" && typeof fn !== "object"))
            return;
        const list = listenersOf(target, String(type), true);
        if (!list.some(entry => entry.fn === fn && entry.capture === capture))
            list.push({ fn, capture, once });
    };
    const removeListener = (target, type, fn, capture) => {
        const list = listenersOf(target, String(type), false), index = list.findIndex(entry => entry.fn === fn && entry.capture === capture);
        if (index >= 0)
            list.splice(index, 1);
    };
    const eventPath = (target, full) => {
        const path = [];
        for (let node = target; node; node = full && pageFunction(node._getParent) ? node._getParent() : null)
            path.push(node);
        return path;
    };
    const dispatchQuirks = (target, event) => {
        for (const current of eventPath(target, event.bubbles)) {
            const list = listenersOf(current, event.type, false);
            if (!list.length)
                continue;
            const ran = new Set();
            event.eventPhase = current === target ? 2 : 3;
            event.currentTarget = current;
            event.target = target;
            for (const entry of list.slice()) {
                if (!list.includes(entry) || ran.has(entry.hub))
                    continue;
                if (entry.hub) {
                    ran.add(entry.hub);
                    runHub(entry.hub.target, entry.hub, event.type, event);
                } else if (!ieFired.has(event) || internalListeners.has(entry.fn))
                    typeof entry.fn === "function" ? entry.fn.call(target, event) : entry.fn.handleEvent(event);
                if (event._stopImmediatePropagationFlag)
                    break;
            }
            delete event.currentTarget;
            delete event.target;
            if (event.cancelBubble)
                break;
        }
        event.eventPhase = 0;
        return !event.defaultPrevented;
    };
    const runListeners = (current, event, state) => {
        const self = current === windowTarget ? g : current, type = event.type;
        readHandlerAttribute(current, type);
        const calls = [];
        for (const entry of listenersOf(current, type, false)) {
            const hub = entry.hub;
            if (hub) {
                const fn = entry.fn || handlerOf(hub.target, hub, type);
                if (state.phase !== 1 && typeof fn === "function" && (!entry.fn || state.trusted))
                    calls.push({ fn, self: entry.fn ? g : hub.target, view: entry.fn ? ieView(event) : handlerEvent(event), settles: true });
            } else if (ieFired.has(event) && !internalListeners.has(entry.fn))
                continue;
            else if (state.phase === 1 ? entry.capture : state.phase === 2 || !entry.capture)
                calls.push({ fn: entry.fn, self, view: event, settles: false, once: entry.once ? entry : null });
        }
        state.current = self;
        for (const call of calls) {
            const previous = g.event;
            if (call.once)
                removeListener(current, type, call.fn, call.once.capture);
            if (call.settles)
                g.event = eventViews.get(event) || event;
            try {
                const result = typeof call.fn === "function" ? call.fn.call(call.self, call.view) : call.fn.handleEvent(call.view);
                if (call.settles)
                    settle(event, result);
            } catch (e) {
                N.report(type + ": " + e, e);
            } finally {
                if (call.settles)
                    g.event = previous;
            }
            if (state.immediate)
                break;
        }
    };
    const dispatchPage = (target, event) => {
        const state = eventState(event);
        if (state.running)
            throw newDomException(11);
        Object.assign(state, { open: false, running: true, prevented: false, stopped: false, immediate: false, phase: 1,
                               target: target === windowTarget ? g : target });
        try {
            /* DOM standard: a load event does not go from the document to the window */
            const path = eventPath(target, true).filter(node => node === target || node !== windowTarget || event.type !== "load");
            for (let i = path.length - 1; i > 0 && !state.stopped; i--)
                runListeners(path[i], event, state);
            if (!state.stopped) {
                state.phase = 2;
                runListeners(target, event, state);
            }
            state.phase = 3;
            for (let i = 1; event.bubbles && i < path.length && !state.stopped; i++)
                runListeners(path[i], event, state);
        } finally {
            state.refused = state.prevented;
            Object.assign(state, { running: false, current: null, prevented: browserPage && state.prevented, stopped: false, immediate: false });
        }
        return !state.refused;
    };
    const dispatchTo = (target, event) => quirks() ? dispatchQuirks(target, event) : dispatchPage(target, event);
    const handlerOf = (target, hub, type) => {
        if (target === g) {
            const own = Object.getOwnPropertyDescriptor(g, "on" + type);
            if (own && "value" in own)
                return own.value;
        }
        return hub ? hub.handler : null;
    };
    const runHub = (target, hub, type, event) => {
        const previous = g.event;
        g.event = eventViews.get(event) || event;
        try {
            const handler = handlerOf(target, hub, type);
            if (typeof handler === "function") {
                let result;
                try { result = quirks() ? handler.call(target) : handler.call(target, handlerEvent(event)); }
                catch (e) { N.report("on" + type + ": " + e); }
                settle(event, result);
            }
            for (const fn of quirks() ? hub.attached.slice().reverse() : hub.attached.slice()) {
                if (event._stopImmediatePropagationFlag)
                    break;
                let result;
                try { result = fn.call(g, ieView(event)); }
                catch (e) { N.report("attachEvent " + type + ": " + e); }
                settle(event, result);
            }
        } finally {
            g.event = previous;
        }
    };
    const hubFor = (target, type, create) => {
        let byType = hubs.get(target);
        let hub = byType && byType.get(type);
        if (hub || !create)
            return hub || null;
        if (!pageFunction(evt(target).addEventListener))
            return null;
        if (!byType) { byType = new Map(); hubs.set(target, byType); }
        hub = { target, handler: null, attached: [] };
        byType.set(type, hub);
        listenersOf(target, type, true).push({ hub, fn: null });
        return hub;
    };
    const handlerTexts = new WeakMap();
    /* pages of the browser: an attribute that came with markup, a copy or setAttribute becomes the handler when it is first needed */
    const readHandlerAttribute = (target, type) => {
        if (!browserPage || target.nodeType !== 1 || !(type in EVENTS) || eventOwner(target, type) !== target)
            return;
        const text = rawAttribute(target, "on" + type), known = handlerTexts.get(target), seen = known && known.has(type) ? known.get(type) : null;
        if (text === seen)
            return;
        if (known)
            known.set(type, text);
        else
            handlerTexts.set(target, new Map([[type, text]]));
        const first = !hubFor(target, type, false);
        setHandler(target, type, text === null ? null : g.__lntInlineHandler(text), true);
        if (first && seen === null) {
            const list = listenersOf(target, type, false);
            list.unshift(...list.splice(list.findIndex(entry => entry.hub && !entry.fn), 1));
        }
    };
    const getHandler = (target, type) => {
        const self = eventOwner(target, type);
        const handler = handlerOf(self, hubFor(self, type, false), type);
        return handler === undefined ? null : handler;
    };
    /* The handler an attribute displaced comes back when the attribute is removed (documentmode onclick) */
    const attributeHandlers = new WeakMap();
    const displacedHandler = (target, type) => {
        const marks = attributeHandlers.get(eventOwner(target, type));
        return marks && marks.has(type) ? marks.get(type) : undefined;
    };
    const setHandler = (target, type, value, attribute = false) => {
        const self = eventOwner(target, type);
        let marks = attributeHandlers.get(self);
        if (attribute) {
            if (!marks)
                attributeHandlers.set(self, marks = new Map());
            if (!marks.has(type))
                marks.set(type, getHandler(target, type));
        } else if (marks)
            marks.delete(type);
        const handler = typeof value === "function" || (typeof value === "string" && quirks()) ||
            (typeof value === "object" && value !== null && g.document && documentMode(g.document) < 8) ? value : null;
        const own = self === g ? Object.getOwnPropertyDescriptor(g, "on" + type) : null;
        if (own && "value" in own) {
            g["on" + type] = handler;
            return;
        }
        if (handler === null) {
            const hub = hubFor(self, type, false);
            if (hub) hub.handler = null;
            return;
        }
        const hub = hubFor(self, type, true);
        if (!hub)
            return;
        if (!hub.set) {
            const list = listenersOf(self, type, true);
            list.push(...list.splice(list.findIndex(entry => entry.hub === hub && !entry.fn), 1));
            hub.set = true;
        }
        hub.handler = handler;
    };
    /* A handler attribute from innerHTML and the like is installed unless the element already has a handler of the type */
    const handlerMarkup = text => typeof text === "string" && /\son[a-z]+\s*=/i.test(text);
    const installAttributeHandlers = root => {
        if (!root || (root.nodeType !== 1 && root.nodeType !== 9 && root.nodeType !== 11) || typeof g.__lntInlineHandler !== "function")
            return;
        for (const el of [root, ...(root.querySelectorAll ? root.querySelectorAll("*") : [])]) {
            if (!el || el.nodeType !== 1)
                continue;
            for (const attr of [...(realAttributes(el) || [])]) {
                const name = String(attr.name);
                if (/^on[a-z]+$/.test(name) && name.toLowerCase() in el && getHandler(el, name.slice(2)) === null)
                    setHandler(el, name.slice(2), g.__lntInlineHandler(attr.value), true);
            }
        }
    };
    const detachedBody = (target, type) => target !== g && target !== null && typeof target === "object" && target.nodeType === 1 &&
                                         bodyForwards(type) && /^(body|frameset)$/.test(target.localName) && !target.isConnected;
    const handlerAccessors = (object, names, self) => {
        for (const type of names) {
            try {
                Object.defineProperty(object, "on" + type, { configurable: true, enumerable: true,
                    get() {
                        readHandlerAttribute(self || this, type);
                        return detachedBody(self || this, type) ? undefined : getHandler(self || this, type);
                    },
                    set(v) {
                        readHandlerAttribute(self || this, type);
                        if (!detachedBody(self || this, type)) setHandler(self || this, type, v);
                    } });
            } catch (e) {}
        }
    };
    const IE_EVENT_FIELDS = [["altKey", false], ["button", 0], ["clientX", 0], ["clientY", 0], ["ctrlKey", false], ["data", ""],
                             ["fromElement", null], ["keyCode", 0], ["offsetX", 0], ["offsetY", 0], ["origin", ""], ["qualifier", ""],
                             ["reason", 0], ["screenX", 0], ["screenY", 0], ["shiftKey", false], ["source", null], ["srcFilter", null],
                             ["toElement", null], ["url", ""], ["x", 0], ["y", 0]];
    const ieEvent = (type, fields) => {
        const flags = type in EVENTS ? EVENTS[type] : 3;
        const init = { bubbles: !!(flags & 1), cancelable: !!(flags & 2) };
        const Kind = (type === "message" && engineClass("MessageEvent")) ||
                     (/^(click|dblclick|contextmenu|mouse|drag|drop)/.test(type) && engineClass("MouseEvent")) ||
                     (/^key/.test(type) && engineClass("KeyboardEvent")) || engineClass("Event");
        let event;
        try { event = new Kind(type, init); } catch (e) { event = new (engineClass("Event"))(type, init); }
        eventState(event).trusted = true;
        for (const key of Object.keys(fields || {})) {
            try { Object.defineProperty(event, key, { configurable: true, enumerable: true, writable: true, value: fields[key] }); } catch (e) {}
        }
        try {
            Object.defineProperty(event, "srcElement", { configurable: true, enumerable: true,
                get: () => sources.has(event) ? sources.get(event) : (event.target && event.target.nodeType ? event.target : null) });
        } catch (e) {}
        for (const [key, v] of IE_EVENT_FIELDS)
            if (!(key in event))
                try { Object.defineProperty(event, key, { configurable: true, enumerable: true, writable: true, value: v }); } catch (e) {}
        return event;
    };
    const dispatchIE = (target, event, view) => {
        if (!target || !pageFunction(evt(target).dispatchEvent))
            return true;
        if (!sources.has(event))
            sources.set(event, target !== g && target.nodeType ? target : null);
        const previous = g.event;
        g.event = view || event;
        if (view)
            eventViews.set(event, view);
        try { return evt(target).dispatchEvent(event); }
        finally {
            g.event = previous;
            if (documentMode(g.document) < 9)
                sources.set(event, null);
        }
    };
    const fireDocument = type => {
        try { if (g.document) dispatchIE(g.document, ieEvent(type, {})); }
        catch (e) { N.report(type + ": " + e); }
    };
    const attachEvent = function (type, handler) {
        if (typeof handler !== "function")
            return false;
        const hub = hubFor(this, eventName(type), true);
        if (hub) {
            hub.attached.push(handler);
            listenersOf(this, eventName(type), true).push({ hub, fn: handler });
        }
        return true;
    };
    const detachEvent = function (type, handler) {
        const hub = hubFor(this, eventName(type), false);
        const index = hub ? hub.attached.lastIndexOf(handler) : -1;
        if (index < 0)
            return;
        hub.attached.splice(index, 1);
        const list = listenersOf(this, eventName(type), false);
        list.splice(list.map(entry => entry.hub === hub ? entry.fn : null).lastIndexOf(handler), 1);
    };

    if (!g.Intl) {
        g.Intl = {
            NumberFormat: class { constructor(l, o = {}) { this.max = o.maximumFractionDigits ?? 3; } format(n) { return String(+Number(n).toFixed(this.max)); } resolvedOptions() { return { locale: "en-US" }; } },
            DateTimeFormat: class { format(d) { return new Date(d ?? Date.now()).toISOString(); } resolvedOptions() { return { timeZone: "UTC", locale: "en-US" }; } },
            Collator: class { compare(a, b) { return a < b ? -1 : a > b ? 1 : 0; } },
            PluralRules: class { select(n) { return n === 1 ? "one" : "other"; } },
        };
        /* Only English is formatted, so only English is supported */
        const supportedLocales = locales => {
            if (locales === undefined)
                return [];
            if (locales === null)
                throw new g.TypeError("Cannot convert undefined or null to object");
            const found = [];
            for (const tag of typeof locales === "string" ? [locales] : Array.from(locales)) {
                if (typeof tag !== "string" && (typeof tag !== "object" || tag === null))
                    throw new g.TypeError("locale must be a string or an object");
                const parts = String(tag).split("-");
                if (!/^([a-z]{2,3}|[a-z]{5,8})$/i.test(parts[0]) || !parts.slice(1).every(part => /^[a-z0-9]{1,8}$/i.test(part)))
                    throw new g.RangeError("invalid language tag");
                const name = parts.map((part, i) => !i ? part.toLowerCase() : part.length === 2 && parts[i - 1].length > 1 ? part.toUpperCase()
                    : part.length === 4 && i === 1 ? part[0].toUpperCase() + part.slice(1).toLowerCase() : part.toLowerCase()).join("-");
                if (/^en(-|$)/.test(name) && !found.includes(name))
                    found.push(name);
            }
            return found;
        };
        for (const name of ["Collator", "DateTimeFormat", "NumberFormat", "PluralRules"])
            Object.defineProperty(g.Intl[name], "supportedLocalesOf", { configurable: true, enumerable: false, writable: true,
                value: { supportedLocalesOf(locales) { return supportedLocales(locales); } }.supportedLocalesOf });
    }
    if (!g.TextEncoder) {
        g.TextEncoder = class { encode(s = "") { const u = unescape(encodeURIComponent(s)); return Uint8Array.from(u, c => c.charCodeAt(0)); } };
        g.TextDecoder = class { decode(b) { return b ? decodeURIComponent(escape(String.fromCharCode(...new Uint8Array(b)))) : ""; } };
    }

    const timers = new Map();
    let nextTimer = 1;
    const addTimer = (fn, ms, args, repeat, front, kind) => {
        const id = nextTimer++;
        timers.set(id, { fn, args, repeat, kind, ms: Math.max(+ms || 0, repeat ? 10 : 0) });
        N.setTimer(id, front ? -1 : timers.get(id).ms);
        return id;
    };
    const removeTimer = (id, kind) => {
        if (timers.has(id) && timers.get(id).kind === kind && timers.delete(id))
            N.clearTimer(id);
    };
    g.setTimeout = (fn, ms, ...args) => addTimer(fn, ms, args, false, false, "timer");
    g.setInterval = (fn, ms, ...args) => addTimer(fn, ms, args, true, false, "timer");
    g.clearTimeout = g.clearInterval = id => removeTimer(id, "timer");
    g.requestAnimationFrame = fn => addTimer(() => fn(Date.now()), 16, [], false, false, "frame");
    g.cancelAnimationFrame = id => removeTimer(id, "frame");
    g.requestIdleCallback = fn => g.setTimeout(() => fn({ didTimeout: false, timeRemaining: () => 10 }), 1);
    g.cancelIdleCallback = g.clearTimeout;
    if (!g.queueMicrotask)
        g.queueMicrotask = fn => Promise.resolve().then(fn);
    g.__lntFire = id => {
        const timer = timers.get(id);
        if (!timer)
            return;
        if (timer.repeat)
            N.setTimer(id, timer.ms);
        else
            timers.delete(id);
        try {
            typeof timer.fn === "function" ? timer.fn(...timer.args) : (0, eval)(String(timer.fn));
        } catch (e) {
            N.report("timer: " + e + "\n" + (e && e.stack || ""));
        }
    };

    let pageUrl = null;
    let inPlaceActive = false;
    g.__lntInPlace = active => { inPlaceActive = !!active; };
    let shownTitle = "", blankPage = false;
    let pageHidden = false;
    const noteTitle = () => {
        let title = "";
        try { title = String(g.document.title || ""); } catch (e) {}
        if (title && title !== shownTitle)
            N.state("title");
        shownTitle = title;
    };
    let pendingState = null;
    g.__lntDocumentState = state => {
        if (pendingState === null || pendingState !== state)
            return;
        pendingState = null;
        fireDocument("readystatechange");
    };
    const setReadyState = state => {
        const changed = !!g.document && g.document.readyState !== state;
        try { Object.defineProperty(g.document, "readyState", { configurable: true, writable: true, value: state }); } catch (e) {}
        pendingState = changed ? state : null;
        N.state(state);
        g.__lntDocumentState(state);
    };
    let hostFix = null;
    const rawHref = href => hostFix && typeof href === "string" && href.startsWith(hostFix[0]) ? hostFix[1] + href.slice(hostFix[0].length) : href;
    const resolve = href => {
        /* a res: URL names a module by its path, which URL does not parse */
        if (/^res:\/\//i.test(href))
            return String(href);
        try { return rawHref(new URL(href, document.baseURI || pageUrl.href).href); } catch (e) { return null; }
    };
    const sameDocument = url => url.split("#")[0] === pageUrl.href.split("#")[0];
    let entries = [];
    let index = 0;
    const fireWindow = (type, fields) => {
        const event = ieEvent(type, fields);
        dispatchIE(g, event);
        return event;
    };
    const firePageTransition = type => {
        if (!g.document || documentMode(g.document) < 11)
            return;
        if (type === "pageshow" && g.__lntTiming)
            g.__lntTiming("complete");
        const event = ieEvent(type, { persisted: false });
        try { Object.defineProperty(event, Symbol.toStringTag, { configurable: true, value: "PageTransitionEvent" }); } catch (e) {}
        dispatchIE(g, event);
    };
    const ownOrigin = () => pageUrl.protocol + (pageUrl.host ? "//" + pageUrl.host : "");
    const originMatches = (target, origin) => {
        if (target === "*")
            return true;
        if (target === "/")
            return String(origin).toLowerCase() === ownOrigin().toLowerCase();
        try {
            const url = new URL(target), ports = documentMode(g.document) >= 9;
            return url.protocol === pageUrl.protocol && (ports ? url.host === pageUrl.host : url.hostname === pageUrl.hostname);
        } catch (e) {
            return false;
        }
    };
    let queuedMessages = null;
    const postWindowMessage = (message, targetOrigin, source, origin) => {
        const target = String(targetOrigin);
        if (target !== "*") {
            const parts = /^\s*([a-z][a-z0-9+.-]*):\/\/([^\/?#\\]*)/i.exec(target), mode = documentMode(g.document);
            const named = mode < 10 && typeof targetOrigin !== "string" ? false : parts ? parts[2] !== "" || parts[1].toLowerCase() !== "file" : target === "/" && mode >= 9;
            if (!named && target !== "" && mode >= 10)
                throw newDomException(12);
            if (!named) {
                const error = new g.TypeError("Invalid target origin");
                errorNumbers.set(error, 0x80070057 | 0);
                throw error;
            }
        }
        if (!originMatches(target, origin))
            return;
        const fields = { data: documentMode(g.document) < 10 ? String(message) : message, origin: String(origin), source, lastEventId: "" };
        if (quirks()) {
            fireWindow("message", fields);
            return;
        }
        /* A message from another window comes before the timers of every window (xhr.js iframe test) */
        const posted = source !== g;
        if (posted && N.messagePosted)
            N.messagePosted();
        if (!queuedMessages) {
            queuedMessages = [];
            addTimer(() => {
                const pending = queuedMessages;
                queuedMessages = null;
                const delivered = pending.reduce((count, queued) => count + (queued.posted ? 1 : 0), 0);
                if (N.messageHandled)
                    N.messageHandled(delivered, 1);
                try {
                    for (const queued of pending)
                        fireWindow("message", queued.fields);
                } finally {
                    if (N.messageHandled)
                        N.messageHandled(0, 0);
                }
            }, 0, [], false, true);
        }
        queuedMessages.push({ fields, posted });
    };
    /* the window of the frame's parent, or of the top page: a window of another document, as the host gives it */
    const ownerWindows = [undefined, undefined];
    const ownerWindow = top => {
        const which = top ? 1 : 0;

        if (ownerWindows[which] === undefined)
        {
            let window;

            try { window = N.external(OP.parentWindow, 0, top ? "top" : "parent"); } catch (e) { window = null; }
            ownerWindows[which] = window && typeof window === "object" ? window : null;
        }
        return ownerWindows[which] || g;
    };
    const moveTo = (url, push, state) => {
        const old = pageUrl.href;
        pageUrl = new URL(url);
        if (push) {
            entries.splice(index + 1);
            entries.push({ url: pageUrl.href, state });
            index = entries.length - 1;
        } else {
            entries[index] = { url: pageUrl.href, state };
        }
        return old;
    };
    const setHash = value => {
        const next = new URL(pageUrl.href);
        next.hash = value;
        if (next.href === pageUrl.href)
            return;
        const old = moveTo(next.href, true, null), now = pageUrl.href;
        g.setTimeout(() => fireWindow("hashchange", { oldURL: old, newURL: now }), 0);
    };
    let mediaHolds = () => true;
    const mayGo = url => /^https?:/i.test(url) || /^about:blank$/i.test(url) || (/^file:/i.test(url) && /^(file|about):/i.test(pageUrl.href));
    const webTarget = href => {
        const target = href ? resolve(href) : null;
        return target && /^https?:/i.test(target) ? target : "";
    };
    const go = (href, method = "GET", body = null, type = null) => {
        const target = resolve(href);
        if (!target || !mayGo(target))
            return;
        if (method === "GET" && target.includes("#") && sameDocument(target)) {
            setHash(new URL(target).hash);
            return;
        }
        N.navigate(target, method, body, type);
    };

    /* TODO: a new window for _blank and for a name that no frame has, and the target of a form */
    const goIn = (name, href) => {
        const key = String(name).toLowerCase(), target = resolve(href);
        let window = key === "_parent" || key === "_top" ? ownerWindow(key === "_top") : null;
        if (!window && key && key[0] !== "_") {
            const frame = [...g.document.querySelectorAll("iframe,frame")].find(f => String(rawAttribute(f, "name") || "").toLowerCase() === key);
            if (frame) {
                if (target && mayGo(target))
                    frame.src = target;
                return;
            }
        }
        if (!window || window === g)
            go(href);
        else if (target && mayGo(target))
            window.navigate(target);
    };

    g.__lntHostTarget = (o, href) => {
        const target = o === g.location ? resolve(String(href)) : null;
        return target ? (target.includes("#") && sameDocument(target) ? "#" : "N") + target : null;
    };

    const parsePageUrl = url => {
        hostFix = null;
        try { return new URL(url); } catch (e) {}
        const m = /^([a-z][a-z0-9+.-]*):\/\/([^\/]*)(.*)$/i.exec(String(url));
        if (!m)
            return new URL("about:blank");
        const parsed = new URL(m[1] + "://" + encodeURIComponent(m[2]) + m[3].replace(/\\/g, "/"));
        hostFix = [m[1].toLowerCase() + "://" + encodeURIComponent(m[2]), m[1] + "://" + m[2]];
        return parsed;
    };
    const rawNoscript = root => {
        for (const el of [...root.querySelectorAll("noscript")])
            if (el.firstElementChild)
                el.textContent = el.innerHTML;
    };
    let renderObserverClass = null;
    /* the media query lists of the window: set by __lntLoad, run by __lntWindowEvent after a resize */
    let mediaResize = null;
    const DYNAMIC_ELEMENTS = new Set(["applet", "base", "bgsound", "embed", "frame", "frameset", "iframe", "link", "meta", "noembed",
        "noframes", "noscript", "object", "param", "plaintext", "script", "style", "xml", "xmp"]);
    const DYNAMIC_CONTENT = new Set(["iframe", "noembed", "noframes", "noscript", "plaintext", "script", "style", "xml", "xmp"]);
    const URL_ATTRIBUTES = new Set(["action", "background", "cite", "codebase", "dynsrc", "formaction", "href", "longdesc", "lowsrc",
        "poster", "src", "usemap", "xlink:href"]);
    const CHARACTER_NAMES = { amp: "&", colon: ":", newline: "\n", sol: "/", tab: "\t" };
    const plainText = value => value.replace(/&(?:#x([0-9a-f]+)|#([0-9]+)|([a-z]+));?/gi, (all, hex, number, name) => {
        const code = hex ? parseInt(hex, 16) : number ? parseInt(number, 10) : -1;
        if (code >= 0)
            return code <= 0x10FFFF ? String.fromCodePoint(code) : "";
        return CHARACTER_NAMES[name.toLowerCase()] ?? all;
    }).replace(/[\u0000-\u0020\u007f-\u00a0]/g, "").toLowerCase();
    const staticAttribute = (name, value) => {
        const text = plainText(value);
        if (!/^[a-z][a-z0-9:_-]*$/.test(name) || name.startsWith("on") || name === "srcdoc" || /^data(?!-|$)(?!time$)/.test(name))
            return false;
        if (name === "style")
            return !/[\\&@]|\/\*|expression|behaviou?r|binding|script:/.test(text);
        return !URL_ATTRIBUTES.has(name) || /^(?:(?:https?|ftp|mailto):|[^:&]*(?:[/?#]|$))/.test(text);
    };
    const staticMarkup = html => {
        const source = String(html), tag = /<(?:!--[\s\S]*?(?:-->|$)|[!?][^>]*(?:>|$)|(\/?)([a-z][^\s/>]*)((?:[^>"']|"[^"]*"|'[^']*')*)(>|$))/gi;
        const text = part => part.replace(/</g, "&lt;");
        let result = "", last = 0, match;
        while ((match = tag.exec(source))) {
            const [, closing, written, attributes, end] = match, name = written ? written.toLowerCase() : "";
            result += text(source.slice(last, match.index));
            last = tag.lastIndex;
            if (!name || !end || !/^[a-z][a-z0-9]*$/.test(name))
                continue;
            if (DYNAMIC_ELEMENTS.has(name)) {
                if (!closing && DYNAMIC_CONTENT.has(name)) {
                    const close = new RegExp("</" + name + "(?=[\\s/>])[^>]*(?:>|$)", "gi");
                    close.lastIndex = last;
                    last = tag.lastIndex = close.exec(source) ? close.lastIndex : source.length;
                }
                continue;
            }
            result += "<" + closing + name;
            for (const [, key, , quoted, single, bare] of closing ? [] : attributes.matchAll(/([^\s"'>/=]+)(\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'>]+)))?/g)) {
                const value = quoted ?? single ?? bare ?? "";
                if (staticAttribute(key.toLowerCase(), value))
                    result += " " + key.toLowerCase() + "=\"" + value.replace(/"/g, "&quot;").replace(/</g, "&lt;").replace(/>/g, "&gt;") + "\"";
            }
            result += ">";
        }
        return result + text(source.slice(last));
    };
    /* the html, head and body elements a page may leave out */
    const impliedTags = document => {
        const inHead = new Set(["base", "basefont", "bgsound", "link", "meta", "noframes", "noscript", "script", "style", "template", "title"]);
        let root = document.documentElement;
        const top = [...document.childNodes].filter(node => node.nodeType !== 10);
        const child = (...names) => [...root.children].find(e => names.includes(e.localName));
        if (!root)
            return;
        if (!top.some(node => node.localName === "html")) {
            root = document.createElement("html");
            document.insertBefore(root, top[0]);
            for (const node of top)
                root.appendChild(node);
        }
        let head = child("head");
        if (!head) {
            head = document.createElement("head");
            root.insertBefore(head, root.firstChild);
            for (let node; (node = head.nextSibling) &&
                           (node.nodeType === 1 ? inHead.has(node.localName) : node.nodeType === 8 || !node.data.trim());)
                head.appendChild(node);
        }
        if (!child("body", "frameset")) {
            const body = document.createElement("body");
            const rest = [];
            for (let node = head.nextSibling; node; node = node.nextSibling)
                rest.push(node);
            root.appendChild(body);
            for (const node of rest)
                body.appendChild(node);
        }
    };
    g.__lntLoad = (html, url, info) => {
        if (!URL) {
            URL = g.URL;
            URLSearchParams = g.URLSearchParams;
        }
        /* MSHTML exposes a URL object to the page and keeps the parser private. */
        const urlObject = { [Symbol.toStringTag]: "URL" };
        pageUrl = parsePageUrl(url);
        loadInfo = info || {};
        inPlaceActive = !!loadInfo.inPlaceActive;
        parentMode = Math.min(11, +loadInfo.parentMode || 0);
        browserPage = !!loadInfo.browser;
        if (loadInfo.windowName)
            g.name = loadInfo.windowName;
        documentModes = null;
        windowState = { opener: null, status: "", defaultStatus: "" };
        const dom = __lntParseHTML(html);
        const window = dom.window;
        const document = dom.document;
        if (browserPage)
            impliedTags(document);
        conditionalComments(document);
        rawNoscript(document);
        colorDocument(document);
        blankPage = !html;
        for (const tag of ["head", "body"]) {
            const parts = document.documentElement ? [...document.documentElement.children].filter(e => e.localName === tag) : [];
            for (const extra of parts.slice(1)) {
                for (const a of [...realAttributes(extra)])
                    if (!parts[0].hasAttribute(a.name))
                        parts[0].setAttribute(a.name, a.value);
                while (extra.firstChild)
                    parts[0].appendChild(extra.firstChild);
                extra.remove();
            }
        }
        /* a page without a document element (no text, or text that parses to none) has no head, title or body to read */
        const noElement = blankPage || !document.documentElement;
        if (document.doctype) {
            const before = /^\s*((?:<!--[\s\S]*?-->\s*)+)<!DOCTYPE/i.exec(html);
            const comments = [...document.childNodes].filter(node => node.nodeType === 8);
            for (let i = before ? before[1].match(/<!--[\s\S]*?-->/g).length : 0; i > 0; i--)
                document.insertBefore(comments.shift(), document.doctype);
        }
        if (noElement) {
            let proto = Object.getPrototypeOf(document), title = null, head = null;
            while (proto && !(title = Object.getOwnPropertyDescriptor(proto, "title")))
                proto = Object.getPrototypeOf(proto);
            for (let p = document; p && !head; p = Object.getPrototypeOf(p))
                head = Object.getOwnPropertyDescriptor(p, "head");
            if (title && title.get && title.set)
                Object.defineProperty(document, "title", { configurable: true,
                    get: () => document.documentElement ? title.get.call(document) : "",
                    set: value => {
                        if (!document.documentElement)
                            document.appendChild(document.createElement("html")).appendChild(document.createElement("head"));
                        title.set.call(document, value);
                    } });
            if (head && head.get)
                Object.defineProperty(document, "head", { configurable: true,
                    get: () => document.documentElement ? head.get.call(document) : null });
        }
        const pageBody = () => document.documentElement &&
            [...document.documentElement.children].find(e => e.localName === "body" || e.localName === "frameset") || null;
        /* The DOM library creates a missing body on read. Only do that for the initial parse. */
        if (!noElement && !pageBody())
            document.body;
        Object.defineProperty(document, "body", { configurable: true, get: pageBody });
        if (blankPage && document.body)
            document.body.remove();

        Object.defineProperty(g, "window", { configurable: true, enumerable: true, get: () => g, set: () => {} });
        g.self = g; g.frames = g;
        for (const [name, top] of [["parent", false], ["top", true]])
            Object.defineProperty(g, name, { configurable: true, enumerable: true, get: () => ownerWindow(top), set: () => {} });
        Object.defineProperty(g, "length", { configurable: true, get: () => frameList().length, set: () => {} });
        for (const name of ["opener", "status", "defaultStatus"])
            Object.defineProperty(g, name, { configurable: true, get: () => windowState[name], set: v => { windowState[name] = v; } });
        g.document = document;
        for (const name of ["Node", "Element", "HTMLElement", "HTMLInputElement", "HTMLSelectElement", "HTMLTextAreaElement",
                            "HTMLButtonElement", "HTMLAnchorElement", "HTMLFormElement", "Event", "CustomEvent", "KeyboardEvent",
                            "MouseEvent", "InputEvent", "FocusEvent", "UIEvent", "DocumentFragment", "Text", "Comment",
                            "NodeList", "HTMLCollection", "DOMParser", "CSSStyleDeclaration", "EventTarget", "customElements",
                            "HTMLTemplateElement", "Range", "SVGElement", "XMLSerializer", "MutationObserver", "Image",
                            "HTMLImageElement", "HTMLScriptElement", "ShadowRoot", "HTMLDivElement", "HTMLSpanElement"]) {
            try { if (window[name] !== undefined && g[name] === undefined) g[name] = window[name]; } catch (e) {}
        }
        if (!g.MouseEvent && g.Event)
            g.MouseEvent = class extends g.Event {};
        if (!g.MessageEvent && g.Event)
            g.MessageEvent = class extends g.Event {};
        if (!g.StorageEvent && g.Event)
            g.StorageEvent = class extends g.Event {};
        if (!g.XMLSerializer && documentMode(document) >= 9)
            g.XMLSerializer = window.XMLSerializer = class XMLSerializer {};
        if (!g.MutationObserver)
            g.MutationObserver = class { observe() {} disconnect() {} takeRecords() { return []; } };
        if (!g.IntersectionObserver)
            g.IntersectionObserver = class { observe() {} unobserve() {} disconnect() {} };
        if (!g.ResizeObserver)
            g.ResizeObserver = class { observe() {} unobserve() {} disconnect() {} };

        const location = {
            get href() { return pageUrl.href; }, set href(v) { go(v); },
            get protocol() { return pageUrl.protocol; }, set protocol(v) { goPart("protocol", v); },
            get host() {
                const p = locationPort(pageUrl);
                return pageUrl.hostname && p && documentMode(g.document) < 10 ? pageUrl.hostname + ":" + p : pageUrl.host;
            }, set host(v) { goPart("host", v); },
            get hostname() { return pageUrl.hostname; }, set hostname(v) { goPart("hostname", v); },
            get port() { return pageUrl.port; }, set port(v) { goPart("port", v); },
            get pathname() { return pageUrl.pathname; }, set pathname(v) { goPart("pathname", v); },
            get search() { return pageUrl.search; }, set search(v) { goPart("search", v); },
            get hash() { return pageUrl.hash; }, set hash(v) { setHash(String(v)); },
            get origin() { return pageUrl.origin; },
            assign(v) { go(v); }, replace(v) { go(v); }, reload() { N.state("reload"); }, toString() { return pageUrl.href; },
        };
        Object.defineProperty(g, "location", { configurable: true, get: () => location, set: v => go(v) });
        try { Object.defineProperty(document, "location", { configurable: true, get: () => location, set: v => go(v) }); } catch (e) {}
        try { Object.defineProperty(document, "URL", { configurable: true, get: () => rawHref(pageUrl.href) }); } catch (e) {}
        if (loadInfo.mimeName && loadInfo.mimeName !== "HTML Document")
            try { Object.defineProperty(document, "documentURI", { configurable: true, get: () => rawHref(pageUrl.href) }); } catch (e) {}
        try {
            let inherited;
            /* the relative addresses of a blank frame are those of the page that holds it */
            const pageBase = () => {
                if (pageUrl.protocol !== "about:")
                    return pageUrl.href;
                if (inherited === undefined)
                    inherited = N.external(OP.parentWindow, 0, "base");
                return typeof inherited === "string" && inherited ? inherited : pageUrl.href;
            };
            Object.defineProperty(document, "baseURI", { configurable: true, get: () => {
                const base = document.querySelector("base[href]");
                return base ? new URL(base.getAttribute("href"), pageBase()).href : pageBase();
            } });
        } catch (e) {}
        try { Object.defineProperty(document, "cookie", { configurable: true, get: cookieText, set: setCookie }); } catch (e) {}
        try { Object.defineProperty(document, "readyState", { configurable: true, writable: true, value: blankPage ? "uninitialized" : "loading" }); } catch (e) {}
        if (documentMode(document) >= 10) {
            try { Object.defineProperty(document, "hidden", { configurable: true, get: () => pageHidden }); } catch (e) {}
            try { Object.defineProperty(document, "visibilityState", { configurable: true, get: () => pageHidden ? "hidden" : "visible" }); } catch (e) {}
        }
        if (!document.implementation) {
            const implementation = {
                createHTMLDocument(title = "") { return __lntParseHTML("<!doctype html><html><head><title>" + title + "</title></head><body></body></html>").document; },
                hasFeature() { return true; },
            };
            if (documentMode(document) < 9)
                delete implementation.createHTMLDocument;
            Object.defineProperty(document, "implementation", { configurable: true, value: implementation });
        }
        if (document.doctype) {
            const declared = /^\s*(?:<!--[\s\S]*?-->\s*)*<!DOCTYPE\s+([^\s>]+)(?:\s+(PUBLIC|SYSTEM)(?:\s+"([^"]*)"|\s+'([^']*)')?(?:\s+"([^"]*)"|\s+'([^']*)')?)?/i.exec(html);
            if (declared) {
                const first = declared[3] ?? declared[4] ?? "", second = declared[5] ?? declared[6] ?? "";
                const members = [["name", declared[1]], ["publicId", declared[2] === "PUBLIC" ? first : ""],
                                 ["systemId", declared[2] === "PUBLIC" ? second : declared[2] === "SYSTEM" ? first : ""]];
                for (const [name, value] of members)
                    if (document.doctype[name] !== value)
                        try { Object.defineProperty(document.doctype, name, { configurable: true, enumerable: true, writable: true, value }); } catch (e) {}
            }
        }
        if (documentMode(document) >= 9) {
            /* Members the pages read from mode 9 on (documentmode domimpl_props and window_props) */
            if (document.implementation && typeof document.implementation === "object") {
                const implementation = document.implementation;
                for (const [name, make] of [
                    ["createDocumentType", (qualifiedName, publicId, systemId) => {
                        const type = __lntParseHTML("<!DOCTYPE " + String(qualifiedName) + "><html></html>").document.doctype;
                        for (const [name, value] of [["name", String(qualifiedName)], ["publicId", publicId == null ? "" : String(publicId)], ["systemId", systemId == null ? "" : String(systemId)]])
                            Object.defineProperty(type, name, { configurable: true, enumerable: true, writable: true, value });
                        return type;
                    }],
                    ["createDocument", (namespace, qualifiedName) => {
                        const element = "<" + String(qualifiedName || "document") + (namespace ? " xmlns=\"" + String(namespace) + "\"" : "") + "/>";
                        return typeof g.DOMParser === "function" ? new g.DOMParser().parseFromString(element, "text/xml") : __lntParseHTML("<html><body></body></html>").document;
                    }]])
                    if (typeof implementation[name] !== "function")
                        try { Object.defineProperty(implementation, name, { configurable: true, writable: true, enumerable: true, value: make }); } catch (e) {}
            }
            if (typeof g.getSelection !== "function") {
                /* a selection without a range (the Selection API gives rangeCount 0 and the type None) */
                const selection = { rangeCount: 0, type: "None", anchorNode: null, anchorOffset: 0, focusNode: null, focusOffset: 0, isCollapsed: true,
                                    toString: () => "", collapse() {}, extend() {}, modify() {}, removeAllRanges() {}, addRange() {}, selectAllChildren() {}, deleteFromDocument() {} };
                try { Object.defineProperty(g, "getSelection", { configurable: true, writable: true, enumerable: true, value: () => selection }); } catch (e) {}
            }
            if (documentMode(document) >= 10 && window.HTMLElement && window.HTMLElement.prototype)
                for (const name of ["msSetPointerCapture", "msReleasePointerCapture"])
                    if (!(name in window.HTMLElement.prototype))
                        try { Object.defineProperty(window.HTMLElement.prototype, name, { configurable: true, writable: true, enumerable: true, value: { [name](pointerId) {} }[name] }); } catch (e) {}
        }

        const modeUserAgent = () => {
            const mode = g.document ? documentMode(g.document) : 11;
            return mode < 11 ? String(N.sessionUserAgent(mode)) : N.userAgent;
        };
        Object.defineProperty(g, "navigator", { configurable: true, writable: true, value: {
            get userAgent() { return modeUserAgent(); },
            get appVersion() { return modeUserAgent().replace(/^Mozilla\//, ""); },
            appCodeName: "Mozilla",
            get appName() { return g.document && documentMode(g.document) < 11 ? "Microsoft Internet Explorer" : "Netscape"; },
            toString() { return g.document && documentMode(g.document) < 9 ? "[object]" : "[object Navigator]"; },
            language: N.language, languages: [N.language], cookieEnabled: true,
            platform: N.cpuClass === "x86" ? "Win32" : "Win64",
            get cpuClass() { return g.document && documentMode(g.document) < 9 ? N.cpuClass : undefined; }, appMinorVersion: "0", onLine: true,
            systemLanguage: N.systemLanguage, browserLanguage: N.browserLanguage, userLanguage: N.language, vendor: "", maxTouchPoints: 0, hardwareConcurrency: 4,
            sendBeacon: () => true, javaEnabled: () => false,
            plugins: Object.assign([], { refresh() {} }), mimeTypes: [],
        } });
        const storageEvent = (type, fields, kind = "StorageEvent") => {
            const event = new (engineClass(kind) || engineClass("Event"))(type, { bubbles: false, cancelable: false });
            fields = Object.assign({ srcElement: null }, fields);
            for (const key of Object.keys(fields))
                try { Object.defineProperty(event, key, { configurable: true, enumerable: true, writable: true, value: fields[key] }); } catch (e) {}
            if (kind === "StorageEvent")
                try { Object.defineProperty(event, Symbol.toStringTag, { configurable: true, value: "StorageEvent" }); } catch (e) {}
            return event;
        };
        /* a script reads the missing strings of the event as empty ones (documentmode.js), the host as null (events.c) */
        const changedEvent = (type, strings, url, storageArea) => {
            const event = storageEvent(type, { key: strings.key ?? "", oldValue: strings.oldValue ?? "", newValue: strings.newValue ?? "", url, storageArea });
            storageStrings.set(event, strings);
            return event;
        };
        const areaName = local => {
            const host = pageUrl.hostname.toLowerCase(), scheme = pageUrl.protocol === "https:" ? "http:" : pageUrl.protocol;
            return local ? "l|" + host : "s|" + scheme + "//" + host;
        };
        /* A frame takes the event as a message: before the timers of every window, the event of the top page among them */
        const fireStorage = (storageArea, key, oldValue, newValue, url, frame) => {
            const posted = frame && N.messagePosted && N.messageHandled;
            const fire = () => {
                if (!g.document)
                    return;
                const event = changedEvent("storage", { key, oldValue, newValue }, url, storageArea);
                if (documentMode(g.document) < 9) {
                    dispatchIE(g.document, event);
                    return;
                }
                dispatchIE(g, event);
                const fired = storageEvent("storage", { url, data: null, origin: null, source: null, srcElement: null }, "Event");
                try { Object.defineProperty(fired, Symbol.toStringTag, { configurable: true, value: "MSEventObj" }); } catch (e) {}
                try { Object.defineProperty(fired, "__lntWritableUrl", { configurable: true, value: true }); } catch (e) {}
                ieFired.add(fired);
                dispatchIE(g.document, fired);
            };
            if (!posted) {
                g.setTimeout(fire, 0);
                return;
            }
            N.messagePosted();
            addTimer(() => {
                N.messageHandled(1, 1);
                try { fire(); } finally { N.messageHandled(0, 0); }
            }, 0, [], false, true);
        };
        g.__lntStorageNotify = (local, area, key, oldValue, newValue, url, top) => {
            if (!g.document || area !== areaName(local) || (local && top))
                return;
            fireStorage(local ? g.localStorage : g.sessionStorage, key, oldValue, newValue, url, !top);
        };
        const storageChanged = (storageArea, local, key, oldValue, newValue) => {
            const url = rawHref(pageUrl.href.split("#")[0]), frame = ownerWindow(true) !== g;
            /* the window of the change hears of a localStorage change too, unless it is the top one */
            if (frame)
                fireStorage(storageArea, key, oldValue, newValue, url, true);
            try { N.external(OP.storageEvent, 0, "__lntStorageNotify(" + JSON.stringify([local, areaName(local), key, oldValue, newValue, url]).slice(1, -1) + ", "); } catch (e) {}
            if (!local) {
                if (!frame)
                    fireStorage(storageArea, key, oldValue, newValue, url, false);
                return;
            }
            g.setTimeout(() => {
                if (g.document)
                    dispatchIE(g.document, changedEvent("storagecommit", { key: null, oldValue: null, newValue: null }, url, storageArea));
            }, 0);
        };
        const store = local => {
            const area = () => {
                const host = pageUrl.hostname.toLowerCase(), scheme = pageUrl.protocol === "https:" ? "http:" : pageUrl.protocol;
                return local ? "l|" + host : "s|" + scheme + "//" + host;
            };
            const api = {
                getItem: k => N.storage(2, area(), String(k)),
                setItem: (k, v) => {
                    const old = N.storage(2, area(), String(k));
                    N.storage(3, area(), String(k), String(v));
                    storageChanged(storage, local, String(k), old, String(v));
                },
                removeItem: k => {
                    const old = N.storage(2, area(), String(k));
                    N.storage(4, area(), String(k));
                    if (old !== null)
                        storageChanged(storage, local, String(k), old, null);
                },
                clear: () => {
                    const count = N.storage(0, area());
                    N.storage(5, area());
                    if (local || count)
                        storageChanged(storage, local, null, null, null);
                },
                key: i => N.storage(1, area(), "", "", +i || 0), get length() { return N.storage(0, area()); },
                get remainingSpace() { return N.storage(6, area()); } };
            for (const name of Object.keys(api))
                Object.defineProperty(api, name, { enumerable: false });
            const item = k => typeof k === "string" && !k.startsWith("__lnt") && !(k in api) ? api.getItem(k) : null;
            const storage = new Proxy(api, {
                get: (t, k, r) => { const v = item(k); return v !== null ? v : Reflect.get(t, k, r); },
                set: (t, k, v, r) => { if (typeof k !== "string" || k in t) return Reflect.set(t, k, v, r); api.setItem(k, v); return true; },
                has: (t, k) => k in t || item(k) !== null,
                deleteProperty: (t, k) => {
                    if (typeof k !== "string" || k in t)
                        return Reflect.deleteProperty(t, k);
                    if (g.document && documentMode(g.document) < 8)
                        throw scriptError(g.TypeError, 0x1bd);
                    api.removeItem(k);
                    return true;
                },
                getOwnPropertyDescriptor: (t, k) => {
                    const own = Reflect.getOwnPropertyDescriptor(t, k), v = own ? null : item(k);
                    return own || (v !== null ? { value: v, writable: true, enumerable: true, configurable: true } : undefined);
                },
                ownKeys: t => {
                    const keys = [];
                    for (let i = 0, n = api.length; i < n; i++)
                        keys.push(String(api.key(i)));
                    return [...new Set([...keys, ...Reflect.ownKeys(t)])];
                },
            });
            return storage;
        };
        g.localStorage = store(true);
        g.sessionStorage = store(false);
        entries = [{ url: pageUrl.href, state: null }];
        index = 0;
        const traverse = delta => {
            const target = index + delta;
            if (!delta || target < 0 || target >= entries.length)
                return;
            if (!sameDocument(entries[target].url)) {
                index = target;
                N.navigate(entries[target].url, "GET", null, null);
                return;
            }
            const old = pageUrl.href;
            index = target;
            pageUrl = new URL(entries[target].url);
            const now = pageUrl.href, state = entries[target].state;
            g.setTimeout(() => {
                fireWindow("popstate", { state });
                if (old.split("#")[1] !== now.split("#")[1])
                    fireWindow("hashchange", { oldURL: old, newURL: now });
            }, 0);
        };
        const historyUrl = url => {
            const target = url == null ? pageUrl.href : resolve(url);
            return target && new URL(target).origin === pageUrl.origin ? target : null;
        };
        g.history = {
            get length() { return entries.length; },
            get state() { return entries[index].state; },
            scrollRestoration: "auto",
            pushState(state, title, url) { const target = historyUrl(url); if (target) moveTo(target, true, state); },
            replaceState(state, title, url) { const target = historyUrl(url); if (target) moveTo(target, false, state); },
            back() { traverse(-1); },
            forward() { traverse(1); },
            go(delta) { traverse(Math.trunc(+delta || 0)); },
        };
        g.screen = { width: N.screenWidth, height: N.screenHeight, availWidth: N.workWidth, availHeight: N.workHeight,
                     colorDepth: N.colorDepth, pixelDepth: N.colorDepth };
        g.innerWidth = N.viewportWidth; g.innerHeight = N.viewportHeight; g.outerWidth = N.viewportWidth; g.outerHeight = N.viewportHeight;
        g.devicePixelRatio = 1;
        for (const [name, axis] of [["pageXOffset", 0], ["scrollX", 0], ["pageYOffset", 1], ["scrollY", 1]])
            Object.defineProperty(g, name, { configurable: true, get: () => N.scroll()[axis], set: () => {} });
        const computedValue = (el, name) => {
            const own = (el && el.style && el.style.getPropertyValue) ? el.style.getPropertyValue(name) || "" : "";
            return el && el.nodeType === 1 && typeof name === "string" && styleBridge.covers(name) ? styleBridge.computed(el).getPropertyValue(name) || own : own;
        };
        const computedMember = (el, k) => {
            const value = (k === "color" && pageLinkColor(el)) ||
                (typeof k === "string" && computedValue(el, k.replace(/[A-Z]/g, c => "-" + c.toLowerCase()))) || (el && el.style && el.style[k]) || "";
            return k === "zIndex" && /^-?\d+$/.test(value) ? +value : value;
        };
        g.getComputedStyle = el => new Proxy({ getPropertyValue: name => computedValue(el, name) },
                                             { get: (t, k) => k === Symbol.toStringTag ? (documentMode(el && el.ownerDocument || g.document) >= 9 ? "CSSStyleDeclaration" : undefined)
                                                : k === "toString" && documentMode(el && el.ownerDocument || g.document) >= 9 ? () => "[object CSSStyleDeclaration]"
                                                : k in t ? t[k] : computedMember(el, k),
                                               set: (t, k, v) => {
                                                   if (documentMode(el && el.ownerDocument || g.document) >= 9 && (k in t || styleSetter(k)))
                                                       throw newDomException(7);
                                                   t[k] = v;
                                                   return true;
                                               },
                                               has: (t, k) => k in t || styleExposed(documentMode(el && el.ownerDocument || g.document), false).includes(k),
                                               ownKeys: () => [],
                                               getPrototypeOf: t => {
                                                   const ctor = ownClass("CSSStyleDeclaration");
                                                   return documentMode(el && el.ownerDocument || g.document) >= 9 && typeof ctor === "function" && ctor.prototype &&
                                                       typeof ctor.prototype === "object" ? ctor.prototype : Object.getPrototypeOf(t);
                                               },
                                               getOwnPropertyDescriptor: (t, k) => typeof k === "string" && (k.includes("-") || k === "float") &&
                                                   styleExposed(documentMode(el && el.ownerDocument || g.document), false).includes(k)
                                                   ? { configurable: true, enumerable: true, writable: true, value: computedMember(el, k) } : undefined });
        /* The Media Queries grammar of the W3C with the features and the text form of Windows 11, mode 11 */
        const MEDIA_TYPES = ["all", "screen", "print", "tv", "handheld", "aural", "braille", "embossed", "projection", "tty"];
        /* vw, vh and vmin are read but have no value here, so they never match */
        const MEDIA_LENGTHS = { px: 1, cm: 96 / 2.54, mm: 96 / 25.4, in: 96, pt: 96 / 72, pc: 16, em: 16, rem: 16, ex: 8, ch: 8, vw: null, vh: null, vmin: null };
        /* the order Windows 11 writes the expressions of one query in, whatever the order given */
        const MEDIA_ORDER = ["orientation", "max-width", "min-width", "max-height", "min-height", "width", "height", "device-width", "device-height",
                             "aspect-ratio", "device-aspect-ratio", "color", "color-index", "monochrome", "resolution", "grid"];
        const MEDIA_FEATURES = ["width", "height", "device-width", "device-height", "aspect-ratio", "device-aspect-ratio",
                                "orientation", "color", "color-index", "monochrome", "grid", "resolution"];
        const mediaIdent = token => typeof token === "string" && /^[a-z][a-z0-9\-]*$/.test(token);
        const mediaTokens = text => {
            const tokens = [];
            let i = 0;
            while (i < text.length) {
                if (/\s/.test(text[i])) { i++; continue; }
                const m = /^(?:([+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)([a-zA-Z%]*)|[a-zA-Z][a-zA-Z0-9\-]*|[():,\/])/.exec(text.slice(i));
                if (!m)
                    return null;
                /* a percent is a pixel; an upper-case AND is kept apart from the lower-case one */
                tokens.push(m[1] !== undefined ? { n: parseFloat(m[1]), unit: m[2] === "%" ? "px" : m[2].toLowerCase() } :
                            m[0] !== "and" && m[0].toLowerCase() === "and" ? "AND" : m[0].toLowerCase());
                i += m[0].length;
            }
            return tokens;
        };
        /* null when the query is not written by the grammar */
        const mediaQuery = text => {
            const tokens = mediaTokens(text);
            if (!tokens)
                return null;
            let i = 0, typed = false, token;
            const query = { only: false, not: false, type: "all", tests: [] };
            if (tokens[i] === "not") { query.not = true; i++; }
            else if (tokens[i] === "only") { query.only = true; i++; }
            if (mediaIdent(tokens[i])) {
                query.type = tokens[i++];
                typed = true;
            } else if (query.only || query.not)
                return null;
            while (i < tokens.length) {
                /* the and after a type may be written in any case; the one between two expressions only as "and" */
                const afterType = typed && query.tests.length === 0;
                if (typed && tokens[i++] !== "and" && !(afterType && tokens[i - 1] === "AND"))
                    return null;
                if (tokens[i++] !== "(" || !mediaIdent(token = tokens[i++]))
                    return null;
                const test = { name: token, value: null };
                if (tokens[i] === ":") {
                    i++;
                    const first = tokens[i++];
                    if (mediaIdent(first))
                        test.value = first;
                    else if (first && typeof first.n === "number") {
                        if (tokens[i] === "/") {
                            i++;
                            if (!tokens[i] || typeof tokens[i].n !== "number" || tokens[i].unit)
                                return null;
                            test.value = { n: first.n, d: tokens[i++].n };
                        } else
                            test.value = first;
                    } else
                        return null;
                }
                if (tokens[i++] !== ")")
                    return null;
                query.tests.push(test);
                typed = true;
            }
            return query;
        };
        const mediaPrefix = test => /^(min|max)-(.+)$/.exec(test.name);
        const mediaValid = test => {
            const m = mediaPrefix(test), name = m ? m[2] : test.name, v = test.value;
            if (!MEDIA_FEATURES.includes(name) || (m && name === "orientation"))
                return false;
            if (v === null)
                return true;
            if (typeof v === "string")
                return !m && name === "orientation" && (v === "portrait" || v === "landscape");
            if (v.d !== undefined)
                return (name === "aspect-ratio" || name === "device-aspect-ratio") && v.n >= 0 && v.d > 0;
            if (name === "resolution")
                return v.unit === "dpi" || v.unit === "dpcm";
            if (name === "color" || name === "color-index" || name === "monochrome" || name === "grid")
                return v.unit === "" && v.n >= 0 && v.n === Math.floor(v.n);
            return v.unit in MEDIA_LENGTHS && v.n >= 0;
        };
        const mediaValueText = value => typeof value === "string" ? value : value.d !== undefined ? value.n + " / " + value.d : value.n + value.unit;
        const mediaText = query => {
            if (!query || !query.tests.every(mediaValid))
                return "not all";
            if (!MEDIA_TYPES.includes(query.type))
                return "unknown";
            /* of one feature given twice the last stays, and the rest follow the order of Windows 11 */
            const tests = [];
            for (const test of query.tests) {
                const earlier = tests.findIndex(seen => seen.name === test.name);
                if (earlier >= 0)
                    tests.splice(earlier, 1);
                tests.push(test);
            }
            tests.sort((a, b) => MEDIA_ORDER.indexOf(a.name) - MEDIA_ORDER.indexOf(b.name));
            return (query.only ? "only " : query.not ? "not " : "") + query.type + tests.map(test => " and (" + test.name + (test.value !== null ? ":" + mediaValueText(test.value) : "") + ")").join("");
        };
        /* whether an expression holds; null when it has no value here, as a length in vh has not */
        const mediaTest = test => {
            const m = mediaPrefix(test), name = m ? m[2] : test.name, bound = m ? m[1] : "", v = test.value;
            if (name === "orientation")
                return v === null || v === (g.innerHeight >= g.innerWidth ? "portrait" : "landscape");
            if (name === "aspect-ratio" || name === "device-aspect-ratio") {
                if (v === null)
                    return true;
                const ratio = (name === "aspect-ratio" ? g.innerWidth : g.screen.width) / (name === "aspect-ratio" ? g.innerHeight : g.screen.height), want = v.n / v.d;
                return bound === "min" ? ratio >= want : bound === "max" ? ratio <= want : ratio === want;
            }
            const current = ({ width: g.innerWidth, height: g.innerHeight, "device-width": g.screen.width, "device-height": g.screen.height,
                               color: Math.min(8, Math.floor(g.screen.colorDepth / 3)), "color-index": 0, monochrome: 0, grid: 0, resolution: 96 * g.devicePixelRatio })[name];
            if (v === null)
                return current > 0;
            const scale = name === "resolution" || v.unit === "" ? 1 : MEDIA_LENGTHS[v.unit];
            if (scale === null || scale === undefined)
                return null;
            const want = name === "resolution" ? (v.unit === "dpi" ? v.n : v.n * 2.54) : v.n * scale;
            return bound === "min" ? current >= want : bound === "max" ? current <= want : current === want;
        };
        const mediaMatches = query => {
            if (!query || !query.tests.every(mediaValid) || !MEDIA_TYPES.includes(query.type) || (query.type !== "all" && query.type !== "screen"))
                return false;
            const yes = query.tests.every(test => mediaTest(test) === true);
            return query.not ? !yes : yes;
        };
        mediaHolds = text => String(text).split(",").some(part => mediaMatches(mediaQuery(part.trim())));
        const mediaLists = new Set(), mediaListeners = new WeakMap(), mediaStates = new WeakMap();
        const mediaReport = list => {
            const state = mediaStates.get(list);
            const matches = state.queries.some(mediaMatches);
            if (matches === state.matches)
                return;
            state.matches = matches;
            for (const listener of mediaListeners.get(list) || [])
                if (typeof listener === "function")
                    listener.call(g, list);
        };
        const mediaRefuse = message => {
            const error = new g.TypeError(message);
            errorNumbers.set(error, 0x8000ffff | 0);
            return error;
        };
        const mediaPrototype = () => {
            const ctor = ownClass("MediaQueryList");
            return typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object" ? ctor.prototype : null;
        };
        /* On the prototype a value of the type unknown, with any other object an error (Windows 11, mode 11) */
        const mediaRead = (self, read) => {
            const state = mediaStates.get(self);
            if (state)
                return read(state);
            const error = mediaRefuse("Invalid calling object");
            if (self !== null && self === mediaPrototype())
                N.typeofUnknown(error);
            throw error;
        };
        /* the members of MediaQueryList.prototype: the two accessors and the two methods, and nothing else */
        const mediaMembers = {
            matches: { configurable: true, enumerable: true, get() { return mediaRead(this, state => state.queries.some(mediaMatches)); } },
            media: { configurable: true, enumerable: true, get() { return mediaRead(this, state => state.text); } },
            addListener: { configurable: true, writable: true, enumerable: true, value(listener) {
                if (arguments.length < 1)
                    throw mediaRefuse("Argument not optional");
                const listeners = mediaListeners.get(this);
                if (listeners && !listeners.includes(listener))
                    listeners.push(listener);
                return undefined;
            } },
            removeListener: { configurable: true, writable: true, enumerable: true, value(listener) {
                if (arguments.length < 1)
                    throw mediaRefuse("Argument not optional");
                const listeners = mediaListeners.get(this), at = listeners ? listeners.indexOf(listener) : -1;
                if (at >= 0)
                    listeners.splice(at, 1);
                return undefined;
            } }
        };
        g.matchMedia = function (q) {
            /* An empty query is refused; undefined, true and false make the list "unknown" (Windows 11, mode 11) */
            if (arguments.length < 1)
                throw mediaRefuse("Argument not optional");
            if (this !== g && this !== g.window && (this === null || this === undefined || !Object.prototype.isPrototypeOf.call(g, this)))
                throw mediaRefuse("Invalid calling object");
            if (q !== null && q !== undefined && typeof q !== "boolean" && String(q).trim() === "") {
                const error = new g.Error("Invalid argument.");
                errorNumbers.set(error, 0x80070057 | 0);
                throw error;
            }
            const parts = q === null || q === undefined || typeof q === "boolean" ? [] : String(q).split(",").map(part => part.trim()).filter(part => part !== "");
            const queries = parts.map(part => mediaQuery(part));
            const state = { queries, text: queries.length ? queries.map(mediaText).join(", ") : "unknown" };
            state.matches = queries.some(mediaMatches);
            const proto = mediaPrototype();
            const list = proto ? Object.create(proto) : {};
            Object.defineProperties(proto || list, mediaMembers);
            mediaStates.set(list, state);
            mediaListeners.set(list, []);
            if (queries.length)
                mediaLists.add(list);
            return list;
        };
        mediaResize = () => {
            for (const list of mediaLists)
                mediaReport(list);
        };
        const scrollPair = (x, y) => x !== null && typeof x === "object" ? [x.left, x.top] : [x, y];
        g.scrollTo = g.scroll = (x, y) => {
            const [left, top] = scrollPair(x, y), [cx, cy] = N.scroll();
            N.scroll(left === undefined ? cx : +left || 0, top === undefined ? cy : +top || 0);
        };
        g.scrollBy = (x, y) => {
            const [left, top] = scrollPair(x, y), [cx, cy] = N.scroll();
            N.scroll(cx + (+left || 0), cy + (+top || 0));
        };
        g.focus = g.blur = () => {};
        g.alert = () => {};
        g.confirm = message => !!N.dialog("confirm", message === undefined ? "" : String(message), null);
        g.prompt = (message, initial) => N.dialog("prompt", message === undefined ? "" : String(message),
                                                  initial === undefined || initial === null ? null : String(initial));
        g.open = href => { go(href); return null; };
        g.close = () => { if (loadInfo.dialog) N.close(); };
        g.showModalDialog = showModalDialog;
        if (loadInfo.dialog) {
            g.dialogArguments = loadInfo.dialogArguments;
            g.returnValue = undefined;
        }
        g.print = () => {};
        g.postMessage = (message, targetOrigin) => postWindowMessage(message, targetOrigin, g, ownOrigin());
        g.execScript = (code, language) => {
            const name = language === undefined || language === null ? "" : String(language).trim();
            if (name && !/^(javascript|jscript|ecmascript|livescript)[\d.]*$/i.test(name))
                runForeign(0, name, String(code), 0);
            else
                (0, eval)(String(code));
            return undefined;
        };
        windowEvents = { addEventListener: (...a) => window.addEventListener(...a),
                         removeEventListener: (...a) => window.removeEventListener(...a),
                         dispatchEvent: e => window.dispatchEvent(e) };
        /* the DOM dispatches the events of the window on a target object of its own: that object is the window for the host */
        const probeTarget = function () { windowTargets.add(this); windowTarget = this; };
        window.addEventListener("__lntTargetProbe", probeTarget);
        window.dispatchEvent(new (engineClass("Event"))("__lntTargetProbe"));
        window.removeEventListener("__lntTargetProbe", probeTarget);
        g.addEventListener = (...a) => window.addEventListener(...a);
        g.removeEventListener = (...a) => window.removeEventListener(...a);
        g.dispatchEvent = e => window.dispatchEvent(e);
        g.CSS = { supports: () => false, escape: s => String(s).replace(/[^\w-]/g, c => "\\" + c) };
        let pageRandomValues;
        g.crypto = { getRandomValues: a => {
                         const kind = [Int8Array, Uint8Array, Uint8ClampedArray, Int16Array, Uint16Array, Int32Array, Uint32Array,
                                       Float32Array, Float64Array].findIndex(C => a instanceof C);
                         if (kind < 0) {
                             const error = new g.Error();
                             errorNumbers.set(error, 0x80070057 | 0);
                             throw error;
                         }
                         if (kind >= 7)
                             throw newDomException(17);
                         if (a.byteLength > 65536)
                             throw newDomException(22);
                         new Uint8Array(a.buffer, a.byteOffset, a.byteLength).set(new Uint8Array(N.random(a.byteLength)));
                         return a;
                     } };
        g.toStaticHTML = html => staticMarkup(html);
        const start = loadTime = Date.now();
        /* toString is the object's own member, but not one that Object.keys lists: on Windows 11 neither object has an own enumerable member */
        const timing = {};
        Object.defineProperty(timing, "toString", { configurable: true, writable: true, value: () => "[object PerformanceTiming]" });
        for (const name of ["navigationStart", "unloadEventStart", "unloadEventEnd", "redirectStart", "redirectEnd", "fetchStart",
                            "domainLookupStart", "domainLookupEnd", "connectStart", "connectEnd", "requestStart", "responseStart",
                            "responseEnd", "domLoading", "domInteractive", "domContentLoadedEventStart", "domContentLoadedEventEnd",
                            "domComplete", "loadEventStart", "loadEventEnd", "msFirstPaint"])
            timing[name] = 0;
        for (const name of ["navigationStart", "fetchStart", "domainLookupStart", "domainLookupEnd", "connectStart", "connectEnd",
                            "requestStart", "responseStart", "responseEnd", "domLoading"])
            timing[name] = start;
        const navigation = { type: Number(loadInfo.navigationType) || 0, redirectCount: 0 };
        Object.defineProperty(navigation, "toString", { configurable: true, writable: true, value: () => "[object PerformanceNavigation]" });
        Object.defineProperty(g, "performance", { configurable: true, enumerable: true, writable: true,
            value: { now: () => Date.now() - start, timing, navigation, mark() {}, measure() {}, getEntriesByName: () => [],
                     toString: () => "[object Performance]" } });
        g.__lntTiming = state => {
            const now = Date.now();
            if (state === "interactive" && !timing.domInteractive)
                timing.domInteractive = timing.domContentLoadedEventStart = timing.domContentLoadedEventEnd = now;
            else if (state === "complete" && !timing.domComplete)
                timing.domComplete = timing.loadEventStart = timing.loadEventEnd = timing.msFirstPaint = now;
        };

        const E = window.Element && window.Element.prototype;
        if (E) {
            const hostProto = (o, name) => {
                const ctor = g.document && documentMode(g.document) >= 9 && ownClass(name);
                if (typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object")
                    Object.setPrototypeOf(o, ctor.prototype);
                return o;
            };
            const legacyRect = (el, r) => {
                if (r && typeof r === "object" && documentMode(el.ownerDocument || g.document) < 9) {
                    delete r.width;
                    delete r.height;
                }
                return r;
            };
            /* FIXME: transforms are not applied */
            const clientRects = (el, whole) => {
                const scroll = N.measure(), box = boxOf(el);
                if (!box)
                    return [];
                const parts = whole || !box[12].length ? box.slice(0, 4) : box[12], rects = [];
                for (let i = 0; i < parts.length; i += 4) {
                    const [x, y, width, height] = [parts[i] - (box[11] ? 0 : scroll[0]), parts[i + 1] - (box[11] ? 0 : scroll[1]), parts[i + 2], parts[i + 3]];
                    rects.push(legacyRect(el, hostProto({ x, y, top: y, left: x, right: x + width, bottom: y + height, width, height }, "ClientRect")));
                }
                return rects;
            };
            E.getBoundingClientRect = ({ getBoundingClientRect() {
                return clientRects(this, true)[0] ||
                       legacyRect(this, hostProto({ x: 0, y: 0, top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 }, "ClientRect"));
            } }).getBoundingClientRect;
            if (!E.getClientRects) E.getClientRects = function () {
                const rects = clientRects(this, false), item = i => rects[+i || 0] || null;
                if (documentMode(this.ownerDocument || g.document) >= 9) {
                    const list = hostProto(rects.slice(), "ClientRectList");
                    if (typeof list.item !== "function")
                        Object.defineProperty(list, "item", { configurable: true, writable: true, value: item });
                    return list;
                }
                return tagged(Object.assign({ length: rects.length, item }, rects), "IHTMLRectCollection");
            };
            E.scrollIntoView = function (...how) { scrollToElement(this, how[0]); };
            let focused = null, focusAway = false;
            const focusEvents = (el, gained, related) => {
                for (const type of browserPage ? gained ? ["focus", "focusin"] : ["blur", "focusout"]
                                               : gained ? ["focusin", "focus"] : ["focusout", "blur"]) {
                    if (!browserPage) {
                        dispatchIE(el, ieEvent(type, {}));
                        continue;
                    }
                    const event = new g.FocusEvent(type, { bubbles: /(in|out)$/.test(type), composed: true, relatedTarget: related });
                    eventState(event).trusted = true;
                    dispatchIE(el, event);
                }
            };
            const canFocus = el => el.matches("input:not([type=hidden]),select,textarea,button") ? !el.disabled
                : el.matches("a[href],area[href],iframe,summary,[tabindex],[contenteditable]:not([contenteditable=false])");
            const leaveFocus = related => {
                const last = focused, told = focusAway;
                focused = null;
                focusAway = false;
                if (last && !told)
                    focusEvents(last, false, related);
                return last;
            };
            E.focus = function () {
                if (focused === this || (browserPage && !canFocus(this)))
                    return;
                const last = leaveFocus(this);
                if (focused)
                    return;
                focused = this;
                focusEvents(this, true, last);
            };
            E.blur = function () {
                if (focused === this)
                    leaveFocus(null);
            };
            fieldFocus = (el, gained, away) => {
                if (focused !== el || (gained ? !focusAway : !away))
                    return gained ? el.focus() : el.blur();
                if (gained !== focusAway)
                    return;
                focusAway = !gained;
                focusEvents(el, gained, null);
            };
            try {
                Object.defineProperty(document, "activeElement", { configurable: true,
                    get: () => focused && focused.isConnected ? focused : document.body || null });
            } catch (e) {}
            for (const name of ["querySelector", "querySelectorAll", "matches", "closest"]) {
                const original = E[name];
                if (original) E[name] = function (selector) {
                    if (globalThis.__lntCheckSelector)
                        globalThis.__lntCheckSelector(this, String(selector));
                    try { return name === "querySelectorAll" ? staticNodeList(original.call(this, String(selector))) : original.call(this, String(selector)); }
                    catch (e) { if (globalThis.__lntSelectorError) globalThis.__lntSelectorError(this, e); throw e; }
                };
            }
            if (!elementMatches)
                elementMatches = E.matches;
        }
        for (const name of ["querySelector", "querySelectorAll"]) {
            const original = document[name];
            if (original) document[name] = function (selector) {
                if (globalThis.__lntCheckSelector)
                    globalThis.__lntCheckSelector(this, String(selector));
                try { return name === "querySelectorAll" ? staticNodeList(original.call(this, String(selector))) : original.call(this, String(selector)); }
                catch (e) { if (globalThis.__lntSelectorError) globalThis.__lntSelectorError(this, e); throw e; }
            };
        }
        for (const owner of [E, document]) {
            const original = owner && owner.getElementsByTagName;
            if (original) {
                owner.getElementsByTagName = function (name) {
                    return String(name) === "*" ? this.querySelectorAll("*") : original.call(this, name);
                };
            }
        }
        let T = window.EventTarget && window.EventTarget.prototype;
        for (let p = Object.getPrototypeOf(document); !T && p; p = Object.getPrototypeOf(p))
            if (Object.prototype.hasOwnProperty.call(p, "addEventListener"))
                T = p;
        if (T && !listenerSetup.has(T)) {
            listenerSetup.add(T);
            T.addEventListener = function (type, listener, options) {
                if (!browserPage || options === null || typeof options !== "object") {
                    addListener(this, type, listener, !!options);
                    return;
                }
                const signal = options.signal;
                if (signal && signal.aborted)
                    return;
                addListener(this, type, listener, !!options.capture, !!options.once);
                if (signal)
                    signal.addEventListener("abort", () => removeListener(this, type, listener, !!options.capture));
            };
            T.removeEventListener = function (type, listener, options) {
                const capture = browserPage && options !== null && typeof options === "object" ? options.capture : options;
                removeListener(this, type, listener, !!capture);
            };
            T.dispatchEvent = function (event) { return dispatchTo(this, event); };
        }
        if (T && windowTarget)
            for (const name of ["addEventListener", "removeEventListener", "dispatchEvent"])
                windowTarget[name] = T[name].bind(windowTarget);
        if (T && !T.attachEvent) {
            Object.defineProperty(T, "attachEvent", { configurable: true, writable: true, value: attachEvent });
            Object.defineProperty(T, "detachEvent", { configurable: true, writable: true, value: detachEvent });
        }
        g.attachEvent = function (type, handler) { return attachEvent.call(g, type, handler); };
        g.detachEvent = function (type, handler) { detachEvent.call(g, type, handler); };
        windowAttach = g.attachEvent;
        windowDetach = g.detachEvent;
        handlerAccessors(g, WINDOW_EVENTS, g);
        for (const type of WINDOW_EVENTS)
            hubFor(g, type, true);
        handlerAccessors(document, Object.keys(EVENTS), null);
        if (window.HTMLElement && window.HTMLElement.prototype)
            handlerAccessors(window.HTMLElement.prototype, Object.keys(EVENTS), null);
        const H = window.HTMLElement && window.HTMLElement.prototype;
        if (H) {
            for (const [name, field] of [["offsetWidth", "width"], ["offsetHeight", "height"], ["offsetTop", "top"],
                                         ["offsetLeft", "left"], ["offsetParent", "parent"]])
                Object.defineProperty(H, name, { configurable: true, get() { return layoutOf(this)[field]; } });
            const scroller = el => el.ownerDocument === document && el === (documentMode(document) > 5 ? document.documentElement : document.body);
            const measured = (el, index) => {
                N.measure();
                const box = boxOf(el);
                return box ? Math.round(box[index]) : 0;
            };
            for (const [name, index] of [["clientLeft", 19], ["clientTop", 20]])
                Object.defineProperty(H, name, { configurable: true, get() { return scroller(this) ? 0 : measured(this, index); } });
            for (const [name, index, view] of [["clientWidth", 13, "innerWidth"], ["clientHeight", 14, "innerHeight"]])
                Object.defineProperty(H, name, { configurable: true, get() { return scroller(this) ? g[view] : measured(this, index); } });
            for (const [name, index, field, view] of [["scrollWidth", 15, "width", "innerWidth"], ["scrollHeight", 16, "height", "innerHeight"]])
                Object.defineProperty(H, name, { configurable: true, get() {
                    return scroller(this) ? Math.max(layoutOf(document.documentElement)[field], g[view]) : measured(this, index);
                } });
            const scrolledTo = el => scroller(el) ? N.scroll() : [measured(el, 17), measured(el, 18)];
            const scrollElement = (el, left, top) => {
                if (scroller(el))
                    N.scroll(left, top);
                else if (lntIds.has(el))
                    N.scroll(left, top, lntIds.get(el));
            };
            const whole = v => Number.isFinite(v = +v) ? Math.round(v) : 0;
            for (const [name, axis] of [["scrollLeft", 0], ["scrollTop", 1]])
                Object.defineProperty(H, name, { configurable: true, get() { return scrolledTo(this)[axis]; }, set(v) {
                    const at = scrolledTo(this);
                    at[axis] = whole(v);
                    scrollElement(this, at[0], at[1]);
                } });
            E.scroll = E.scrollTo = function (...where) {
                const [left, top] = scrollPair(...where), at = scrolledTo(this);
                scrollElement(this, left === undefined ? at[0] : whole(left), top === undefined ? at[1] : whole(top));
            };
            E.scrollBy = function (...where) {
                const [left, top] = scrollPair(...where), at = scrolledTo(this);
                scrollElement(this, at[0] + whole(left), at[1] + whole(top));
            };
        }

        const valid = el => {
            if (el.disabled || el.type === "hidden" || el.localName === "button")
                return true;
            if (el.hasAttribute("required")) {
                if (el.type === "checkbox" || el.type === "radio") { if (!el.checked) return false; }
                else if (!String(el.value ?? "").length) return false;
            }
            if (el.type === "email" && el.value && !/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(el.value))
                return false;
            if (el.hasAttribute("pattern") && el.value) {
                try { if (!new RegExp("^(?:" + el.getAttribute("pattern") + ")$").test(el.value)) return false; } catch (e) {}
            }
            /* HTML constraint validation: an empty value is neither below the minimum nor over the maximum */
            if (el.type === "number" || el.type === "range") {
                const text = String(el.value ?? ""), value = Number(text), bound = name => { const a = el.getAttribute(name); return a ? Number(a) : NaN; };
                if (text && !isNaN(value) && (!isNaN(bound("min")) && value < bound("min") || !isNaN(bound("max")) && value > bound("max")))
                    return false;
            }
            return !el.__lntCustomError;
        };
        const controls = form => [...form.querySelectorAll("input,select,textarea,button")];
        if (H) {
            /* a control that is not valid is told so by an event, cancelable and bubbling, as the form of it */
            const tellInvalid = failing => {
                for (const el of failing)
                    dispatchIE(el, ieEvent("invalid", {}));
                return !failing.length;
            };
            H.checkValidity = function () { return this.localName === "form" ? tellInvalid(controls(this).filter(el => !valid(el))) : tellInvalid(valid(this) ? [] : [this]); };
            H.reportValidity = H.checkValidity;
            H.setCustomValidity = function (message) { this.__lntCustomError = !!message; };
            Object.defineProperty(H, "validity", { configurable: true, get() { const ok = valid(this); return { valid: ok, valueMissing: !ok }; } });
            Object.defineProperty(H, "willValidate", { configurable: true, get() { return true; } });
            H.click = function () { activate(this); };
            if (E) {
                H.focus = E.focus;
                H.blur = E.blur;
            }
            H.submit = function () { if (this.localName === "form") send(this, null); };
            H.requestSubmit = function (submitter) { if (this.localName === "form") submitForm(this, submitter || null); };
            keepDefaultsOn("textarea", "value", () => null);
            keepDefaultsOn("option", "selected", option => option.closest("select"));
            keepDefaultsOn("input", "checked", () => null);
            H.reset = function () { if (this.localName === "form") resetForm(this); };
            const F = Object.getPrototypeOf(document.createElement("form"));
            const attr = (name, read) => Object.defineProperty(F, name, { configurable: true,
                get() { return read(this.getAttribute(name), this); }, set(v) { this.setAttribute(name, String(v)); } });
            attr("method", v => (v || "").toLowerCase() === "post" ? "post" : "get");
            attr("action", v => v === null ? pageUrl.href : (resolve(v) || v));
            attr("enctype", v => /^(multipart\/form-data|text\/plain)$/i.test(v || "") ? v.toLowerCase() : "application/x-www-form-urlencoded");
            attr("target", v => v || "");
            attr("name", v => v || "");
        }
        for (const form of document.querySelectorAll("form"))
            Object.defineProperty(form, "elements", { configurable: true, get() { return controls(this); } });

        const animated = new WeakMap();
        let matchedText = null, matchedRules = null;
        const animationMatcher = () => {
            const text = activeSheets(document).filter(el => !unloadedSheets.has(el)).map(sheetSource).join("\n").replace(/\/\*[^]*?\*\//g, "");
            if (text !== matchedText) {
                matchedText = text;
                matchedRules = parseAnimations(text);
            }
            return matchedRules;
        };
        const parseAnimations = text => {
            if (!/@keyframes/i.test(text)) return () => null;
            const frames = new Set();
            let m;
            for (const kf = /@keyframes\s+([\w-]+)\s*\{/gi; (m = kf.exec(text));) frames.add(m[1]);
            const rules = [];
            for (const rule = /([^{}]+)\{([^{}]*)\}/g; (m = rule.exec(text));) {
                const decl = m[2];
                let name = /animation-name\s*:\s*([\w-]+)/i.exec(decl), time = /animation-duration\s*:\s*([\d.]+)(m?s)/i.exec(decl);
                const short = /animation\s*:\s*([^;]+)/i.exec(decl);
                if (short) {
                    const tokens = short[1].trim().split(/\s+/);
                    if (!name) { const t = tokens.find(t => frames.has(t)); if (t) name = [null, t]; }
                    if (!time) { const t = tokens.map(t => /^([\d.]+)(m?s)$/.exec(t)).find(Boolean); if (t) time = t; }
                }
                if (name || time)
                    rules.push({ selector: m[1].trim(), name: name?.[1], ms: time && parseFloat(time[1]) * (time[2] === "s" ? 1000 : 1) });
            }
            return el => {
                let name, ms = 0;
                for (const rule of rules) {
                    try {
                        if (!elementMatches.call(el, rule.selector)) continue;
                    } catch (e) { continue; }
                    name = rule.name ?? name;
                    ms = rule.ms ?? ms;
                }
                return name && frames.has(name) && ms > 0 ? { name, ms } : null;
            };
        };
        const animationEvent = (el, type, name) => {
            const event = new (engineClass("Event"))(type, { bubbles: true, cancelable: false });
            try { Object.defineProperty(event, "animationName", { configurable: true, value: name }); } catch (e) {}
            try { Object.defineProperty(event, "srcElement", { configurable: true, enumerable: true, get: () => sources.has(event) ? sources.get(event) : el }); } catch (e) {}
            dispatchIE(el, event);
        };
        const updateAnimation = (el, anim) => {
            if (!anim) { animated.delete(el); return; }
            if (animated.get(el) === anim.name) return;
            animated.set(el, anim.name);
            g.setTimeout(() => {
                if (animated.get(el) !== anim.name) return;
                animationEvent(el, "animationstart", anim.name);
                g.setTimeout(() => { if (animated.get(el) === anim.name) animationEvent(el, "animationend", anim.name); }, anim.ms);
            }, 0);
        };
        renderObserverClass = window.MutationObserver || null;
        if (window.MutationObserver) {
            try {
                new window.MutationObserver(records => {
                    let match;
                    const checkAnimation = el => {
                        if (!el || el.nodeType !== 1 || !el.isConnected) return;
                        if (!match) match = animationMatcher();
                        updateAnimation(el, match(el));
                    };
                    for (const r of records) {
                        if (r.type === "attributes") { if (r.attributeName === "class" || r.attributeName === "style") checkAnimation(r.target); }
                        else for (const n of r.addedNodes || []) {
                            checkAnimation(n);
                            if (n.querySelectorAll) for (const c of n.querySelectorAll("[class]")) checkAnimation(c);
                        }
                    }
                }).observe(document, { attributes: true, childList: true, subtree: true });
            } catch (e) {}
        }
        for (const name of ["Document", "XMLDocument"]) {
            try { if (window[name] !== undefined && g[name] === undefined) g[name] = window[name]; } catch (e) {}
        }
        if (g.XMLDocument === undefined) {
            try { g.XMLDocument = new window.DOMParser().parseFromString("<a/>", "text/xml").constructor; } catch (e) {}
        }
        let xhrSends = 0;
        const xhrPending = new Map(), xhrBytes = new WeakMap(), requestParts = new Map();
        g.__lntRequestDone = (id, result) => {
            const done = xhrPending.get(id);
            if (!done) return;
            xhrPending.delete(id);
            done(result);
        };
        g.__lntRequestPart = (id, part) => {
            const take = requestParts.get(id);
            if (typeof part === "boolean") requestParts.delete(id);
            if (take) take(part);
        };
        inBackground = (start, done) => {
            const id = ++xhrSends;
            xhrPending.set(id, done);
            if (start(id) === true)
                return true;
            xhrPending.delete(id);
            return false;
        };
        const xhrMode = () => +(g.document && g.document.documentMode) || 11;
        const xhrStateError = () => { const e = new Error("InvalidStateError"); e.name = "InvalidStateError"; return e; };
        const XHR_TYPES = ["", "text", "document", "arraybuffer", "blob", "ms-stream"];
        const XHR_PROGRESS = ["loadstart", "progress", "load", "loadend", "abort", "error", "timeout"];
        const xhrInternal = {
        _state(n) { this.readyState = n; xhrInternal._emit.call(this, "readystatechange"); },
        _emit(type, loaded, total) {
            const progress = XHR_PROGRESS.includes(type);
            const event = { type, target: this, currentTarget: this, srcElement: this };
            if (progress && xhrMode() >= 10) {
                const known = typeof total === "number";
                Object.assign(event, { lengthComputable: known, loaded: loaded || 0, total: known ? total : 18446744073709552000,
                                       initProgressEvent() {} });
                Object.defineProperty(event, Symbol.toStringTag, { value: "ProgressEvent" });
            } else
                Object.defineProperty(event, Symbol.toStringTag, { value: "Event" });
            try { if (typeof this["on" + type] === "function") this["on" + type](event); } catch (e) { N.report("xhr " + type + ": " + e); }
            for (const fn of this._listeners[type] || []) { try { fn.call(this, event); } catch (e) { N.report("xhr " + type + ": " + e); } }
        },
        _sendBody(body = null) {
                const token = ++xhrSends;
                this._send = token;
                const live = () => this._send === token;
                const finish = result => {
                    if (!live()) return;
                    if (!result) {
                        this._send = 0;
                        xhrInternal._state.call(this, 4); xhrInternal._emit.call(this, "error"); xhrInternal._emit.call(this, "loadend");
                        return;
                    }
                    const raw = String(result.headers || "");
                    const statusLine = /^HTTP\/\S+\s+\d+\s*([^\r\n]*)\r?\n/i.exec(raw);
                    this.status = result.status;
                    this.statusText = statusLine ? statusLine[1] : (result.status === 200 ? "OK" : String(result.status));
                    this._responseHeaders = (statusLine ? raw.slice(statusLine[0].length) : raw).replace(/(\r?\n)+$/, "\r\n");
                    this.responseURL = this.url;
                    if (xhrMode() < 10 || this.async) xhrInternal._state.call(this, 2);
                    if (!live()) return;
                    const text = String(result.body);
                    this._body = text;
                    this.responseText = text;
                    if (browserPage) xhrBytes.set(this, result.bytes);
                    if (xhrMode() < 10 || this.async) xhrInternal._state.call(this, 3);
                    if (!live()) return;
                    const type = this._mime !== null ? this._mime : this.getResponseHeader("Content-Type");
                    this.responseXML = xhrInternal._parseXml.call(this, text, type === null ? null : type.split(";")[0].trim());
                    this._send = 0;
                    xhrInternal._state.call(this, 4);
                    const size = browserPage && result.bytes ? result.bytes.byteLength : text.length;
                    xhrInternal._emit.call(this, "load", size, size); xhrInternal._emit.call(this, "loadend", size, size);
                };
                const binary = browserPage && ArrayBuffer.isView(body);
                if (body != null && !binary && !this._headers.some(h => /^content-type:/i.test(h)))
                    this._headers.push("Content-Type: text/plain;charset=UTF-8");
                const headers = this._headers.join("\r\n"), data = body == null ? null : binary ? body : String(body);
                if (xhrMode() < 10) xhrInternal._state.call(this, 1);
                xhrInternal._emit.call(this, "loadstart");
                if (!live()) return;
                if (!this.async) {
                    finish(this.url ? N.request(this.method, this.url, headers, data) : null);
                    return;
                }
                xhrPending.set(token, finish);
                if (!this.url || N.request(this.method, this.url, headers, data, token) !== true) {
                    xhrPending.delete(token);
                    g.setTimeout(() => finish(null), 0);
                }
                if (this.timeout > 0) {
                    g.setTimeout(() => {
                        if (!live()) return;
                        this._send = 0;
                        xhrPending.delete(token);
                        if (xhrMode() >= 10) xhrInternal._state.call(this, 4); else this.readyState = 4;
                        xhrInternal._emit.call(this, "timeout"); xhrInternal._emit.call(this, "loadend");
                    }, this.timeout);
                }
        },
        _parseXml(text, type) {
            const v = xhrMode();
            let mime = "text/xml";
            if (v >= 10) {
                const t = (type === null ? (/^\s*<\?xml/.test(text) ? "text/xml" : "") : type).toLowerCase();
                if (!/^(text\/xml|application\/xml)$/.test(t) && !/\+xml$/.test(t)) return null;
                if (t === "application/xhtml+xml" || t === "image/svg+xml") mime = t;
            } else {
                const handle = N.external(OP.xmlDocument, 0, String(text));
                return handle === null || handle === undefined ? null : g.__lntHost(handle);
            }
            try {
                const Parser = g.DOMParser || window.DOMParser;
                const doc = new Parser().parseFromString(text, mime);
                const P = doc && Object.getPrototypeOf(doc);
                if (P && !("anchors" in doc))
                    Object.defineProperty(P, "anchors", { configurable: true, get() { return this.querySelectorAll("a[name]"); } });
                return doc || null;
            } catch (e) { return null; }
        }
        };
        g.XMLHttpRequest = class {
            constructor() { this.readyState = 0; this.status = 0; this.statusText = ""; this.responseText = ""; this.responseXML = null;
                            this._responseType = ""; this._body = null; this.timeout = 0; this.ontimeout = null; this._headers = []; this._send = 0;
                            this._listeners = {}; this._mime = null;
                            if (xhrMode() >= 10) { this.withCredentials = false; this.upload = { addEventListener() {} }; this.onloadstart = null; this.onprogress = null; this.onabort = null; this.onerror = null; this.onloadend = null; } }
            get responseType() { return this._responseType; }
            set responseType(v) {
                if (this.readyState < 1 || this.readyState > 2) throw xhrStateError();
                v = String(v);
                if (XHR_TYPES.includes(v)) this._responseType = v;
            }
            get response() {
                const t = this._responseType;
                if (t === "" || t === "text") return this.readyState < 3 || this._body === null ? "" : this._body;
                if (this.readyState < 4 || this._body === null) return undefined;
                if (t === "arraybuffer") {
                    const bytes = new Uint8Array(this._body.length);
                    for (let i = 0; i < bytes.length; i++) bytes[i] = this._body.charCodeAt(i) & 255;
                    return bytes.buffer;
                }
                if (t === "document") return this.responseXML;
                /* TODO: blob and ms-stream responses */
                return this._body;
            }
            open(method, url, async = true) {
                const target = resolve(url);
                if (g.document && documentMode(g.document) < 10) {
                    let origin = null;
                    try { origin = new URL(url, document.baseURI || pageUrl.href).origin; } catch (e) {}
                    if (origin !== null && origin !== "null" && origin !== pageUrl.origin) {
                        const denied = new g.Error("Access is denied.");
                        errorNumbers.set(denied, 0x80070005 | 0);
                        throw denied;
                    }
                }
                this._send = 0;
                this.method = String(method).toUpperCase(); this.url = target; this.async = !(async === false || async === 0);
                this._headers = []; this._responseHeaders = null; this.status = 0; this.statusText = ""; this.responseText = ""; this.responseXML = null; this._body = null;
                xhrInternal._state.call(this, 1);
            }
            setRequestHeader(name, value) { this._headers.push(name + ": " + value); }
            overrideMimeType(type) { this._mime = String(type); }
            getAllResponseHeaders() { return this._responseHeaders || ""; }
            getResponseHeader(name) {
                const m = (this._responseHeaders || "").match(new RegExp("^" + String(name).replace(/[^\w-]/g, "") + ":\\s*(.*)$", "im"));
                return m ? m[1].trim() : null;
            }
            addEventListener(type, fn) { (this._listeners[type] = this._listeners[type] || []).push(fn); }
            removeEventListener(type, fn) { this._listeners[type] = (this._listeners[type] || []).filter(f => f !== fn); }
            dispatchEvent(event) {
                const type = String(event && event.type), state = event && typeof event === "object" ? eventStates.get(event) : undefined;
                if (state && state.running)
                    throw newDomException(11);
                if (state)
                    Object.assign(state, { open: false, running: true, phase: 2, target: this, current: this, prevented: false });
                try { if (typeof this["on" + type] === "function") this["on" + type](event); } catch (e) { N.report("xhr " + type + ": " + e); }
                for (const fn of this._listeners[type] || []) { try { fn.call(this, event); } catch (e) { N.report("xhr " + type + ": " + e); } }
                if (!state)
                    return true;
                state.refused = state.prevented;
                Object.assign(state, { running: false, current: null, prevented: false, stopped: false, immediate: false });
                return !state.refused;
            }
            abort() {
                const running = this._send;
                this._send = 0;
                if (running && this.readyState > 0 && this.readyState < 4) {
                    xhrInternal._state.call(this, 4);
                    xhrInternal._emit.call(this, "abort"); xhrInternal._emit.call(this, "loadend");
                }
                this.readyState = 0;
            }
            send(body = null) {
                if (this.readyState !== 1 || this._send) throw xhrStateError();
                if (this.async)
                    return xhrInternal._sendBody.call(this, body);
                /* Events of other documents wait until a synchronous send returns; the engine closes a scope a cut turn leaves open */
                N.syncSend(1);
                try { xhrInternal._sendBody.call(this, body); }
                finally { N.syncSend(0); }
            }
        };
        g.XDomainRequest = class {
            constructor() { this.timeout = -1; this.responseText = ""; this._type = null; this._send = 0;
                            this.onload = null; this.onerror = null; this.onprogress = null; this.ontimeout = null; }
            open(method, url) {
                const target = resolve(url), scheme = /^([a-z][a-z0-9+.-]*):/i.exec(String(target || "")), page = String(g.location && g.location.protocol || "").toLowerCase();
                if (!scheme || !/^https?$/i.test(scheme[1]) || scheme[1].toLowerCase() + ":" !== page) {
                    const error = new g.Error("Access is denied.");
                    error.number = 0x80070005 | 0;
                    throw error;
                }
                this._send = 0; this.method = String(method).toUpperCase(); this.url = target;
            }
            abort() { this._send = 0; }
            send(body = null) {
                const token = ++xhrSends;
                this._send = token;
                g.setTimeout(() => {
                    if (this._send !== token) return;
                    const result = this.url ? N.request(this.method, this.url, "", body == null ? null : String(body)) : null;
                    if (this._send !== token) return;
                    this._send = 0;
                    if (!result) {
                        if (typeof this.onerror === "function") this.onerror({ type: "error", target: this });
                        return;
                    }
                    const type = /^content-type:\s*([^;\r\n]*)/im.exec(String(result.headers || ""));
                    this.responseText = result.body;
                    this._type = type ? type[1].trim() : null;
                    /* FIXME: approximates the urlmon MIME sniffing of text/plain responses */
                    if ((!this._type || /^text\/plain$/i.test(this._type)) && /^\s*<(!doctype\s+html|html|head|body|script|title)\b/i.test(this.responseText))
                        this._type = "text/html";
                    if (typeof this.onload === "function") this.onload({ type: "load", target: this });
                }, 0);
            }
            get contentType() { return this._type; }
        };
        g.fetch = (input, init = {}) => new Promise((ok, fail) => g.setTimeout(() => {
            const url = resolve(typeof input === "string" ? input : input.url);
            const headers = [];
            const h = init.headers || {};
            if (typeof h.forEach === "function") h.forEach((v, k) => headers.push(k + ": " + v)); else for (const k in h) headers.push(k + ": " + h[k]);
            if (init.body != null && !headers.some(h => /^content-type:/i.test(h)))
                headers.push("Content-Type: text/plain;charset=UTF-8");
            const result = url ? N.request((init.method || "GET").toUpperCase(), url, headers.join("\r\n"), init.body == null ? null : String(init.body)) : null;
            if (!result) return fail(new TypeError("Failed to fetch"));
            ok({ ok: result.status >= 200 && result.status < 300, status: result.status, statusText: String(result.status), url,
                 headers: { get: name => { const m = result.headers.match(new RegExp("^" + name + ":\\s*(.*)$", "im")); return m ? m[1].trim() : null; } },
                 text: async () => result.body, json: async () => JSON.parse(result.body), clone() { return this; } });
        }, 0));
        g.FormData = class {
            constructor(form) { this.entries_ = form ? pairs(form, null) : []; }
            append(k, v) { this.entries_.push([String(k), String(v)]); }
            set(k, v) { this.delete(k); this.append(k, v); }
            get(k) { const e = this.entries_.find(p => p[0] === k); return e ? e[1] : null; }
            getAll(k) { return this.entries_.filter(p => p[0] === k).map(p => p[1]); }
            has(k) { return this.entries_.some(p => p[0] === k); }
            delete(k) { this.entries_ = this.entries_.filter(p => p[0] !== k); }
            entries() { return this.entries_[Symbol.iterator](); }
            [Symbol.iterator]() { return this.entries(); }
            forEach(fn) { this.entries_.forEach(p => fn(p[1], p[0], this)); }
            toString() { return new URLSearchParams(this.entries_).toString(); }
        };

        let current = null;
        try { Object.defineProperty(document, "currentScript", { configurable: true, get: () => current }); } catch (e) {}
        try {
            Object.defineProperty(document, "forms", { configurable: true, get: () => [...document.querySelectorAll("form")] });
        } catch (e) {}
        for (const form of document.querySelectorAll("form")) {
            for (const control of controls(form)) {
                for (const key of [control.getAttribute("name"), control.getAttribute("id")]) {
                    if (key && !(key in form))
                        Object.defineProperty(form, key, { configurable: true, get: () => control });
                }
            }
        }
        for (const el of document.querySelectorAll("*")) {
            for (const attr of [...(realAttributes(el) || [])]) {
                if (!/^on[a-z]+$/.test(attr.name) || (browserPage && attr.name.slice(2) in EVENTS && eventOwner(el, attr.name.slice(2)) === el))
                    continue;
                const code = attr.value;
                let compiled = null;
                setHandler(el, attr.name.slice(2), function (event) {
                    if (!compiled && defaultLanguage && !JS_LANGUAGE.test(defaultLanguage))
                        return runForeign(0, defaultLanguage, code, 0, true);
                    if (!compiled)
                        compiled = new Function("event", code);
                    return compiled.call(this, event === undefined ? g.event : event);
                }, true);
            }
        }
        g.__lntInlineHandler = code => {
            let compiled = null;
            return function (event) {
                if (!compiled && defaultLanguage && !JS_LANGUAGE.test(defaultLanguage))
                    return runForeign(0, defaultLanguage, code, 0, true);
                if (!compiled)
                    compiled = new Function("event", code);
                return compiled.call(this, event === undefined ? g.event : event);
            };
        };
        let stream = null, parsing = false;
        const fill = markup => {
            const full = /<(html|head|body)[\s>]/i.test(markup) ? markup : "<html><head></head><body>" + markup + "</body></html>";
            const parsed = __lntParseHTML(full).document;
            let root = document.documentElement;
            if (!root)
                root = document.appendChild(document.createElement("html"));
            root.innerHTML = parsed.documentElement ? parsed.documentElement.innerHTML : "";
        };
        const open = function () {
            stream = "";
            /* a document type stays when its document is opened */
            for (const node of [...document.childNodes])
                if (node.parentNode === document && node.nodeType !== 10)
                    document.removeChild(node);
            for (const type of Object.keys(EVENTS))
                if (eventOwner(document, type) === document && getHandler(document, type))
                    setHandler(document, type, null);
            setReadyState("loading");
            return document;
        };
        const write = function (...parts) {
            const text = parts.map(String).join("");
            if (stream === null && parsing) {
                const box = document.createElement("div");
                box.innerHTML = text;
                let marker = current && current.parentNode ? current.lntWriteMarker : null;
                if (current && current.parentNode && !marker) {
                    marker = document.createTextNode("");
                    current.parentNode.insertBefore(marker, current.nextSibling);
                    current.lntWriteMarker = marker;
                }
                const written = [];
                for (const node of [...box.childNodes]) {
                    if (node.nodeType === 1)
                        written.push(...(node.localName === "script" ? [node] : []), ...node.querySelectorAll("script"));
                    if (marker)
                        marker.parentNode.insertBefore(node, marker);
                    else if (document.body)
                        document.body.appendChild(node);
                }
                for (const script of written) {
                    if (ranScripts.has(script) || !script.isConnected)
                        continue;
                    const previous = current;
                    try { runScript(script); }
                    finally { current = previous; }
                }
                return;
            }
            if (stream === null)
                open();
            stream += text;
            fill(stream);
            noteTitle();
            N.state("written");
        };
        const close = function () {
            if (stream === null)
                return;
            stream = null;
            setReadyState("complete");
            try { fireWindow("load"); firePageTransition("pageshow"); } catch (e) { N.report("load: " + e); }
        };
        g.__lntInteractive = () => { if (stream !== null && document.readyState === "loading") setReadyState("interactive"); };
        for (const [name, fn] of [["open", open], ["write", write], ["writeln", (...parts) => write(...parts, "\n")], ["close", close]])
            Object.defineProperty(document, name, { configurable: true, writable: true, value: fn });
        const installPerformance = PageException => {
            const timeline = g.performance, entries = [], timeOrigin = timeline.timing.navigationStart;
            const add = (name, entryType, startTime, duration, detail) => {
                const entry = { name: String(name), entryType, startTime, duration, detail: detail ?? null };
                Object.defineProperty(entry, "toJSON", { value: () => Object.assign({}, entry) });
                entries.push(entry);
                return entry;
            };
            const moment = (at, missing) => {
                if (at === undefined)
                    return missing;
                if (typeof at === "number")
                    return at;
                const mark = entries.findLast(entry => entry.entryType === "mark" && entry.name === String(at));
                if (mark)
                    return mark.startTime;
                if (typeof timeline.timing[at] === "number")
                    return timeline.timing[at] - timeOrigin;
                throw new PageException("The mark '" + at + "' does not exist.", "SyntaxError");
            };
            const list = keep => entries.filter(keep).sort((a, b) => a.startTime - b.startTime);
            const clear = (type, name) => {
                for (let i = entries.length - 1; i >= 0; i--)
                    if (entries[i].entryType === type && (name === undefined || entries[i].name === String(name)))
                        entries.splice(i, 1);
            };
            Object.assign(timeline, {
                timeOrigin,
                mark: (name, how = {}) => add(name, "mark", how.startTime ?? timeline.now(), 0, how.detail),
                measure: (name, from, to) => {
                    const how = from !== null && typeof from === "object" ? from : { start: from, end: to };
                    const length = how.duration, end = how.end === undefined && length !== undefined ? moment(how.start, 0) + length : moment(how.end, timeline.now());
                    const start = how.start === undefined && length !== undefined ? end - length : moment(how.start, 0);
                    return add(name, "measure", start, end - start, how.detail);
                },
                clearMarks: name => clear("mark", name), clearMeasures: name => clear("measure", name),
                getEntries: () => list(() => true), getEntriesByType: type => list(entry => entry.entryType === type),
                getEntriesByName: (name, type) => list(entry => entry.name === name && (type === undefined || entry.entryType === type)),
                toJSON: () => ({ timeOrigin, timing: timeline.timing, navigation: timeline.navigation }),
            });
        };
        /* FIXME: an animation shows its last keyframe when it ends, but not the frames before it */
        const installAnimations = (define, PageException) => {
            const running = new WeakMap(), hidden = new Set(["offset", "easing", "composite"]);
            const lastFrame = frames => {
                const last = Array.isArray(frames) ? frames[frames.length - 1] : frames, style = {};
                for (const name of Object.keys(last || {}))
                    if (!hidden.has(name)) {
                        const value = Array.isArray(last[name]) ? last[name][last[name].length - 1] : last[name];
                        style[name.startsWith("--") ? name : name === "cssFloat" ? "float" : name.replace(/[A-Z]/g, c => "-" + c.toLowerCase())] = String(value);
                    }
                return style;
            };
            class Animation extends g.EventTarget {
                #timer = 0; #started = null; #held = null; #saved = null; #settle; #element; #style; #end; #keeps; #state = "idle"; #rate = 1;
                constructor(element, frames, how) {
                    super();
                    const options = typeof how === "number" ? { duration: how } : how || {}, count = options.iterations ?? 1;
                    this.#element = element;
                    this.#style = options.pseudoElement ? {} : lastFrame(frames);
                    this.#end = (+options.delay || 0) + ((+options.duration || 0) * count || 0) + (+options.endDelay || 0);
                    this.#keeps = options.fill === "both" || options.fill === "forwards";
                    this.id = String(options.id ?? "");
                    this.onfinish = this.oncancel = this.onremove = null;
                    this.effect = { target: element, getTiming: () => Object.assign({}, options), getComputedTiming: () => Object.assign({ endTime: this.#end }, options),
                                    getKeyframes: () => Array.isArray(frames) ? [...frames] : [] };
                    this.#promise();
                }
                #promise() {
                    this.finished = new Promise((done, fail) => { this.#settle = { done, fail }; });
                    this.finished.catch(() => {});
                }
                #fire(type) {
                    const event = new g.Event(type);
                    event.currentTime = this.currentTime;
                    setTimeout(() => {
                        this.dispatchEvent(event);
                        if (typeof this["on" + type] === "function")
                            this["on" + type].call(this, event);
                    }, 0);
                }
                #restore() {
                    for (const [name, value] of this.#saved || [])
                        if (value) this.#element.style.setProperty(name, value); else this.#element.style.removeProperty(name);
                    if (this.#saved && !this.#element.getAttribute("style"))
                        this.#element.removeAttribute("style");
                    this.#saved = null;
                }
                #stop() { clearTimeout(this.#timer); this.#timer = 0; }
                get playState() { return this.#state; }
                get pending() { return false; }
                get replaceState() { return "active"; }
                get ready() { return Promise.resolve(this); }
                get playbackRate() { return this.#rate; }
                set playbackRate(rate) { const at = this.currentTime; this.#rate = +rate; if (at !== null) this.currentTime = at; }
                updatePlaybackRate(rate) { this.playbackRate = rate; }
                get currentTime() {
                    return this.#started === null ? this.#held : Math.min((g.performance.now() - this.#started) * this.#rate, this.#end);
                }
                set currentTime(time) {
                    const moving = this.#started !== null;
                    this.#started = null;
                    this.#held = +time;
                    if (moving && this.#held >= this.#end)
                        this.finish();
                    else if (moving || this.#state === "finished")
                        this.play();
                }
                play() {
                    if (this.#state === "finished") {
                        this.#promise();
                        this.#restore();
                    }
                    const at = this.currentTime;
                    this.#stop();
                    this.#held = at === null || at >= this.#end ? 0 : at;
                    this.#state = "running";
                    this.#started = g.performance.now() - this.#held / (this.#rate || 1);
                    if (this.#end !== Infinity && this.#rate > 0)
                        this.#timer = setTimeout(() => this.finish(), (this.#end - this.#held) / this.#rate);
                }
                pause() { this.#held = this.currentTime ?? 0; this.#started = null; this.#stop(); this.#state = "paused"; }
                reverse() { this.#keeps = false; this.finish(); }
                finish() {
                    if (this.#end === Infinity || !this.#rate)
                        throw new PageException("An animation without an end cannot be finished.", "InvalidStateError");
                    if (this.#state === "finished")
                        return;
                    this.#stop();
                    this.#started = null;
                    this.#held = this.#end;
                    this.#state = "finished";
                    if (this.#keeps) {
                        this.#saved = Object.keys(this.#style).map(name => [name, this.#element.style.getPropertyValue(name)]);
                        for (const [name] of this.#saved)
                            this.#element.style.setProperty(name, this.#style[name]);
                    }
                    this.#settle.done(this);
                    this.#fire("finish");
                }
                cancel() {
                    if (this.#state === "idle")
                        return;
                    const ended = this.#state === "finished";
                    this.#stop();
                    this.#restore();
                    this.#started = this.#held = null;
                    this.#state = "idle";
                    if (!ended)
                        this.#settle.fail(new PageException("The animation was cancelled.", "AbortError"));
                    this.#promise();
                    this.#fire("cancel");
                }
                commitStyles() { this.#saved = null; }
                persist() {}
            }
            define("Animation", Animation);
            let owner = document.createElement("div");
            while (!Object.prototype.hasOwnProperty.call(owner, "setAttribute"))
                owner = Object.getPrototypeOf(owner);
            Object.assign(owner, {
                animate(frames, how) {
                    const animation = new Animation(this, frames, how), list = running.get(this) || [];
                    running.set(this, [...list.filter(a => a.playState === "running" || a.playState === "paused"), animation]);
                    animation.play();
                    return animation;
                },
                getAnimations() { return (running.get(this) || []).filter(a => a.playState !== "idle" && a.playState !== "finished"); },
            });
        };
        const installConsole = () => {
            const counts = new Map(), times = new Map();
            let depth = 0;
            const show = (value, inside, seen = []) => {
                if (typeof value === "string")
                    return inside ? JSON.stringify(value) : value;
                if (typeof value === "function")
                    return "function " + (value.name || "(anonymous)");
                if (typeof value !== "object" || value === null)
                    return typeof value === "bigint" ? value + "n" : Object.is(value, -0) ? "-0" : String(value);
                if (value instanceof Error)
                    return value + (value.stack ? "\n" + String(value.stack).trimEnd() : "");
                if (value.nodeType === 1)
                    return "<" + value.localName + (value.id ? "#" + value.id : "") + ">";
                if (value.nodeType || value === g || value instanceof Date || value instanceof RegExp)
                    return String(value);
                if (seen.includes(value) || seen.length > 2)
                    return Array.isArray(value) ? "[...]" : "{...}";
                const next = [...seen, value], some = (items, open, close) =>
                    open + items.slice(0, 50).join(", ") + (items.length > 50 ? ", ..." : "") + close;
                if (Array.isArray(value))
                    return some(value.slice(0, 51).map(item => show(item, true, next)), "[", "]");
                const kind = value.constructor && value.constructor !== Object && value.constructor.name ? value.constructor.name + " " : "";
                if (value instanceof Map || value instanceof Set)
                    return kind + some([...value].map(item => show(item, true, next)), "{", "}");
                return kind + some(Object.keys(value).slice(0, 51).map(key => key + ": " + show(value[key], true, next)), "{", "}");
            };
            const safely = (value, inside) => { try { return show(value, inside); } catch (e) { return "[object]"; } };
            const write = (level, values) => {
                let rest = values;
                const parts = [];
                if (typeof values[0] === "string" && /%[sdifoOc]/.test(values[0])) {
                    let used = 1;
                    parts.push(values[0].replace(/%([%sdifoOc])/g, (all, kind) => {
                        if (kind === "%" || used >= values.length)
                            return kind === "%" ? "%" : all;
                        const value = values[used++];
                        return kind === "c" ? "" : kind === "s" ? safely(value) : kind === "f" ? String(parseFloat(value))
                            : kind === "d" || kind === "i" ? String(parseInt(value, 10)) : safely(value, true);
                    }));
                    rest = values.slice(used);
                }
                parts.push(...rest.map(value => safely(value)));
                N.console(level, "  ".repeat(depth) + parts.join(" "));
            };
            const elapsed = name => name + ": " + (g.performance.now() - times.get(name)).toFixed(1) + " ms";
            Object.assign(g.console, {
                log: (...a) => write(0, a), info: (...a) => write(0, a), debug: (...a) => write(0, a), dir: a => write(0, [a]), dirxml: (...a) => write(0, a),
                table: a => write(0, [a]), warn: (...a) => write(1, a), error: (...a) => write(2, a),
                trace: (...a) => write(0, ["Trace:", ...a, "\n" + String(new Error().stack).split("\n").slice(1).join("\n").trimEnd()]),
                assert: (ok, ...a) => { if (!ok) write(2, ["Assertion failed:", ...a]); },
                group: (...a) => { write(0, a); depth++; }, groupCollapsed: (...a) => { write(0, a); depth++; }, groupEnd: () => { depth = Math.max(depth - 1, 0); },
                count: (name = "default") => { counts.set(name, (counts.get(name) || 0) + 1); write(0, [name + ": " + counts.get(name)]); },
                countReset: (name = "default") => { counts.delete(name); },
                time: (name = "default") => { times.set(name, g.performance.now()); },
                timeLog: (name = "default", ...a) => { if (times.has(name)) write(0, [elapsed(name), ...a]); },
                timeEnd: (name = "default") => { if (times.has(name)) write(0, [elapsed(name)]); times.delete(name); },
            });
        };
        const readables = new WeakMap(), HIDDEN = {};
        const deferred = () => {
            const made = {};
            made.promise = new Promise((ok, fail) => Object.assign(made, { ok, fail }));
            made.promise.catch(() => {});
            return made;
        };
        const strategyOf = (strategy, high) => {
            const mark = strategy?.highWaterMark === undefined ? high : Number(strategy.highWaterMark), size = strategy?.size;
            if (!(mark >= 0))
                throw new RangeError("Invalid highWaterMark");
            return { high: mark, sizeOf: size === undefined ? () => 1 : chunk => size(chunk) };
        };
        const finishStream = s => {
            s.state = "closed";
            for (const waiting of s.reads.splice(0))
                waiting.ok({ value: undefined, done: true });
            s.reader?.ok();
        };
        const failStream = (s, error) => {
            if (s.state !== "readable")
                return;
            Object.assign(s, { state: "errored", error, queue: [], size: 0 });
            for (const waiting of s.reads.splice(0))
                waiting.fail(error);
            s.reader?.fail(error);
        };
        const pullStream = s => {
            if (s.state !== "readable" || s.closing || !s.started || !s.source.pull || !(s.reads.length || s.high > s.size))
                return;
            s.again = s.pulling;
            if (s.pulling)
                return;
            s.pulling = true;
            let answer;
            try { answer = s.source.pull(s.controller); } catch (e) { failStream(s, e); return; }
            Promise.resolve(answer).then(() => { s.pulling = false; if (s.again) pullStream(s); }, e => failStream(s, e));
        };
        const enqueueChunk = (s, chunk) => {
            if (s.closing || s.state !== "readable")
                throw new TypeError("The stream is not in a state that permits enqueue");
            if (s.reads.length)
                s.reads.shift().ok({ value: chunk, done: false });
            else {
                let size;
                try {
                    size = Number(s.sizeOf(chunk));
                    if (!(size >= 0 && size < Infinity)) throw new RangeError("The size of the chunk is invalid");
                } catch (e) { failStream(s, e); throw e; }
                s.queue.push([chunk, size]);
                s.size += size;
            }
            pullStream(s);
        };
        const closeStream = s => {
            if (s.closing || s.state !== "readable")
                throw new TypeError("The stream is not in a state that permits close");
            s.closing = true;
            if (!s.queue.length)
                finishStream(s);
        };
        const readChunk = s => {
            s.disturbed = true;
            if (s.queue.length) {
                const [value, size] = s.queue.shift();
                s.size = s.queue.length ? s.size - size : 0;
                if (s.closing && !s.queue.length) finishStream(s); else pullStream(s);
                return Promise.resolve({ value, done: false });
            }
            if (s.state === "closed")
                return Promise.resolve({ value: undefined, done: true });
            if (s.state === "errored")
                return Promise.reject(s.error);
            const waiting = deferred();
            s.reads.push(waiting);
            pullStream(s);
            return waiting.promise;
        };
        const cancelStream = async (s, reason) => {
            s.disturbed = true;
            if (s.state === "errored")
                throw s.error;
            if (s.state === "closed")
                return;
            s.queue = [];
            s.size = 0;
            finishStream(s);
            await s.source.cancel?.(reason);
        };
        const readStream = async s => {
            const reader = s.stream.getReader(), parts = [];
            for (let part; !(part = await reader.read()).done;) {
                if (!(part.value instanceof Uint8Array))
                    throw new TypeError("The body stream gave a chunk that is not a Uint8Array");
                parts.push(part.value);
            }
            const bytes = new Uint8Array(parts.reduce((size, part) => size + part.length, 0));
            let at = 0;
            for (const part of parts) {
                bytes.set(part, at);
                at += part.length;
            }
            return bytes;
        };
        const installStreams = define => {
            const Controller = class ReadableStreamDefaultController {
                #s;
                constructor(key, s) {
                    if (key !== HIDDEN) throw new TypeError("Illegal constructor");
                    this.#s = s;
                }
                get desiredSize() { const s = this.#s; return s.state === "errored" ? null : s.state === "closed" ? 0 : s.high - s.size; }
                enqueue(chunk) { enqueueChunk(this.#s, chunk); }
                close() { closeStream(this.#s); }
                error(reason) { failStream(this.#s, reason); }
            };
            const Reader = class ReadableStreamDefaultReader {
                #s; #closed = deferred();
                constructor(stream) {
                    const s = readables.get(stream);
                    if (!s) throw new TypeError("The value is not a ReadableStream");
                    if (s.reader) throw new TypeError("The stream is already locked to a reader");
                    this.#s = s;
                    s.reader = this.#closed;
                    if (s.state === "closed") this.#closed.ok();
                    if (s.state === "errored") this.#closed.fail(s.error);
                }
                get closed() { return this.#closed.promise; }
                async read() {
                    if (!this.#s) throw new TypeError("The reader was released");
                    return readChunk(this.#s);
                }
                async cancel(reason) {
                    if (!this.#s) throw new TypeError("The reader was released");
                    return cancelStream(this.#s, reason);
                }
                releaseLock() {
                    const s = this.#s, error = new TypeError("The reader was released");
                    if (!s) return;
                    this.#s = null;
                    s.reader = null;
                    for (const waiting of s.reads.splice(0)) waiting.fail(error);
                    this.#closed.fail(error);
                    this.#closed = deferred();
                    this.#closed.fail(error);
                }
            };
            const PageReadable = class ReadableStream {
                constructor(source = {}, strategy) {
                    const s = { stream: this, state: "readable", error: undefined, queue: [], size: 0, ...strategyOf(strategy, source?.type === "bytes" ? 0 : 1),
                                source, reads: [], reader: null, started: false, pulling: false, again: false, closing: false, disturbed: false };
                    if (source === null || typeof source !== "object")
                        throw new TypeError("The source of a stream is an object");
                    if (source.type !== undefined && String(source.type) !== "bytes")
                        throw new RangeError("The type of the source is invalid");
                    s.controller = new Controller(HIDDEN, s);
                    readables.set(this, s);
                    Promise.resolve(source.start?.(s.controller)).then(() => { s.started = true; pullStream(s); }, e => failStream(s, e));
                }
                static from(items) {
                    const make = items?.[Symbol.asyncIterator] ?? items?.[Symbol.iterator];
                    if (typeof make !== "function") throw new TypeError("The value is not iterable");
                    const list = make.call(items);
                    return new PageReadable({
                        async pull(c) { const step = await list.next(); if (step.done) c.close(); else c.enqueue(await step.value); },
                        async cancel(reason) { await list.return?.(reason); }
                    }, { highWaterMark: 0 });
                }
                get locked() { return readables.get(this).reader !== null; }
                getReader(options) {
                    /* TODO: readers that fill a buffer of the caller */
                    if (options?.mode !== undefined) throw new TypeError("The stream has no reader of this mode");
                    return new Reader(this);
                }
                async cancel(reason) {
                    if (this.locked) throw new TypeError("The stream is locked");
                    return cancelStream(readables.get(this), reason);
                }
                tee() {
                    const reader = this.getReader(), ends = [], reasons = [], cancelled = deferred();
                    let reading = false;
                    const live = () => ends.filter((end, i) => !(i in reasons));
                    const pull = () => {
                        if (reading) return;
                        reading = true;
                        reader.read().then(({ value, done }) => {
                            reading = false;
                            for (const end of live()) { if (done) end.close(); else end.enqueue(value); }
                            if (done && reasons.length) cancelled.ok();
                        }, e => { for (const end of live()) end.error(e); cancelled.ok(); });
                    };
                    return [0, 1].map(i => new PageReadable({
                        start(c) { ends[i] = c; }, pull,
                        cancel(reason) {
                            reasons[i] = reason;
                            if (0 in reasons && 1 in reasons) reader.cancel(reasons).then(cancelled.ok, cancelled.fail);
                            return cancelled.promise;
                        }
                    }));
                }
                async pipeTo(target, options = {}) {
                    const { preventClose, preventAbort, preventCancel, signal } = options, reader = this.getReader(), writer = target.getWriter(), stopped = deferred();
                    const stop = () => stopped.fail(signal.reason);
                    if (signal?.aborted) stop();
                    signal?.addEventListener("abort", stop);
                    writer.closed.catch(stopped.fail);
                    let reads = false;
                    try {
                        for (;;) {
                            await Promise.race([writer.ready, stopped.promise]);
                            reads = true;
                            const part = await Promise.race([reader.read(), stopped.promise]);
                            reads = false;
                            if (part.done) break;
                            writer.write(part.value).catch(() => {});
                        }
                        if (!preventClose) await writer.close();
                    } catch (e) {
                        const failed = readables.get(this).state === "errored";
                        if (!preventAbort && (failed || signal?.aborted)) await writer.abort(e).catch(() => {});
                        if (!preventCancel && !failed) await reader.cancel(e).catch(() => {});
                        throw e;
                    } finally {
                        signal?.removeEventListener("abort", stop);
                        reader.releaseLock();
                        writer.releaseLock();
                    }
                }
                pipeThrough(pair, options) { this.pipeTo(pair.writable, options).catch(() => {}); return pair.readable; }
                async *values(options) {
                    const reader = this.getReader();
                    let ended = false;
                    try {
                        for (;;) {
                            let part;
                            try { part = await reader.read(); } catch (e) { ended = true; throw e; }
                            if (part.done) { ended = true; return; }
                            yield part.value;
                        }
                    } finally {
                        if (!ended && !options?.preventCancel) await reader.cancel();
                        reader.releaseLock();
                    }
                }
                [Symbol.asyncIterator](options) { return this.values(options); }
            };
            const writables = new WeakMap();
            const failWritable = (w, error) => {
                if (w.state === "closed" || w.state === "errored") return;
                w.state = "errored";
                w.error = error;
                w.closed.fail(error);
                w.ready.fail(error);
                w.ready = deferred();
                w.ready.fail(error);
            };
            const updateReady = w => { if (w.state === "writable" && w.high > w.size) w.ready.ok(); };
            const WritableController = class WritableStreamDefaultController {
                #w;
                constructor(key, w) {
                    if (key !== HIDDEN) throw new TypeError("Illegal constructor");
                    this.#w = w;
                }
                get signal() { return this.#w.stop.signal; }
                error(reason) { failWritable(this.#w, reason); }
            };
            const Writer = class WritableStreamDefaultWriter {
                #w;
                constructor(stream) {
                    const w = writables.get(stream);
                    if (!w) throw new TypeError("The value is not a WritableStream");
                    if (w.locked) throw new TypeError("The stream is already locked to a writer");
                    w.locked = true;
                    this.#w = w;
                }
                #live() { if (!this.#w) throw new TypeError("The writer was released"); return this.#w; }
                get closed() { return this.#w ? this.#w.closed.promise : Promise.reject(new TypeError("The writer was released")); }
                get ready() { return this.#w ? this.#w.ready.promise : Promise.reject(new TypeError("The writer was released")); }
                get desiredSize() { const w = this.#live(); return w.state === "errored" ? null : w.state === "closed" ? 0 : w.high - w.size; }
                async write(chunk) {
                    const w = this.#live();
                    if (w.state === "errored") throw w.error;
                    if (w.state !== "writable") throw new TypeError("The stream is closed");
                    let size;
                    try { size = Number(w.sizeOf(chunk)); } catch (e) { failWritable(w, e); throw e; }
                    w.size += size;
                    if (w.high <= w.size) { w.ready.ok(); w.ready = deferred(); }
                    const done = w.chain.then(() => {
                        if (w.state === "errored") throw w.error;
                        return w.sink.write?.(chunk, w.controller);
                    }).then(() => { w.size -= size; updateReady(w); });
                    w.chain = done.catch(e => failWritable(w, e));
                    return done;
                }
                async close() {
                    const w = this.#live();
                    if (w.state === "errored") throw w.error;
                    if (w.state !== "writable") throw new TypeError("The stream is closed");
                    w.state = "closing";
                    w.ready.ok();
                    const done = w.chain.then(() => {
                        if (w.state === "errored") throw w.error;
                        return w.sink.close?.();
                    }).then(() => { w.state = "closed"; w.closed.ok(); });
                    w.chain = done.catch(e => failWritable(w, e));
                    return done;
                }
                async abort(reason) { return abortWritable(this.#live(), reason); }
                releaseLock() { if (this.#w) this.#w.locked = false; this.#w = null; }
            };
            const abortWritable = async (w, reason) => {
                if (w.state === "closed" || w.state === "errored") return;
                failWritable(w, reason);
                w.stop.abort(reason);
                await w.sink.abort?.(reason);
            };
            const PageWritable = class WritableStream {
                constructor(sink = {}, strategy) {
                    const w = { sink, ...strategyOf(strategy, 1), size: 0, state: "writable", error: undefined, locked: false, closed: deferred(), ready: deferred(),
                                stop: new g.AbortController() };
                    w.controller = new WritableController(HIDDEN, w);
                    writables.set(this, w);
                    updateReady(w);
                    w.chain = Promise.resolve(sink.start?.(w.controller)).catch(e => failWritable(w, e));
                }
                get locked() { return writables.get(this).locked; }
                getWriter() { return new Writer(this); }
                async close() { const writer = this.getWriter(), done = writer.close(); writer.releaseLock(); return done; }
                async abort(reason) {
                    if (this.locked) throw new TypeError("The stream is locked");
                    return abortWritable(writables.get(this), reason);
                }
            };
            const TransformController = class TransformStreamDefaultController {
                #s; #w;
                constructor(key, s, w) {
                    if (key !== HIDDEN) throw new TypeError("Illegal constructor");
                    this.#s = s;
                    this.#w = w;
                }
                get desiredSize() { return this.#s.controller.desiredSize; }
                enqueue(chunk) { enqueueChunk(this.#s, chunk); }
                error(reason) { failStream(this.#s, reason); failWritable(this.#w(), reason); }
                terminate() { if (this.#s.state === "readable" && !this.#s.closing) closeStream(this.#s); failWritable(this.#w(), new TypeError("The stream was terminated")); }
            };
            const PageTransform = class TransformStream {
                #readable; #writable;
                constructor(transformer = {}, writableStrategy, readableStrategy) {
                    let wanted = deferred(), w = null, begun = null;
                    this.#readable = new PageReadable({ pull() { wanted.ok(); }, cancel(reason) { wanted.ok(); failWritable(w, reason); } }, { highWaterMark: 0, ...readableStrategy });
                    const s = readables.get(this.#readable), controller = new TransformController(HIDDEN, s, () => w);
                    const run = async step => {
                        try { await begun; return await step(); } catch (e) { failStream(s, e); throw e; }
                    };
                    this.#writable = new PageWritable({
                        write: async chunk => {
                            await wanted.promise;
                            if (w.state === "errored") throw w.error;
                            await run(() => transformer.transform ? transformer.transform(chunk, controller) : controller.enqueue(chunk));
                            if (!s.reads.length && s.high <= s.size) wanted = deferred();
                        },
                        close: () => run(async () => {
                            await transformer.flush?.(controller);
                            if (s.state === "readable" && !s.closing) closeStream(s);
                        }),
                        abort: reason => { wanted.ok(); failStream(s, reason); }
                    }, writableStrategy);
                    w = writables.get(this.#writable);
                    begun = Promise.resolve(transformer.start?.(controller));
                    begun.catch(e => controller.error(e));
                }
                get readable() { return this.#readable; }
                get writable() { return this.#writable; }
            };
            define("ReadableStream", PageReadable);
            define("ReadableStreamDefaultReader", Reader);
            define("ReadableStreamDefaultController", Controller);
            define("WritableStream", PageWritable);
            define("WritableStreamDefaultWriter", Writer);
            define("WritableStreamDefaultController", WritableController);
            define("TransformStream", PageTransform);
            define("TransformStreamDefaultController", TransformController);
            define("CountQueuingStrategy", class CountQueuingStrategy {
                constructor({ highWaterMark }) { this.highWaterMark = Number(highWaterMark); }
                get size() { return () => 1; }
            });
            define("ByteLengthQueuingStrategy", class ByteLengthQueuingStrategy {
                constructor({ highWaterMark }) { this.highWaterMark = Number(highWaterMark); }
                get size() { return chunk => chunk.byteLength; }
            });
            define("TextDecoderStream", class TextDecoderStream extends PageTransform {
                #decoder;
                constructor(label, options) {
                    const decoder = new g.TextDecoder(label, options), send = (text, c) => { if (text) c.enqueue(text); };
                    super({ transform(chunk, c) { send(decoder.decode(chunk, { stream: true }), c); }, flush(c) { send(decoder.decode(), c); } });
                    this.#decoder = decoder;
                }
                get encoding() { return this.#decoder.encoding; }
                get fatal() { return this.#decoder.fatal; }
                get ignoreBOM() { return this.#decoder.ignoreBOM; }
            });
            define("TextEncoderStream", class TextEncoderStream extends PageTransform {
                constructor() {
                    const encoder = new g.TextEncoder();
                    let half = "";
                    super({
                        transform(chunk, c) {
                            const text = half + chunk;
                            half = /[\ud800-\udbff]$/.test(text) ? text.slice(-1) : "";
                            const whole = half ? text.slice(0, -1) : text;
                            if (whole) c.enqueue(encoder.encode(whole));
                        },
                        flush(c) { if (half) c.enqueue(encoder.encode(half)); }
                    });
                }
                get encoding() { return "utf-8"; }
            });
        };
        const installWalkers = define => {
            define("NodeFilter", { FILTER_ACCEPT: 1, FILTER_REJECT: 2, FILTER_SKIP: 3, SHOW_ALL: 0xFFFFFFFF, SHOW_ELEMENT: 1, SHOW_ATTRIBUTE: 2,
                                   SHOW_TEXT: 4, SHOW_CDATA_SECTION: 8, SHOW_PROCESSING_INSTRUCTION: 64, SHOW_COMMENT: 128, SHOW_DOCUMENT: 256,
                                   SHOW_DOCUMENT_TYPE: 512, SHOW_DOCUMENT_FRAGMENT: 1024 });
            const MAKE = {};
            const Walker = class {
                #root; #show; #filter;
                constructor(key, root, show, filter) {
                    if (key !== MAKE)
                        throw new TypeError("Illegal constructor");
                    if (!root || !root.nodeType)
                        throw new TypeError("The root is not a node");
                    this.#root = root;
                    this.#show = show === undefined ? 0xFFFFFFFF : show >>> 0;
                    this.#filter = filter ?? null;
                }
                get root() { return this.#root; }
                get whatToShow() { return this.#show; }
                get filter() { return this.#filter; }
            };
            const verdict = (walker, node) => {
                if (!(walker.whatToShow >>> (node.nodeType - 1) & 1))
                    return 3;
                const filter = walker.filter;
                return !filter ? 1 : Number(typeof filter === "function" ? filter(node) : filter.acceptNode(node));
            };
            const after = (node, root, inside) => {
                if (inside && node.firstChild)
                    return node.firstChild;
                for (; node && node !== root; node = node.parentNode)
                    if (node.nextSibling)
                        return node.nextSibling;
                return null;
            };
            const TreeWalker = class TreeWalker extends Walker {
                #current;
                constructor(key, root, show, filter) { super(key, root, show, filter); this.#current = root; }
                get currentNode() { return this.#current; }
                set currentNode(node) {
                    if (!node || !node.nodeType)
                        throw new TypeError("The current node is not a node");
                    this.#current = node;
                }
                #child(first, next) {
                    const start = this.#current;
                    let node = start[first];
                    while (node) {
                        const result = verdict(this, node);
                        if (result === 1)
                            return this.#current = node;
                        if (result === 3 && node[first]) {
                            node = node[first];
                            continue;
                        }
                        while (node && !node[next]) {
                            node = node.parentNode;
                            if (!node || node === this.root || node === start)
                                return null;
                        }
                        node = node && node[next];
                    }
                    return null;
                }
                #sibling(first, next) {
                    let node = this.#current;
                    if (node === this.root)
                        return null;
                    for (;;) {
                        let sibling = node[next];
                        while (sibling) {
                            node = sibling;
                            const result = verdict(this, node);
                            if (result === 1)
                                return this.#current = node;
                            sibling = result === 2 || !node[first] ? node[next] : node[first];
                        }
                        node = node.parentNode;
                        if (!node || node === this.root || verdict(this, node) === 1)
                            return null;
                    }
                }
                parentNode() {
                    for (let node = this.#current; node && node !== this.root;) {
                        node = node.parentNode;
                        if (node && verdict(this, node) === 1)
                            return this.#current = node;
                    }
                    return null;
                }
                firstChild() { return this.#child("firstChild", "nextSibling"); }
                lastChild() { return this.#child("lastChild", "previousSibling"); }
                nextSibling() { return this.#sibling("firstChild", "nextSibling"); }
                previousSibling() { return this.#sibling("lastChild", "previousSibling"); }
                nextNode() {
                    let result = 1;
                    for (let node = after(this.#current, this.root, true); node; node = after(node, this.root, result !== 2)) {
                        result = verdict(this, node);
                        if (result === 1)
                            return this.#current = node;
                    }
                    return null;
                }
                previousNode() {
                    let node = this.#current;
                    while (node && node !== this.root) {
                        let sibling = node.previousSibling;
                        while (sibling) {
                            node = sibling;
                            const result = verdict(this, node);
                            if (result !== 2 && node.lastChild) {
                                sibling = node.lastChild;
                                continue;
                            }
                            if (result === 1)
                                return this.#current = node;
                            sibling = node.previousSibling;
                        }
                        node = node.parentNode;
                        if (node && verdict(this, node) === 1)
                            return this.#current = node;
                    }
                    return null;
                }
            };
            /* FIXME: the position does not move when its node is removed from the document */
            const NodeIterator = class NodeIterator extends Walker {
                #reference; #before = true;
                constructor(key, root, show, filter) { super(key, root, show, filter); this.#reference = root; }
                get referenceNode() { return this.#reference; }
                get pointerBeforeReferenceNode() { return this.#before; }
                #step(forward) {
                    let node = this.#reference, before = this.#before;
                    for (;;) {
                        if (before !== forward) {
                            if (forward)
                                node = after(node, this.root, true);
                            else if (node === this.root)
                                node = null;
                            else if (node.previousSibling)
                                for (node = node.previousSibling; node.lastChild;)
                                    node = node.lastChild;
                            else
                                node = node.parentNode;
                            if (!node)
                                return null;
                        }
                        before = !forward;
                        if (verdict(this, node) === 1) {
                            this.#reference = node;
                            this.#before = before;
                            return node;
                        }
                    }
                }
                nextNode() { return this.#step(true); }
                previousNode() { return this.#step(false); }
                detach() {}
            };
            define("TreeWalker", TreeWalker);
            define("NodeIterator", NodeIterator);
            for (const [name, Kind] of [["createTreeWalker", TreeWalker], ["createNodeIterator", NodeIterator]])
                Object.defineProperty(document, name, { configurable: true, writable: true, value: (...args) => new Kind(MAKE, ...args) });
        };
        const installInterfaces = define => {
            const classOf = object => Object.getPrototypeOf(object).constructor;
            const parentClass = Kind => Object.getPrototypeOf(Kind.prototype).constructor;
            const expose = (name, Kind) => {
                Object.defineProperty(Kind, "name", { configurable: true, value: name });
                define(name, Kind);
            };
            const unmakeable = (name, Parent = Object) => ({ [name]: class extends Parent { constructor() { throw new TypeError("Illegal constructor"); } } })[name];
            const box = __lntParseHTML("<!DOCTYPE html><html><head><style>a { top: 0 }</style></head><body class=a><slot></slot></body></html>").document;
            const sheet = box.querySelector("style").sheet, body = box.body;
            expose("CharacterData", parentClass(classOf(box.createTextNode(""))));
            expose("Attr", classOf(body.getAttributeNode("class")));
            expose("NamedNodeMap", classOf(body.attributes));
            expose("DOMTokenList", classOf(body.classList));
            expose("DOMStringMap", classOf(body.dataset));
            expose("DocumentType", classOf(box.doctype));
            expose("Range", classOf(box.createRange()));
            expose("CSSStyleDeclaration", classOf(body.style));
            expose("HTMLSlotElement", classOf(box.querySelector("slot")));
            expose("CustomElementRegistry", classOf(g.customElements));
            expose("CSSStyleSheet", classOf(sheet));
            expose("StyleSheet", parentClass(g.CSSStyleSheet));
            let Rule = classOf(sheet.cssRules[0]);
            expose("CSSStyleRule", Rule);
            while (parentClass(Rule) !== Object)
                Rule = parentClass(Rule);
            expose("CSSRule", Rule);
            let Observed = g.HTMLElement;
            while (Observed && !Object.hasOwn(Observed, "observedAttributes"))
                Observed = Object.getPrototypeOf(Observed);
            if (Observed)
                Object.defineProperty(Observed, "observedAttributes", { configurable: true, writable: true, value: [] });
            const styleProto = Object.getPrototypeOf(box.querySelector("style"));
            for (const name of ["type", "media"])
                Object.defineProperty(styleProto, name, { configurable: true, enumerable: true,
                    get() { return this.getAttribute(name) ?? ""; }, set(value) { this.setAttribute(name, String(value)); } });
            define("reportError", error => {
                const message = String(error?.message ?? error);
                if (g.dispatchEvent(new g.ErrorEvent("error", { cancelable: true, message, error })))
                    N.report("Uncaught " + error, error);
            });
            define("CDATASection", unmakeable("CDATASection", g.Text));
            define("ProcessingInstruction", unmakeable("ProcessingInstruction", g.CharacterData));
            /* FIXME: the DOM library has one class for both kinds of list */
            define("HTMLCollection", class HTMLCollection { static [Symbol.hasInstance](o) { return o instanceof g.NodeList; } });
            define("HTMLMediaElement", class HTMLMediaElement extends g.HTMLElement {
                static [Symbol.hasInstance](o) { return !!o && o.nodeType === 1 && /^(audio|video)$/.test(o.localName); } });
            const Selection = unmakeable("Selection");
            define("Selection", Selection);
            Object.setPrototypeOf(g.getSelection(), Selection.prototype);
            const Window = function Window() { throw new TypeError("Illegal constructor"); };
            Window.prototype = Object.create(Object.getPrototypeOf(g), { constructor: { configurable: true, writable: true, value: Window } });
            for (const name of ["addEventListener", "removeEventListener", "dispatchEvent"])
                Object.defineProperty(Window.prototype, name, { configurable: true, writable: true, enumerable: true, value: g[name] });
            Object.setPrototypeOf(g, Window.prototype);
            define("Window", Window);
            const Plain = g.Event;
            define("UIEvent", class UIEvent extends Plain {});
            for (const name of ["MouseEvent", "KeyboardEvent", "FocusEvent", "InputEvent"])
                if (typeof g[name] === "function" && Object.getPrototypeOf(g[name].prototype) === Plain.prototype)
                    Object.setPrototypeOf(g[name].prototype, g.UIEvent.prototype);
            const DOMRectReadOnly = class DOMRectReadOnly {
                constructor(x = 0, y = 0, width = 0, height = 0) {
                    for (const [name, value] of Object.entries({ x, y, width, height }))
                        Object.defineProperty(this, name, { configurable: true, enumerable: true, writable: new.target !== DOMRectReadOnly, value: Number(value) });
                }
                get top() { return Math.min(this.y, this.y + this.height); }
                get right() { return Math.max(this.x, this.x + this.width); }
                get bottom() { return Math.max(this.y, this.y + this.height); }
                get left() { return Math.min(this.x, this.x + this.width); }
                toJSON() {
                    const { x, y, width, height, top, right, bottom, left } = this;
                    return { x, y, width, height, top, right, bottom, left };
                }
                static fromRect(from = {}) { return new this(from.x, from.y, from.width, from.height); }
            };
            define("DOMRectReadOnly", DOMRectReadOnly);
            define("DOMRect", class DOMRect extends DOMRectReadOnly {});
            let owner = document.createElement("div");
            while (owner && !Object.hasOwn(owner, "getBoundingClientRect"))
                owner = Object.getPrototypeOf(owner);
            const bounds = owner.getBoundingClientRect;
            owner.getBoundingClientRect = ({ getBoundingClientRect() { return g.DOMRect.fromRect(bounds.call(this)); } }).getBoundingClientRect;
        };
        const installDocumentMembers = define => {
            const collection = select => {
                const list = document.querySelectorAll(select);
                const named = name => list.find(el => el.id === name || el.getAttribute("name") === name) || null;
                for (const el of list)
                    for (const name of [el.id, el.getAttribute("name")])
                        if (name && !(name in list))
                            Object.defineProperty(list, name, { configurable: true, value: named(name) });
                Object.defineProperty(list, "item", { configurable: true, value: index => list[index >>> 0] || null });
                Object.defineProperty(list, "namedItem", { configurable: true, value: name => name === "" ? null : named(String(name)) });
                return list;
            };
            const read = (name, get, set) => Object.defineProperty(document, name, { configurable: true, enumerable: true, get, set });
            const call = (name, value) => Object.defineProperty(document, name, { configurable: true, writable: true, enumerable: true, value });
            for (const [name, select] of [["scripts", "script"], ["images", "img"], ["links", "a[href],area[href]"], ["anchors", "a[name]"],
                                          ["embeds", "embed"], ["plugins", "embed"], ["forms", "form"]])
                read(name, () => collection(select));
            for (const name of ["characterSet", "charset", "inputEncoding"])
                read(name, () => "UTF-8");
            read("contentType", () => "text/html");
            read("documentURI", () => pageUrl.href);
            read("domain", () => pageUrl.hostname, () => {});
            read("referrer", () => String(loadInfo.referrer || ""));
            read("lastModified", lastModified);
            read("scrollingElement", () => document.compatMode === "CSS1Compat" ? document.documentElement : document.body);
            read("dir", () => document.documentElement?.getAttribute("dir") ?? "", value => document.documentElement?.setAttribute("dir", value));
            read("fullscreenElement", () => null);
            read("fullscreenEnabled", () => false);
            call("getElementsByName", name => document.querySelectorAll("[name]").filter(el => el.getAttribute("name") === String(name)));
            call("hasFocus", () => !pageHidden);
            call("elementFromPoint", (x, y) => elementAt(+x || 0, +y || 0));
            call("adoptNode", node => {
                if (!node || !node.nodeType)
                    throw new TypeError("The value is not a node");
                if (node.nodeType === 9)
                    throw new g.DOMException("A document cannot be adopted.", "NotSupportedError");
                node.parentNode?.removeChild(node);
                for (const inside of [node, ...(node.querySelectorAll ? node.querySelectorAll("*") : [])])
                    for (const part of [inside, ...inside.childNodes || []])
                        part.ownerDocument = document;
                return node;
            });
            const create = document.createElement;
            call("createElement", ({ createElement(name, ...rest) {
                return create.call(document, String(name).replace(/[A-Z]+/g, part => part.toLowerCase()), ...rest);
            } }).createElement);
            const Kind = Object.getPrototypeOf(document).constructor;
            define("HTMLDocument", Kind === g.Document ? class HTMLDocument extends Kind {
                static [Symbol.hasInstance](o) { return o instanceof Kind; } } : Kind);
            define("origin", pageUrl.origin);
            define("isSecureContext", pageUrl.protocol === "https:" || /^(localhost|127(\.\d+){3}|\[::1\])$/.test(pageUrl.hostname));
            define("crossOriginIsolated", false);
        };
        const installElementProperties = define => {
            const classOf = tag => {
                let proto = Object.getPrototypeOf(document.createElement(tag));
                while (!Object.hasOwn(proto, "constructor"))
                    proto = Object.getPrototypeOf(proto);
                return proto;
            };
            const add = (tags, members) => {
                const descriptors = Object.getOwnPropertyDescriptors(members);
                for (const tag of tags.split(" "))
                    Object.defineProperties(classOf(tag), descriptors);
            };
            const reflect = (tags, names, get, set) => {
                for (const entry of names.split(" ")) {
                    const [name, attribute = name.toLowerCase()] = entry.split(":");
                    add(tags, { get [name]() { return get(this.getAttribute(attribute), this); }, set [name](value) { set(this, attribute, value); } });
                }
            };
            const put = (el, name, value) => el.setAttribute(name, String(value));
            const texts = (tags, names) => reflect(tags, names, text => text ?? "", put);
            const flags = (tags, names) => reflect(tags, names, text => text !== null, (el, name, value) => { el.toggleAttribute(name, !!value); });
            const urls = (tags, names) => reflect(tags, names, text => text === null ? "" : resolve(text) ?? text, put);
            const whole = (tags, names, missing, least) => reflect(tags, names, text => {
                const value = /^\s*[+-]?\d/.test(text ?? "") ? parseInt(text, 10) : NaN;
                return value >= least ? value : missing;
            }, (el, name, value) => put(el, name, Math.trunc(Number(value)) || 0));
            const choice = (tags, name, values, missing) => reflect(tags, name, text => values.includes(text?.toLowerCase()) ? text.toLowerCase() : missing, put);
            const orRemoved = (el, name, value) => { if (value === null || value === undefined) el.removeAttribute(name); else put(el, name, value); };
            const fail = (message, name) => { throw new g.DOMException(message, name); };
            const later = (el, type, fields = {}) => addTimer(() => dispatchIE(el, ieEvent(type, fields)), 0, [], false);
            const listOf = (items, more = {}) => {
                const named = name => items.find(el => el.id === name || el.getAttribute("name") === name) ?? null;
                for (const el of items)
                    for (const name of [el.id, el.getAttribute("name")])
                        if (name && !(name in items))
                            Object.defineProperty(items, name, { configurable: true, value: named(name) });
                const all = { item: index => items[index >>> 0] ?? null, namedItem: name => name === "" ? null : named(String(name)), ...more };
                for (const [name, value] of Object.entries(all))
                    Object.defineProperty(items, name, { configurable: true, writable: true, value });
                return items;
            };

            const LABELS = "button,input,meter,output,progress,select,textarea";
            const labelable = el => el.matches(LABELS) && el.getAttribute("type")?.toLowerCase() !== "hidden";
            const controlOf = label => {
                const id = label.getAttribute("for");
                const control = id === null ? label.querySelectorAll(LABELS).find(labelable) : label.ownerDocument.getElementById(id);
                return control && labelable(control) ? control : null;
            };
            add("label", { get control() { return controlOf(this); }, get form() { const control = controlOf(this); return control ? formOf(control) : null; } });
            add(LABELS.replaceAll(",", " "), { get labels() {
                return labelable(this) ? listOf(this.ownerDocument.querySelectorAll("label").filter(label => controlOf(label) === this)) : null; } });
            add("button fieldset input object output select textarea", { get form() { return formOf(this); } });
            add("legend", { get form() { return this.parentNode?.localName === "fieldset" ? formOf(this.parentNode) : null; } });

            const LISTED = "button,fieldset,input,object,output,select,textarea";
            const listed = el => el.localName !== "input" || (el.getAttribute("type") || "").toLowerCase() !== "image";
            const controlsOf = form => {
                const outside = form.id ? form.ownerDocument.querySelectorAll("[form]").filter(el => el.matches(LISTED) && !form.contains(el)) : [];
                const items = form.querySelectorAll(LISTED).filter(listed);
                return outside.length ? form.ownerDocument.querySelectorAll(LISTED).filter(el => listed(el) && formOf(el) === form) : items.filter(el => formOf(el) === form);
            };
            for (const form of document.querySelectorAll("form"))
                delete form.elements;
            const groupOf = items => {
                const chosen = () => items.find(el => el.type === "radio" && el.checked);
                Object.defineProperty(items, "value", { configurable: true, get: () => chosen()?.value ?? "",
                    set: value => { const next = items.find(el => el.type === "radio" && el.value === String(value)); if (next) next.checked = true; } });
                return listOf(items);
            };
            const controlNamed = (items, name) => {
                const found = items.filter(el => el.id === name || el.getAttribute("name") === name);
                return found.length > 1 ? groupOf(found) : found[0] ?? null;
            };
            add("form", {
                get elements() {
                    const items = controlsOf(this), names = new Set(items.flatMap(el => [el.id, el.getAttribute("name")]).filter(Boolean));
                    const list = listOf(items, { namedItem: name => name === "" ? null : controlNamed(items, String(name)) });
                    for (const name of names)
                        if (Object.hasOwn(list, name) ? list[name]?.nodeType === 1 : !(name in list))
                            Object.defineProperty(list, name, { configurable: true, value: controlNamed(items, name) });
                    return list;
                },
                get length() { return controlsOf(this).length; }
            });
            /* form.user and form[0] are the fields of a form: only names that a form does not have get here */
            const formClass = classOf("form"), fieldOf = (form, name) => {
                if (typeof name !== "string" || !name || form?.localName !== "form" || !(form instanceof g.HTMLElement))
                    return undefined;
                if (/^\d+$/.test(name))
                    return controlsOf(form)[name];
                const quoted = JSON.stringify(name), fields = "[name=" + quoted + "],[id=" + quoted + "]";
                return form.querySelector(fields) || form.ownerDocument.querySelector(fields) ? controlNamed(controlsOf(form), name) ?? undefined : undefined;
            };
            Object.setPrototypeOf(formClass, new Proxy(Object.create(Object.getPrototypeOf(formClass)), {
                get: (own, name, form) => name in own ? Reflect.get(own, name, form) : fieldOf(form, name)
            }));
            for (const form of document.querySelectorAll("form"))
                if (Object.hasOwn(form, "length"))
                    delete form.length;
            flags("form", "noValidate");
            choice("form", "autocomplete", ["on", "off"], "on");
            texts("form", "acceptCharset:accept-charset rel");
            add("fieldset", { get elements() { return listOf(this.querySelectorAll(LISTED).filter(listed)); }, get type() { return "fieldset"; } });
            flags("fieldset optgroup option", "disabled");
            texts("fieldset output object map", "name");
            texts("optgroup", "label");

            const TYPES = ["button", "checkbox", "color", "date", "datetime-local", "email", "file", "hidden", "image", "month", "number", "password",
                           "radio", "range", "reset", "search", "submit", "tel", "text", "time", "url", "week"];
            const typeOf = el => { const type = (el.getAttribute("type") || "").toLowerCase(); return TYPES.includes(type) ? type : "text"; };
            const cursorAtEnd = el => { const range = textSelection(el); range.start = range.end = String(el.value).length; };
            const numeric = el => /^(number|range)$/.test(typeOf(el)), dated = el => /^(date|month|week|time|datetime-local)$/.test(typeOf(el));
            const day = text => /^\d{4}-\d\d-\d\d$/.test(text) ? Date.parse(text + "T00:00:00Z") : NaN;
            const step = (el, by) => {
                if (!numeric(el))
                    fail("This form element is not steppable.", "InvalidStateError");
                const size = Number(el.getAttribute("step")) || 1, bound = name => el.getAttribute(name) ? Number(el.getAttribute(name)) : NaN;
                const least = bound("min"), most = bound("max"), base = least || 0, places = (String(size).split(".")[1] || "").length;
                let value = Number(el.value) || 0;
                const steps = (value - base) / size, whole = Math.round(steps);
                value = Math.abs(steps - whole) < 1e-9 ? base + (whole + by) * size : base + (by > 0 ? Math.floor(steps) + by : Math.ceil(steps) + by) * size;
                if (value > most)
                    value = base + Math.floor((most - base) / size) * size;
                el.value = Number((value < least ? least : value).toFixed(places));
            };
            const cloneElement = g.HTMLElement.prototype.cloneNode, copyTyped = (from, to) => { for (const kept of [fieldTexts, fieldTicks]) if (kept.has(from)) kept.set(to, kept.get(from)); };
            Object.defineProperty(g.HTMLElement.prototype, "cloneNode", { configurable: true, writable: true, enumerable: true, value: { cloneNode(deep) {
                const copy = cloneElement.call(this, deep), fields = deep ? this.querySelectorAll("input") : [];
                if (fields.some(field => fieldTexts.has(field) || fieldTicks.has(field)))
                    copy.querySelectorAll("input").forEach((field, index) => copyTyped(fields[index], field));
                return copy;
            } }.cloneNode });
            define("FileList", class FileList { constructor() { throw new TypeError("Illegal constructor"); } });
            const noFiles = Object.create(g.FileList.prototype, { length: { value: 0 }, item: { value: () => null }, [Symbol.iterator]: { value: [][Symbol.iterator] } });
            add("input", {
                get type() { return typeOf(this); },
                set type(value) { put(this, "type", value); },
                get value() {
                    const type = typeOf(this), text = this.getAttribute("value");
                    if (type === "file")
                        return "";
                    if (/^(checkbox|radio)$/.test(type))
                        return text ?? "on";
                    return /^(hidden|submit|image|reset|button)$/.test(type) ? text ?? "" : fieldTexts.get(this) ?? text ?? "";
                },
                set value(value) {
                    const type = typeOf(this), text = value === null ? "" : String(value);
                    if (/^(checkbox|radio|hidden|submit|image|reset|button)$/.test(type))
                        this.setAttribute("value", text);
                    else if (type !== "file") {
                        const next = type === "number" && !Number.isFinite(parseFloat(text)) ? "" : text.replace(/[\r\n]/g, ""), changed = next !== this.value;
                        fieldTexts.set(this, next);
                        if (changed)
                            cursorAtEnd(this);
                    }
                },
                get valueAsNumber() { return this.value === "" ? NaN : numeric(this) ? Number(this.value) : typeOf(this) === "date" ? day(this.value) : NaN; },
                set valueAsNumber(value) {
                    if (typeOf(this) === "date")
                        this.valueAsDate = isNaN(value) ? null : new Date(value);
                    else if (numeric(this))
                        this.value = isNaN(value) ? "" : value;
                    else
                        fail("This input element does not support Number values.", "InvalidStateError");
                },
                get valueAsDate() { const time = typeOf(this) === "date" ? day(this.value) : NaN; return isNaN(time) ? null : new Date(time); },
                set valueAsDate(value) {
                    if (typeOf(this) !== "date")
                        fail("This input element does not support Date values.", "InvalidStateError");
                    this.value = value === null ? "" : value.toISOString().slice(0, 10);
                },
                cloneNode(deep) { const copy = cloneElement.call(this, deep); copyTyped(this, copy); return copy; },
                /* TODO: the files that the user picks */
                get files() { return typeOf(this) === "file" ? noFiles : null; },
                get list() { const list = this.ownerDocument.getElementById(this.getAttribute("list") || ""); return list?.localName === "datalist" ? list : null; },
                stepUp(count = 1) { step(this, Number(count)); },
                stepDown(count = 1) { step(this, -Number(count)); }
            });
            const states = new WeakMap();
            Object.defineProperty(classOf("input"), "indeterminate", { configurable: true, enumerable: true,
                get() { return !!states.get(this); }, set(value) { states.set(this, !!value); } });
            texts("input", "defaultValue:value min max step pattern accept alt dirName formTarget");
            texts("input textarea select", "autocomplete name");
            texts("input textarea", "placeholder");
            flags("input", "multiple formNoValidate");
            flags("input textarea select", "required");
            flags("input textarea", "readOnly");
            whole("input textarea", "maxLength minLength", -1, 0);
            whole("input", "size", 20, 1);
            urls("input", "src");
            urls("input button", "formAction");
            texts("button", "value formTarget");
            flags("button", "formNoValidate");

            add("textarea", { get type() { return "textarea"; } });
            choice("button", "type", ["submit", "reset", "button"], "submit");
            const textual = el => el.localName === "textarea" || /^(text|search|url|tel|password)$/.test(typeOf(el));
            const mustBeText = el => { if (!textual(el)) fail("The input element's type does not support selection.", "InvalidStateError"); };
            const select = (el, start, end, way) => {
                const range = textSelection(el);
                range.end = selectionBound(el, end);
                range.start = Math.min(selectionBound(el, start), range.end);
                range.way = way === "forward" || way === "backward" ? way : "none";
                later(el, "select");
            };
            /* TODO: the selection of the field on the screen */
            add("input textarea", {
                get selectionStart() { return textual(this) ? selectionBound(this, textSelection(this).start) : null; },
                set selectionStart(value) { mustBeText(this); select(this, value, Math.max(value, this.selectionEnd), this.selectionDirection); },
                get selectionEnd() { return textual(this) ? selectionBound(this, textSelection(this).end) : null; },
                set selectionEnd(value) { mustBeText(this); select(this, Math.min(value, this.selectionStart), value, this.selectionDirection); },
                get selectionDirection() { return textual(this) ? textSelection(this).way || "none" : null; },
                set selectionDirection(value) { mustBeText(this); textSelection(this).way = String(value); },
                select() { if (textual(this)) select(this, 0, String(this.value).length); },
                setSelectionRange(start, end, way) { mustBeText(this); select(this, start, end, way); },
                setRangeText(text, start = this.selectionStart, end = this.selectionEnd, mode = "preserve") {
                    mustBeText(this);
                    if (start > end)
                        fail("The start is after the end.", "IndexSizeError");
                    const { selectionStart: first, selectionEnd: last, value } = this, from = selectionBound(this, start), to = selectionBound(this, end);
                    text = String(text);
                    this.value = value.slice(0, from) + text + value.slice(to);
                    const moved = (at, edge) => at > to ? at + text.length - (to - from) : at > from ? edge : at, after = from + text.length;
                    const [a, b] = { select: [from, after], start: [from, from], end: [after, after] }[mode] ?? [moved(first, from), moved(last, after)];
                    select(this, a, b);
                }
            });
            add("textarea", {
                get defaultValue() { return controlDefault(this); },
                set defaultValue(value) { this.textContent = String(value); },
                get textLength() { return String(this.value).length; }
            });
            whole("textarea", "rows", 2, 1);
            whole("textarea", "cols", 20, 1);
            texts("textarea", "wrap");

            const emptied = new WeakSet();
            const indexOf = list => emptied.has(list) && !optionsOf(list).some(o => o.hasAttribute("selected")) ? -1 : pickedIndex(list);
            const mark = (option, on) => { if (option.hasAttribute("selected") !== on) option.toggleAttribute("selected", on); };
            const choose = (list, option) => {
                keepDefaults(list);
                for (const other of optionsOf(list))
                    mark(other, other === option);
                if (option)
                    emptied.delete(list);
                else
                    emptied.add(list);
            };
            const textOf = option => option.textContent.replace(/[\t\n\f\r ]+/g, " ").trim();
            add("option", {
                get text() { return textOf(this); },
                set text(value) { this.textContent = String(value); },
                get value() { return this.getAttribute("value") ?? textOf(this); },
                set value(value) { put(this, "value", value); },
                get label() { return this.getAttribute("label") || textOf(this); },
                set label(value) { put(this, "label", value); },
                get index() { const list = selectOf(this); return list ? optionsOf(list).indexOf(this) : 0; },
                get form() { const list = selectOf(this); return list ? formOf(list) : null; },
                get defaultSelected() { return controlDefault(this); },
                set defaultSelected(value) { controlDefaults.set(this, !!value); mark(this, !!value); },
                get selected() {
                    const list = selectOf(this);
                    return !list || multipleSelect(list) ? this.hasAttribute("selected") : optionsOf(list)[indexOf(list)] === this;
                },
                set selected(value) {
                    const list = selectOf(this);
                    if (list && !multipleSelect(list) && value)
                        choose(list, this);
                    else {
                        keepDefaults(list || this);
                        mark(this, !!value);
                    }
                }
            });
            const chosen = list => optionsOf(list).filter(o => o.selected);
            const insert = (list, option, before = null) => {
                const next = typeof before === "number" ? optionsOf(list)[before] ?? null : before;
                (next ? next.parentNode : list).insertBefore(option, next);
            };
            const optionList = list => {
                const items = listOf(list.querySelectorAll("option").filter(o => selectOf(o) === list), {
                    add: (option, before) => insert(list, option, before), remove: index => { items[index]?.remove(); } });
                Object.defineProperty(items, "selectedIndex", { configurable: true, get: () => indexOf(list), set: value => { list.selectedIndex = value; } });
                return items;
            };
            const removeElement = g.HTMLElement.prototype.remove;
            add("select", {
                get options() { return optionList(this); },
                get selectedOptions() { return listOf(this.querySelectorAll("option").filter(o => selectOf(o) === this && o.selected)); },
                get selectedIndex() { return multipleSelect(this) ? optionsOf(this).findIndex(o => o.selected) : indexOf(this); },
                set selectedIndex(value) { choose(this, optionsOf(this)[Math.trunc(value)] ?? null); },
                get value() { return chosen(this)[0]?.value ?? ""; },
                set value(value) { choose(this, optionsOf(this).find(o => o.value === String(value)) ?? null); },
                get type() { return multipleSelect(this) ? "select-multiple" : "select-one"; },
                get length() { return optionsOf(this).length; },
                set length(value) {
                    const options = optionsOf(this);
                    for (let i = options.length; i < value; i++)
                        this.appendChild(document.createElement("option"));
                    for (const option of options.slice(value))
                        option.remove();
                },
                add(option, before) { insert(this, option, before); },
                item(index) { return this.options.item(index); },
                namedItem(name) { return this.options.namedItem(name); },
                remove(index) {
                    if (arguments.length)
                        optionsOf(this)[index]?.remove();
                    else
                        removeElement.call(this);
                }
            });
            flags("select", "multiple");
            whole("select", "size", 0, 0);
            const Option = function Option(text = "", value, defaultSelected = false, selected = false) {
                const option = document.createElement("option");
                if (text !== "")
                    option.textContent = String(text);
                if (value !== undefined)
                    option.setAttribute("value", String(value));
                if (defaultSelected || selected)
                    option.setAttribute("selected", "");
                controlDefaults.set(option, !!defaultSelected);
                return option;
            };
            Option.prototype = classOf("option");
            define("Option", Option);
            add("datalist", { get options() { return listOf(this.querySelectorAll("option")); } });
            add("output", {
                get value() { return this.textContent; },
                set value(value) { this.textContent = String(value); },
                get type() { return "output"; }
            });

            const linkOf = el => { try { return new URL(rawAttribute(el, "href") ?? "http:", document.baseURI || pageUrl.href); } catch (e) { return null; } };
            for (const part of ["protocol", "username", "password", "host", "hostname", "port", "pathname", "search", "hash"])
                add("a area", {
                    get [part]() { const url = this.hasAttribute("href") ? linkOf(this) : null; return url ? url[part] : part === "protocol" ? ":" : ""; },
                    set [part](value) {
                        const url = this.hasAttribute("href") ? linkOf(this) : null;
                        if (!url)
                            return;
                        url[part] = String(value);
                        this.setAttribute("href", url.href);
                    }
                });
            urls("a area", "href");
            add("a area", { get origin() { return this.hasAttribute("href") ? linkOf(this)?.origin ?? "" : ""; } });
            /* the DOM library writes the HTML of an element with its toString */
            let writing = 0;
            const written = (owner, name, kind) => {
                const descriptor = Object.getOwnPropertyDescriptor(owner, name), write = descriptor[kind];
                if (wrapped.has(write))
                    return;
                descriptor[kind] = { [name](...args) {
                    writing++;
                    try { return write.apply(this, args); } finally { writing--; }
                } }[name];
                wrapped.add(descriptor[kind]);
                Object.defineProperty(owner, name, descriptor);
            };
            const wrapped = new WeakSet(), shadowHost = document.createElement("div");
            for (const node of [document, document.createDocumentFragment(), shadowHost.attachShadow({ mode: "open" }), document.createElementNS("http://www.w3.org/2000/svg", "g"),
                                ...["div", "a", "template", "script", "style", "textarea", "title"].map(tag => document.createElement(tag))])
                for (let owner = node; owner && owner !== Object.prototype; owner = Object.getPrototypeOf(owner))
                    for (const name of ["innerHTML", "outerHTML"])
                        if (Object.getOwnPropertyDescriptor(owner, name)?.get)
                            written(owner, name, "get");
            Object.defineProperty(g.XMLSerializer.prototype, "serializeToString", { configurable: true, writable: true, enumerable: true,
                value: ({ serializeToString(node) {
                    if (!node || !node.nodeType)
                        throw new TypeError("The value is not a node");
                    writing++;
                    try {
                        const text = node.nodeType === 11 ? [...node.childNodes].join("") : node.toString(), root = node.nodeType === 1 && node.namespaceURI;
                        return root && !node.hasAttribute("xmlns") ? text.replace(/^<[^\s\/>]+/, tag => tag + " xmlns=\"" + root + "\"") : text;
                    } finally { writing--; }
                } }).serializeToString });
            const elementText = document.createElement("a").toString;
            add("a area", { toString() { return writing ? elementText.call(this) : this.href; } });
            add("a", { get text() { return this.textContent; }, set text(value) { this.textContent = String(value); } });
            texts("a area", "hreflang ping referrerPolicy target download rel");
            texts("area", "alt coords shape");

            const SUPPORTED = { link: ["alternate", "icon", "modulepreload", "stylesheet"], a: ["noopener", "noreferrer"] };
            const TokenList = class DOMTokenList {
                #el; #name;
                constructor(el, name) { this.#el = el; this.#name = name; }
                get #all() { return [...new Set((this.#el.getAttribute(this.#name) ?? "").split(/\s+/).filter(Boolean))]; }
                #put(all) { this.#el.setAttribute(this.#name, all.join(" ")); }
                get length() { return this.#all.length; }
                get value() { return this.#el.getAttribute(this.#name) ?? ""; }
                set value(value) { this.#el.setAttribute(this.#name, String(value)); }
                item(index) { return this.#all[index] ?? null; }
                contains(token) { return this.#all.includes(String(token)); }
                add(...tokens) { this.#put([...new Set([...this.#all, ...tokens.map(String)])]); }
                remove(...tokens) { const gone = tokens.map(String); this.#put(this.#all.filter(token => !gone.includes(token))); }
                toggle(token, force = !this.contains(token)) { if (force) this.add(token); else this.remove(token); return !!force; }
                replace(token, next) { const found = this.contains(token); if (found) this.#put([...new Set(this.#all.map(t => t === String(token) ? String(next) : t))]); return found; }
                supports(token) { return (SUPPORTED[this.#el.localName] ?? SUPPORTED.a).includes(String(token).toLowerCase()); }
                forEach(step, self) { this.#all.forEach((token, index) => step.call(self, token, index, this)); }
                keys() { return this.#all.keys(); }
                values() { return this.#all.values(); }
                entries() { return this.#all.entries(); }
                [Symbol.iterator]() { return this.#all.values(); }
                toString() { return this.value; }
            };
            const tokenLists = new WeakMap();
            const relList = { get relList() {
                if (!tokenLists.has(this))
                    tokenLists.set(this, new Proxy(new TokenList(this, "rel"), { get(list, name) {
                        if (typeof name === "string" && /^\d+$/.test(name))
                            return list.item(name) ?? undefined;
                        const value = Reflect.get(list, name, list);
                        return typeof value === "function" ? value.bind(list) : value;
                    }, set(list, name, value) { return Reflect.set(list, name, value, list); } }));
                return tokenLists.get(this);
            } };
            add("a area link", relList);
            texts("link", "as integrity referrerPolicy imageSrcset imageSizes fetchPriority");
            flags("script", "noModule");
            texts("script", "integrity charset fetchPriority");
            reflect("img link script audio video", "crossOrigin", text => text === null ? null : text.toLowerCase() === "use-credentials" ? "use-credentials" : "anonymous", orRemoved);
            choice("img", "loading", ["lazy", "eager"], "auto");
            choice("img", "decoding", ["sync", "async"], "auto");
            texts("img", "useMap fetchPriority referrerPolicy");
            flags("img", "isMap");

            const rowsOf = section => section.children.filter(el => el.localName === "tr");
            const elementsOf = (el, names) => listOf(el.querySelectorAll(names).filter(child => child.parentNode === el));
            const place = (items, index, count = items.length) => {
                index = Math.trunc(index);
                if (index < -1 || index > count)
                    fail("The index is not in the range.", "IndexSizeError");
                return index === -1 || index === count ? null : items[index];
            };
            const dropAt = (items, index) => {
                if (index === -1 && !items.length)
                    return;
                (items[index === -1 ? items.length - 1 : index] ?? fail("The index is not in the range.", "IndexSizeError")).remove();
            };
            const partOf = (table, name) => table.children.find(el => el.localName === name) ?? null;
            const makePart = (table, name, before) => {
                const made = document.createElement(name);
                table.insertBefore(made, before);
                return made;
            };
            const headPlace = table => table.children.find(el => !/^(caption|colgroup)$/.test(el.localName)) ?? null;
            const setPart = (table, name, value, before) => { partOf(table, name)?.remove(); if (value) table.insertBefore(value, before()); };
            add("table", {
                get rows() { const all = tableRows(this); return listOf(this.querySelectorAll("tr").filter((row, index, found) => index < all.length).map((row, index) => all[index])); },
                get tBodies() { return elementsOf(this, "tbody"); },
                get tHead() { return partOf(this, "thead"); },
                set tHead(value) { setPart(this, "thead", value, () => headPlace(this)); },
                get tFoot() { return partOf(this, "tfoot"); },
                set tFoot(value) { setPart(this, "tfoot", value, () => null); },
                get caption() { return partOf(this, "caption"); },
                set caption(value) { setPart(this, "caption", value, () => this.firstChild); },
                createTHead() { return this.tHead ?? makePart(this, "thead", headPlace(this)); },
                createTFoot() { return this.tFoot ?? makePart(this, "tfoot", null); },
                createCaption() { return this.caption ?? makePart(this, "caption", this.firstChild); },
                createTBody() { return makePart(this, "tbody", this.tBodies.at(-1)?.nextSibling ?? null); },
                deleteTHead() { this.tHead?.remove(); },
                deleteTFoot() { this.tFoot?.remove(); },
                deleteCaption() { this.caption?.remove(); },
                insertRow(index = -1) {
                    const rows = tableRows(this), next = place(rows, index), row = document.createElement("tr");
                    if (next)
                        next.parentNode.insertBefore(row, next);
                    else
                        (rows.at(-1)?.parentNode ?? this.tBodies.at(-1) ?? this.createTBody()).appendChild(row);
                    return row;
                },
                deleteRow(index) { dropAt(tableRows(this), index); }
            });
            add("tbody", {
                get rows() { return elementsOf(this, "tr"); },
                insertRow(index = -1) { return this.insertBefore(document.createElement("tr"), place(rowsOf(this), index)); },
                deleteRow(index) { dropAt(rowsOf(this), index); }
            });
            add("tr", {
                get cells() { return elementsOf(this, "td,th"); },
                get rowIndex() { const table = this.closest("table"); return table ? tableRows(table).indexOf(this) : -1; },
                get sectionRowIndex() { return this.parentNode ? rowsOf(this.parentNode).indexOf(this) : -1; },
                insertCell(index = -1) { return this.insertBefore(document.createElement("td"), place(rowCells(this), index)); },
                deleteCell(index) { dropAt(rowCells(this), index); }
            });
            add("td", { get cellIndex() { return this.parentNode?.localName === "tr" ? rowCells(this.parentNode).indexOf(this) : -1; } });

            const openDetails = (el, open) => {
                if (el.hasAttribute("open") === open)
                    return;
                el.toggleAttribute("open", open);
                later(el, "toggle", { oldState: open ? "closed" : "open", newState: open ? "open" : "closed" });
            };
            add("details", { get open() { return this.hasAttribute("open"); }, set open(value) { openDetails(this, !!value); } });
            texts("details", "name");
            const results = new WeakMap();
            const showDialog = (el, modal) => {
                if (el.hasAttribute("open")) {
                    if (modalDialogs.has(el) === modal)
                        return;
                    fail("The dialog is already open.", "InvalidStateError");
                }
                if (modal && !el.isConnected)
                    fail("The dialog is not in a document.", "InvalidStateError");
                el.toggleAttribute("open", true);
                if (modal)
                    modalDialogs.add(el);
                (el.querySelector("[autofocus]") ?? el.querySelectorAll("a[href],button,input,select,textarea,[tabindex]").find(o => !o.disabled) ?? el).focus();
            };
            flags("dialog", "open");
            add("dialog", {
                get returnValue() { return results.get(this) ?? ""; },
                set returnValue(value) { results.set(this, String(value)); },
                show() { showDialog(this, false); },
                showModal() { showDialog(this, true); },
                close(result) {
                    if (!this.hasAttribute("open"))
                        return;
                    this.toggleAttribute("open", false);
                    modalDialogs.delete(this);
                    if (result !== undefined)
                        results.set(this, String(result));
                    later(this, "close");
                }
            });

            /* No sound or video is played: a page gets the answers of a browser that knows none of the formats */
            const sounds = new WeakMap(), sound = el => { if (!sounds.has(el)) sounds.set(el, { muted: el.hasAttribute("muted"), volume: 1, rate: 1, first: 1 }); return sounds.get(el); };
            const noTimes = { length: 0, start() { fail("The index is not in the range.", "IndexSizeError"); }, end() { fail("The index is not in the range.", "IndexSizeError"); } };
            add("audio video", {
                get paused() { return true; }, get ended() { return false; }, get seeking() { return false; }, get duration() { return NaN; }, get error() { return null; },
                get readyState() { return 0; }, get networkState() { return this.currentSrc ? 3 : 0; },
                get buffered() { return noTimes; }, get played() { return noTimes; }, get seekable() { return noTimes; }, get textTracks() { return []; },
                get currentSrc() { return this.src || this.querySelector("source")?.src || ""; },
                get currentTime() { return 0; }, set currentTime(value) {},
                get muted() { return sound(this).muted; },
                set muted(value) { if (sound(this).muted !== !!value) { sound(this).muted = !!value; later(this, "volumechange"); } },
                get volume() { return sound(this).volume; },
                set volume(value) {
                    if (!(value >= 0 && value <= 1))
                        fail("The volume provided is outside the range [0, 1].", "IndexSizeError");
                    sound(this).volume = Number(value);
                    later(this, "volumechange");
                },
                get playbackRate() { return sound(this).rate; }, set playbackRate(value) { sound(this).rate = Number(value); },
                get defaultPlaybackRate() { return sound(this).first; }, set defaultPlaybackRate(value) { sound(this).first = Number(value); },
                play() { return Promise.reject(new g.DOMException("The element has no supported sources.", "NotSupportedError")); },
                pause() {}, load() {}, canPlayType() { return ""; }
            });
            flags("audio video", "autoplay loop controls defaultMuted:muted");
            flags("video", "playsInline");
            urls("audio video", "src");
            urls("video", "poster");
            choice("audio video", "preload", ["none", "metadata", "auto"], "metadata");
            whole("video", "width height", 0, 0);
            add("video", { get videoWidth() { return 0; }, get videoHeight() { return 0; } });
            const Audio = function Audio(address) {
                const audio = document.createElement("audio");
                audio.setAttribute("preload", "auto");
                if (address !== undefined)
                    audio.setAttribute("src", String(address));
                return audio;
            };
            Audio.prototype = classOf("audio");
            define("Audio", Audio);

            const numberOf = (el, name, missing) => { const value = parseFloat(el.getAttribute(name)); return Number.isFinite(value) ? value : missing; };
            const between = (value, least, most) => Math.min(Math.max(value, least), most);
            const numbers = (tags, name, get) => add(tags, { get [name]() { return get(this); }, set [name](value) { put(this, name, Number(value)); } });
            const most = el => { const value = numberOf(el, "max", 1); return value > 0 ? value : 1; };
            numbers("progress", "max", most);
            numbers("progress", "value", el => between(numberOf(el, "value", 0), 0, most(el)));
            add("progress", { get position() { return this.hasAttribute("value") ? this.value / this.max : -1; } });
            numbers("meter", "min", el => numberOf(el, "min", 0));
            numbers("meter", "max", el => Math.max(numberOf(el, "max", 1), el.min));
            numbers("meter", "value", el => between(numberOf(el, "value", 0), el.min, el.max));
            numbers("meter", "low", el => between(numberOf(el, "low", el.min), el.min, el.max));
            numbers("meter", "high", el => between(numberOf(el, "high", el.max), el.low, el.max));
            numbers("meter", "optimum", el => between(numberOf(el, "optimum", (el.min + el.max) / 2), el.min, el.max));

            flags("ol", "reversed");
            texts("time", "dateTime");
            texts("source", "media");
            texts("track", "kind srclang label");
            urls("track embed", "src");
            urls("object", "data");
            texts("object embed", "type");
            add("map", { get areas() { return listOf(this.querySelectorAll("area")); } });

            const all = members => Object.defineProperties(g.HTMLElement.prototype, Object.getOwnPropertyDescriptors(members));
            for (const [name, attribute, missing] of [["inputMode", "inputmode", ""], ["enterKeyHint", "enterkeyhint", ""], ["autocapitalize", "autocapitalize", ""]])
                all({ get [name]() { return this.getAttribute(attribute) ?? missing; }, set [name](value) { put(this, attribute, value); } });
            const ARIA = "Atomic AutoComplete BrailleLabel BrailleRoleDescription Busy Checked ColCount ColIndex ColIndexText ColSpan Current Description Disabled " +
                "Expanded HasPopup Hidden Invalid KeyShortcuts Label Level Live Modal MultiLine MultiSelectable Orientation Placeholder PosInSet Pressed ReadOnly " +
                "Relevant Required RoleDescription RowCount RowIndex RowIndexText RowSpan Selected SetSize Sort ValueMax ValueMin ValueNow ValueText";
            const ariaNames = ["role", ...ARIA.split(" ").map(name => "aria" + name)], ariaAttribute = name => name === "role" ? name : "aria-" + name.slice(4).toLowerCase();
            for (const name of ariaNames)
                all({ get [name]() { return this.getAttribute(ariaAttribute(name)); }, set [name](value) { orRemoved(this, ariaAttribute(name), value); } });
            all({
                get translate() { const owner = this.closest("[translate]"); return !owner || owner.getAttribute("translate").toLowerCase() !== "no"; },
                set translate(value) { put(this, "translate", value ? "yes" : "no"); },
                checkVisibility(options = {}) {
                    if (!this.isConnected)
                        return false;
                    for (let el = this; el && el.nodeType === 1; el = el.parentElement) {
                        const style = g.getComputedStyle(el);
                        if (style.display === "none" || foldedAway(el) || (options.opacityProperty || options.checkOpacity) && Number(style.opacity) === 0)
                            return false;
                    }
                    return !(options.visibilityProperty || options.checkVisibilityCSS) || g.getComputedStyle(this).visibility === "visible";
                },
                /* TODO: the pointer stays with the element that it is over */
                setPointerCapture() {}, releasePointerCapture() {}, hasPointerCapture() { return false; }
            });

            const internals = new WeakSet();
            const Internals = class ElementInternals {
                #host; #problem = ""; #flags = {};
                constructor(host) {
                    if (!(host instanceof g.HTMLElement) || !internals.has(host))
                        throw new TypeError("Illegal constructor");
                    this.#host = host;
                    customStates.set(host, this.states = new Set());
                    for (const name of ariaNames)
                        this[name] = null;
                }
                get shadowRoot() { return this.#host.shadowRoot; }
                get form() { return formOf(this.#host); }
                get labels() { return listOf(this.#host.ownerDocument.querySelectorAll("label").filter(label => label.getAttribute("for") === this.#host.id)); }
                get validity() { return { ...this.#flags, valid: !Object.values(this.#flags).some(Boolean) }; }
                get validationMessage() { return this.#problem; }
                get willValidate() { return true; }
                /* TODO: the form does not send this value */
                setFormValue() {}
                setValidity(flags = {}, message = "") { this.#flags = { ...flags }; this.#problem = this.validity.valid ? "" : String(message); }
                checkValidity() { return this.validity.valid || (dispatchIE(this.#host, ieEvent("invalid", {})), false); }
                reportValidity() { return this.checkValidity(); }
            };
            define("ElementInternals", Internals);
            all({ attachInternals() {
                if (!this.localName.includes("-") || internals.has(this))
                    fail("The element has its internals already or is not a custom element.", "NotSupportedError");
                internals.add(this);
                return new Internals(this);
            } });
        };
        /* the states that the DOM library does not know, or reads from the attributes only */
        const installSelectorStates = define => {
            const is = (el, names) => names.split(" ").includes(el.localName);
            const typeOf = el => el.localName === "input" ? String(el.getAttribute("type") || "text").toLowerCase() : "";
            const disabled = el => {
                if (!is(el, "button input select textarea option optgroup fieldset"))
                    return false;
                if (el.hasAttribute("disabled"))
                    return true;
                if (is(el, "option optgroup"))
                    return el.localName === "option" && el.parentNode?.localName === "optgroup" && el.parentNode.hasAttribute("disabled");
                for (let child = el, set = el.parentNode; set; child = set, set = set.parentNode)
                    if (set.localName === "fieldset" && set.hasAttribute("disabled") && child !== [...set.children].find(c => c.localName === "legend"))
                        return true;
                return false;
            };
            const focused = el => el.localName !== "body" && el.ownerDocument.activeElement === el;
            const fieldValid = el => disabled(el) || el.validity.valid;
            const validity = el => is(el, "input select textarea") ? fieldValid(el)
                : is(el, "form fieldset") ? [...el.querySelectorAll("input,select,textarea")].every(fieldValid) : null;
            const never = el => false;
            const direction = el => {
                const owner = el.closest("[dir]");
                return owner && owner.getAttribute("dir").trim().toLowerCase() === "rtl" ? "rtl" : "ltr";
            };
            const radios = el => [...(el.closest("form") || el.ownerDocument).querySelectorAll("input")]
                .filter(o => typeOf(o) === "radio" && o.getAttribute("name") === el.getAttribute("name"));
            Object.defineProperty(g.HTMLInputElement.prototype, "checked", { configurable: true, enumerable: true,
                get() { return fieldTicks.get(this) ?? this.hasAttribute("checked"); },
                set(value) {
                    if (value && typeOf(this) === "radio" && this.getAttribute("name"))
                        for (const other of radios(this))
                            fieldTicks.set(other, false);
                    fieldTicks.set(this, !!value);
                } });
            Object.defineProperty(g.HTMLInputElement.prototype, "defaultChecked", { configurable: true, enumerable: true,
                get() { return this.hasAttribute("checked"); }, set(value) { this.toggleAttribute("checked", !!value); } });
            define("__lntPseudos", {
                __proto__: null,
                /* the library prefers its own text for these names to a function */
                checked: ":-lnt-checked", disabled: ":-lnt-disabled", enabled: ":-lnt-enabled",
                "-lnt-checked": el => el.localName === "option" ? !!el.selected : /^(checkbox|radio)$/.test(typeOf(el)) && el.checked,
                "-lnt-disabled": disabled,
                "-lnt-enabled": el => is(el, "button input select textarea option optgroup fieldset") && !disabled(el),
                focus: focused,
                "focus-visible": focused,
                "focus-within": el => {
                    const active = el.ownerDocument.activeElement;
                    return !!active && focused(active) && el.contains(active);
                },
                target: el => {
                    if (el.ownerDocument !== document || pageUrl.hash.length < 2 || !el.id)
                        return false;
                    try { return el.id === decodeURIComponent(pageUrl.hash.slice(1)); } catch (e) { return false; }
                },
                "placeholder-shown": el => is(el, "input textarea") && el.hasAttribute("placeholder") && !el.value,
                valid: el => validity(el) === true,
                invalid: el => validity(el) === false,
                indeterminate: el => typeOf(el) === "checkbox" ? el.indeterminate === true
                    : typeOf(el) === "radio" ? !radios(el).some(o => o.checked) : el.localName === "progress" && !el.hasAttribute("value"),
                open: el => is(el, "dialog details") && el.hasAttribute("open"),
                defined: el => !el.localName.includes("-") || !!g.customElements.get(el.localName),
                dir: (el, name) => direction(el) === name.trim().toLowerCase(),
                state: (el, name) => !!customStates.get(el)?.has(name.trim()),
                modal: el => modalDialogs.has(el),
                /* TODO: popovers, the full screen and fields that the user changed */
                "popover-open": never, fullscreen: never, "-webkit-full-screen": never, "user-valid": never, "user-invalid": never,
                autofill: never, "-webkit-autofill": never, host: never
            });
        };
        const installBrowserObjects = () => {
            const define = (name, value) => Object.defineProperty(g, name, { configurable: true, writable: true, enumerable: false, value });
            const NAMES = { IndexSizeError: 1, HierarchyRequestError: 3, WrongDocumentError: 4, InvalidCharacterError: 5, NotFoundError: 8,
                            NotSupportedError: 9, InvalidStateError: 11, SyntaxError: 12, NamespaceError: 14, SecurityError: 18, NetworkError: 19,
                            AbortError: 20, QuotaExceededError: 22, TimeoutError: 23, InvalidNodeTypeError: 24, DataCloneError: 25 };
            const PageException = class DOMException extends Error {
                #name;
                constructor(message = "", name = "Error") { super(String(message)); this.#name = String(name); }
                get name() { return this.#name; }
                get code() { return Object.hasOwn(NAMES, this.#name) ? NAMES[this.#name] : 0; }
                static [Symbol.hasInstance](o) { return o !== null && typeof o === "object" && (#name in o || domErrors.has(o)); }
            };
            define("DOMException", PageException);
            installPageEvents();
            installPerformance(PageException);
            installConsole();
            installNamedElements();
            installAnimations(define, PageException);
            installWalkers(define);
            installInterfaces(define);
            installTagClasses(define);
            installElementProperties(define);
            installSelectorStates(define);
            Object.defineProperty(g.HTMLScriptElement, "supports", { configurable: true, writable: true, enumerable: true,
                value: type => ["classic", "module", "importmap"].includes(String(type)) });
            installDocumentMembers(define);
            const parser = g.DOMParser.prototype, parseText = parser.parseFromString;
            Object.defineProperty(parser, "parseFromString", { configurable: true, writable: true, enumerable: true, value: ({ parseFromString(text, type) {
                let made = parseText.call(this, text, type);
                if (type === "text/html") {
                    if (!made.documentElement)
                        made = parseText.call(this, "<html><head></head><body>" + text + "</body></html>", type);
                    impliedTags(made);
                }
                return made;
            } }).parseFromString });
            delete g.ActiveXObject;
            for (let owner = document; owner && owner !== Object.prototype; owner = Object.getPrototypeOf(owner))
                for (const name of ["attachEvent", "detachEvent"])
                    delete owner[name];
            for (let owner = document.createElement("div"); owner && owner !== Object.prototype; owner = Object.getPrototypeOf(owner))
                for (const name of ["attachEvent", "detachEvent"])
                    delete owner[name];
            delete BaseError.prototype.number;
            Object.defineProperty(g, Symbol.toStringTag, { configurable: true, value: "Window" });
            Object.defineProperty(document, Symbol.toStringTag, { configurable: true, value: "HTMLDocument" });
            for (const name of ["attachEvent", "detachEvent", "execScript", "XDomainRequest", "Enumerator", "VBArray", "CollectGarbage", "ScriptEngine",
                                "ScriptEngineMajorVersion", "ScriptEngineMinorVersion", "ScriptEngineBuildVersion"])
                delete g[name];
            for (const [name, tag] of [["HTMLIFrameElement", "iframe"], ["HTMLCanvasElement", "canvas"], ["HTMLOptionElement", "option"],
                                       ["HTMLLabelElement", "label"], ["HTMLStyleElement", "style"], ["HTMLLinkElement", "link"],
                                       ["HTMLVideoElement", "video"], ["HTMLAudioElement", "audio"], ["HTMLBodyElement", "body"],
                                       ["HTMLHtmlElement", "html"], ["HTMLHeadElement", "head"], ["HTMLMetaElement", "meta"], ["HTMLTitleElement", "title"],
                                       ["HTMLBaseElement", "base"], ["HTMLParagraphElement", "p"], ["HTMLHeadingElement", "h1 h2 h3 h4 h5 h6"],
                                       ["HTMLUListElement", "ul"], ["HTMLOListElement", "ol"], ["HTMLLIElement", "li"], ["HTMLDListElement", "dl"],
                                       ["HTMLTableElement", "table"], ["HTMLTableSectionElement", "thead tbody tfoot"], ["HTMLTableRowElement", "tr"],
                                       ["HTMLTableCellElement", "td th"], ["HTMLTableCaptionElement", "caption"], ["HTMLPictureElement", "picture"],
                                       ["HTMLSourceElement", "source"], ["HTMLTrackElement", "track"], ["HTMLOutputElement", "output"],
                                       ["HTMLProgressElement", "progress"], ["HTMLMeterElement", "meter"], ["HTMLFieldSetElement", "fieldset"],
                                       ["HTMLLegendElement", "legend"], ["HTMLDataListElement", "datalist"], ["HTMLOptGroupElement", "optgroup"],
                                       ["HTMLObjectElement", "object"], ["HTMLEmbedElement", "embed"], ["HTMLHRElement", "hr"], ["HTMLBRElement", "br"],
                                       ["HTMLPreElement", "pre"], ["HTMLQuoteElement", "blockquote q"], ["HTMLTimeElement", "time"], ["HTMLMapElement", "map"],
                                       ["HTMLAreaElement", "area"], ["HTMLDialogElement", "dialog"], ["HTMLDetailsElement", "details"]])
                if (g[name] === undefined) {
                    const known = engineClass(name) || window[name];
                    define(name, typeof known === "function" && document.createElement(tag.split(" ")[0]) instanceof known ? known : { [name]: class extends g.HTMLElement {
                        static [Symbol.hasInstance](o) { return !!o && o.nodeType === 1 && tag.split(" ").includes(o.localName); } } }[name]);
                }
            let owner = document.createElement("div");
            while (owner && !Object.prototype.hasOwnProperty.call(owner, "setAttribute"))
                owner = Object.getPrototypeOf(owner);
            const setAttribute = owner.setAttribute;
            Object.defineProperty(owner, "setAttribute", { configurable: true, writable: true, value: ({ setAttribute(name, value) {
                setAttribute.call(this, name, value);
                attributeLoads(this, name);
            } }).setAttribute });
            const picture = Object.getPrototypeOf(document.createElement("img"));
            const pictureSize = (el, axis) => (el.isConnected && layoutOf(el)[axis ? "height" : "width"]) || imageLength(el, axis);
            const settled = el => { const state = imageStates.get(el); return state ? state.complete : !rawAttribute(el, "src"); };
            for (const [name, get] of [["complete", settled], ["naturalWidth", el => ((imageStates.get(el) || {}).size || [0])[0]],
                                       ["naturalHeight", el => ((imageStates.get(el) || {}).size || [0, 0])[1]],
                                       ["currentSrc", el => settled(el) && rawAttribute(el, "src") ? el.src : ""],
                                       ["width", el => pictureSize(el, 0)], ["height", el => pictureSize(el, 1)]])
                Object.defineProperty(picture, name, { configurable: true, enumerable: true, get() { return get(this); },
                    set: /^(width|height)$/.test(name) ? function (v) { rawSetAttribute(this, name, String(v)); } : undefined });
            Object.defineProperty(picture, "decode", { configurable: true, enumerable: true, writable: true, value: function decode() {
                return new Promise((ok, fail) => {
                    const refuse = () => fail(new PageException("The source image cannot be decoded.", "EncodingError"));
                    if (settled(this))
                        return this.naturalWidth ? ok() : refuse();
                    addListener(this, "load", () => ok(), false, true);
                    addListener(this, "error", refuse, false, true);
                });
            } });
            let styleOwner = document.createElement("style");
            while (styleOwner && !Object.prototype.hasOwnProperty.call(styleOwner, "sheet"))
                styleOwner = Object.getPrototypeOf(styleOwner);
            const sheetGet = Object.getOwnPropertyDescriptor(styleOwner, "sheet").get;
            Object.defineProperty(styleOwner, "sheet", { configurable: true, enumerable: true, get() { return followRules(this, sheetGet.call(this)); } });
            Object.defineProperty(document, "styleSheets", { configurable: true, enumerable: true, get() {
                const sheets = [...document.querySelectorAll("style,link")].map(el => el.sheet).filter(sheet => sheet);
                return Object.assign(sheets, { item: i => sheets[i] || null });
            } });
            const VIEW = ["detail", "view"], KEYS = [...VIEW, ...Object.keys(MODIFIERS)];
            for (const [name, fields] of [["UIEvent", VIEW], ["KeyboardEvent", [...KEYS, "key", "code", "location", "repeat", "isComposing"]],
                                          ["MouseEvent", [...KEYS, "button", "buttons", "clientX", "clientY", "screenX", "screenY", "relatedTarget"]]]) {
                const Kind = g[name];
                if (typeof Kind !== "function")
                    continue;
                define(name, new Proxy(Kind, { construct(target, args, made) {
                    const event = Reflect.construct(target, args, made), init = args[1] || {};
                    for (const key of fields)
                        if (init[key] !== undefined)
                            Object.defineProperty(event, key, { configurable: true, enumerable: true, value: init[key] });
                    return event;
                } }));
            }
            const Base = g.UIEvent || g.Event, Mouse = g.MouseEvent || Base;
            const eventClass = (name, parent, defaults) => {
                if (g[name] === undefined)
                    define(name, { [name]: class extends parent {
                        constructor(type, init = {}) {
                            super(type, init);
                            for (const key of Object.keys(defaults))
                                Object.defineProperty(this, key, { configurable: true, enumerable: true, value: init[key] === undefined ? defaults[key] : init[key] });
                        }
                    } }[name]);
            };
            eventClass("KeyboardEvent", Base, { key: "", code: "", location: 0, repeat: false, isComposing: false, ctrlKey: false, shiftKey: false, altKey: false, metaKey: false });
            eventClass("FocusEvent", Base, { relatedTarget: null, composed: false });
            eventClass("PointerEvent", Mouse, { pointerId: 0, pointerType: "", isPrimary: false, width: 1, height: 1, pressure: 0 });
            eventClass("WheelEvent", Mouse, { deltaX: 0, deltaY: 0, deltaZ: 0, deltaMode: 0 });
            eventClass("DragEvent", Mouse, { dataTransfer: null });
            eventClass("CompositionEvent", Base, { data: "" });
            eventClass("ClipboardEvent", g.Event, { clipboardData: null });
            eventClass("ProgressEvent", g.Event, { lengthComputable: false, loaded: 0, total: 0 });
            eventClass("SubmitEvent", g.Event, { submitter: null });
            eventClass("PopStateEvent", g.Event, { state: null });
            eventClass("HashChangeEvent", g.Event, { oldURL: "", newURL: "" });
            eventClass("CloseEvent", g.Event, { wasClean: false, code: 0, reason: "" });
            eventClass("AnimationEvent", g.Event, { animationName: "", elapsedTime: 0, pseudoElement: "" });
            eventClass("TransitionEvent", g.Event, { propertyName: "", elapsedTime: 0, pseudoElement: "" });
            eventClass("ErrorEvent", g.Event, { message: "", filename: "", lineno: 0, colno: 0, error: null });
            define("PromiseRejectionEvent", class PromiseRejectionEvent extends g.Event {
                #promise; #reason;
                constructor(type, init) {
                    if (init?.promise === undefined)
                        throw new TypeError("PromiseRejectionEvent needs a promise");
                    super(type, init);
                    this.#promise = init.promise;
                    this.#reason = init.reason;
                }
                get promise() { return this.#promise; }
                get reason() { return this.#reason; }
            });

            const targetHandler = (proto, type) => {
                const handlers = new WeakMap();
                Object.defineProperty(proto, "on" + type, { configurable: true, enumerable: true,
                    get() { return handlers.get(this)?.fn ?? null; },
                    set(fn) {
                        const old = handlers.get(this);
                        if (old)
                            this.removeEventListener(type, old.call);
                        handlers.delete(this);
                        if (typeof fn !== "function")
                            return;
                        const entry = { fn, call: event => entry.fn.call(this, event) };
                        handlers.set(this, entry);
                        this.addEventListener(type, entry.call);
                    } });
            };
            targetHandler(g, "unhandledrejection");
            targetHandler(g, "rejectionhandled");
            const rejected = new Map(), toldRejections = new WeakSet(), handledLater = [];
            let rejectionTimer = false, toldNow = null;
            const noteRejections = () => {
                for (const [promise, reason, handled] of N.rejections()) {
                    if (!handled)
                        rejected.set(promise, reason);
                    else if (promise === toldNow)
                        toldNow = null;
                    else if (!rejected.delete(promise) && toldRejections.delete(promise))
                        handledLater.push([promise, reason]);
                }
            };
            const rejectionEvent = (type, promise, reason) =>
                g.dispatchEvent(new g.PromiseRejectionEvent(type, { cancelable: type === "unhandledrejection", promise, reason }));
            const tellRejections = () => {
                rejectionTimer = false;
                for (const [promise, reason] of [...rejected]) {
                    noteRejections();
                    if (!rejected.delete(promise))
                        continue;
                    toldNow = promise;
                    const shown = rejectionEvent("unhandledrejection", promise, reason);
                    noteRejections();
                    if (!toldNow)
                        continue;
                    toldNow = null;
                    toldRejections.add(promise);
                    if (shown) {
                        let text = "a value without a text", stack = "";
                        try { text = String(reason); stack = reason?.stack ? "\n" + reason.stack : ""; } catch (e) {}
                        N.report("Uncaught (in promise) " + text + stack);
                    }
                }
                for (const [promise, reason] of handledLater.splice(0))
                    rejectionEvent("rejectionhandled", promise, reason);
            };
            g.__lntRejections = () => {
                noteRejections();
                if ((rejected.size || handledLater.length) && !rejectionTimer) {
                    rejectionTimer = true;
                    addTimer(tellRejections, 0, [], false);
                }
            };
            const signals = new WeakMap(), MAKE = {};
            const abortSignal = (signal, reason) => {
                const state = signals.get(signal);
                if (state.aborted)
                    return;
                state.aborted = true;
                state.reason = reason === undefined ? new PageException("signal is aborted without reason", "AbortError") : reason;
                for (const run of state.steps.splice(0))
                    run();
                signal.dispatchEvent(new g.Event("abort"));
            };
            const Signal = class AbortSignal extends g.EventTarget {
                constructor(key) {
                    if (key !== MAKE)
                        throw new TypeError("Illegal constructor");
                    super();
                    signals.set(this, { aborted: false, reason: undefined, steps: [] });
                }
                get aborted() { return signals.get(this).aborted; }
                get reason() { return signals.get(this).reason; }
                throwIfAborted() { if (this.aborted) throw this.reason; }
                static abort(reason) { const signal = new Signal(MAKE); abortSignal(signal, reason); return signal; }
                static timeout(ms) {
                    const signal = new Signal(MAKE);
                    g.setTimeout(() => abortSignal(signal, new PageException("signal timed out", "TimeoutError")), ms);
                    return signal;
                }
                static any(list) {
                    const signal = new Signal(MAKE), sources = [...list], done = sources.find(source => source.aborted);
                    if (done)
                        abortSignal(signal, done.reason);
                    else
                        for (const source of sources)
                            signals.get(source).steps.push(() => abortSignal(signal, source.reason));
                    return signal;
                }
            };
            targetHandler(Signal.prototype, "abort");
            define("AbortSignal", Signal);
            define("AbortController", class AbortController {
                #signal = new Signal(MAKE);
                get signal() { return this.#signal; }
                abort(reason) { abortSignal(this.#signal, reason); }
            });

            const encode = text => new Uint8Array(N.encodeText(String(text).toWellFormed()));
            const viewOf = data => {
                if (data instanceof ArrayBuffer)
                    return new Uint8Array(data);
                if (!ArrayBuffer.isView(data))
                    throw new TypeError("The data is not an ArrayBuffer or a view of one");
                return new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
            };
            const ENCODINGS = { "utf-8": "utf-8", "utf8": "utf-8", "unicode-1-1-utf-8": "utf-8", "utf-16": "utf-16le", "utf-16le": "utf-16le", "utf-16be": "utf-16be",
                                "windows-1252": "windows-1252", "cp1252": "windows-1252", "latin1": "windows-1252", "iso-8859-1": "windows-1252",
                                "iso8859-1": "windows-1252", "l1": "windows-1252", "ascii": "windows-1252", "us-ascii": "windows-1252" };
            const WINDOWS_1252 = "\u20ac\x81\u201a\u0192\u201e\u2026\u2020\u2021\u02c6\u2030\u0160\u2039\u0152\x8d\u017d\x8f" +
                "\x90\u2018\u2019\u201c\u201d\u2022\u2013\u2014\u02dc\u2122\u0161\u203a\u0153\x9d\u017e\u0178";
            const textOfUnits = units => {
                const parts = [];
                for (let at = 0; at < units.length; at += 8192)
                    parts.push(String.fromCharCode(...units.subarray(at, at + 8192)));
                return parts.join("");
            };
            const unfinished = (bytes, encoding) => {
                if (encoding !== "utf-8")
                    return encoding === "windows-1252" ? 0 : bytes.length & 1;
                for (let back = 1; back <= 3 && back <= bytes.length; back++) {
                    const byte = bytes[bytes.length - back];
                    if ((byte & 0xc0) !== 0x80)
                        return (byte >= 0xf0 ? 4 : byte >= 0xe0 ? 3 : byte >= 0xc0 ? 2 : 1) > back ? back : 0;
                }
                return 0;
            };
            const decodeBytes = (bytes, encoding, fatal) => {
                if (encoding === "utf-8")
                    return N.decodeText(bytes, fatal);
                if (encoding === "windows-1252")
                    return textOfUnits(bytes).replace(/[\x80-\x9f]/g, c => WINDOWS_1252[c.charCodeAt(0) - 128]);
                const units = new Uint16Array(bytes.length >> 1), high = encoding === "utf-16be" ? 0 : 1;
                for (let i = 0; i < units.length; i++)
                    units[i] = bytes[2 * i + high] << 8 | bytes[2 * i + 1 - high];
                return fatal && bytes.length & 1 ? null : textOfUnits(units) + (bytes.length & 1 ? "\ufffd" : "");
            };
            const PageDecoder = class TextDecoder {
                #encoding; #fatal; #ignoreBOM; #rest = new Uint8Array(0); #begun = false;
                constructor(label = "utf-8", options) {
                    const name = String(label).trim().toLowerCase();
                    if (!Object.hasOwn(ENCODINGS, name))
                        throw new RangeError("The encoding label provided ('" + label + "') is invalid.");
                    this.#encoding = ENCODINGS[name];
                    this.#fatal = !!options?.fatal;
                    this.#ignoreBOM = !!options?.ignoreBOM;
                }
                get encoding() { return this.#encoding; }
                get fatal() { return this.#fatal; }
                get ignoreBOM() { return this.#ignoreBOM; }
                decode(data, options) {
                    const stream = !!options?.stream;
                    let bytes = data === undefined ? new Uint8Array(0) : viewOf(data);
                    if (this.#rest.length) {
                        const joined = new Uint8Array(this.#rest.length + bytes.length);
                        joined.set(this.#rest);
                        joined.set(bytes, this.#rest.length);
                        bytes = joined;
                    }
                    const end = bytes.length - (stream ? unfinished(bytes, this.#encoding) : 0);
                    this.#rest = bytes.slice(end);
                    let text = decodeBytes(bytes.subarray(0, end), this.#encoding, this.#fatal);
                    if (text === null) {
                        this.#rest = new Uint8Array(0);
                        this.#begun = false;
                        throw new TypeError("The encoded data was not valid.");
                    }
                    const first = !this.#begun && text !== "";
                    this.#begun = stream && (this.#begun || first);
                    return first && !this.#ignoreBOM && text[0] === "\ufeff" ? text.slice(1) : text;
                }
            };
            define("TextDecoder", PageDecoder);
            dataAddress = address => {
                const [, type, body] = /^data:([^,]*),([^#]*)/i.exec(address) || [];
                if (body === undefined)
                    return null;
                const base64 = /;\s*base64\s*$/i.test(type), mime = type.replace(/;\s*base64\s*$/i, "").trim();
                let bytes = encode(body);
                if (body.includes("%")) {
                    let length = 0;
                    for (let i = 0; i < bytes.length; i++) {
                        const code = bytes[i] === 37 ? /^[0-9a-f]{2}$/i.exec(String.fromCharCode(bytes[i + 1], bytes[i + 2])) : null;
                        bytes[length++] = code ? parseInt(code[0], 16) : bytes[i];
                        if (code)
                            i += 2;
                    }
                    bytes = bytes.slice(0, length);
                }
                if (base64) {
                    try { bytes = Uint8Array.from(g.atob(decodeBytes(bytes, "windows-1252")), c => c.charCodeAt(0)); }
                    catch (e) { return null; }
                }
                const charset = /;\s*charset\s*=\s*"?([^\s;"]+)/i.exec(mime), label = charset ? charset[1].toLowerCase() : "";
                return { bytes, type: !mime || mime[0] === ";" ? "text/plain" + (mime || ";charset=US-ASCII") : mime,
                         text: () => new PageDecoder(Object.hasOwn(ENCODINGS, label) ? label : "utf-8").decode(bytes) };
            };
            define("TextEncoder", class TextEncoder {
                get encoding() { return "utf-8"; }
                encode(text = "") { return encode(text); }
                encodeInto(text, target) {
                    let read = 0, written = 0;
                    text = String(text);
                    for (const character of text) {
                        const code = character.codePointAt(0), size = code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
                        if (written + size > target.length)
                            break;
                        read += character.length;
                        written += size;
                    }
                    target.set(encode(text.slice(0, read)));
                    return { read, written };
                }
            });
            const decode = bytes => new PageDecoder().decode(bytes);
            const blobs = new WeakMap();
            const bytesOf = part => part instanceof ArrayBuffer ? new Uint8Array(part.slice(0)) :
                ArrayBuffer.isView(part) ? new Uint8Array(part.buffer.slice(part.byteOffset, part.byteOffset + part.byteLength)) :
                blobs.has(part) ? blobs.get(part) : encode(String(part));
            const PageBlob = class Blob {
                #type;
                constructor(parts = [], options = {}) {
                    const list = [...parts].map(bytesOf), bytes = new Uint8Array(list.reduce((size, part) => size + part.length, 0));
                    let at = 0;
                    for (const part of list) {
                        bytes.set(part, at);
                        at += part.length;
                    }
                    blobs.set(this, bytes);
                    this.#type = options.type === undefined || /[^\x20-\x7e]/.test(options.type) ? "" : String(options.type).toLowerCase();
                }
                get size() { return blobs.get(this).length; }
                get type() { return this.#type; }
                slice(start, end, type = "") { return new PageBlob([blobs.get(this).slice(start, end)], { type }); }
                async arrayBuffer() { return blobs.get(this).slice().buffer; }
                async text() { return decode(blobs.get(this)); }
            };
            define("Blob", PageBlob);
            const PageFile = class File extends PageBlob {
                #name; #lastModified;
                constructor(parts, name, options = {}) {
                    super(parts, options);
                    this.#name = String(name);
                    this.#lastModified = options.lastModified === undefined ? Date.now() : Math.trunc(options.lastModified) || 0;
                }
                get name() { return this.#name; }
                get lastModified() { return this.#lastModified; }
                get webkitRelativePath() { return ""; }
            };
            define("File", PageFile);
            const formValue = (value, name) => {
                if (!blobs.has(value))
                    return String(value);
                if (value instanceof PageFile && name === undefined)
                    return value;
                return new PageFile([value], name ?? "blob", { type: value.type, lastModified: value.lastModified });
            };
            const formMembers = {
                append(key, value, name) { this.entries_.push([String(key), formValue(value, name)]); },
                set(key, value, name) {
                    const at = this.entries_.findIndex(entry => entry[0] === String(key)), entry = [String(key), formValue(value, name)];
                    this.delete(String(key));
                    this.entries_.splice(at < 0 ? this.entries_.length : at, 0, entry);
                },
                keys() { return this.entries_.map(entry => entry[0])[Symbol.iterator](); },
                values() { return this.entries_.map(entry => entry[1])[Symbol.iterator](); }
            };
            for (const name of Object.keys(formMembers))
                Object.defineProperty(g.FormData.prototype, name, { configurable: true, writable: true, enumerable: true, value: formMembers[name] });

            const structured = (value, seen) => {
                const refuse = () => { throw new PageException("The object could not be cloned.", "DataCloneError"); };
                if (typeof value === "symbol" || typeof value === "function")
                    refuse();
                if (value === null || typeof value !== "object")
                    return value;
                if (seen.has(value))
                    return seen.get(value);
                const keep = copy => { seen.set(value, copy); return copy; };
                const kind = Object.prototype.toString.call(value).slice(8, -1);
                if (value instanceof Date)
                    return keep(new Date(value.getTime()));
                if (value instanceof RegExp)
                    return keep(new RegExp(value.source, value.flags));
                if (blobs.has(value))
                    return keep(value);
                if (value instanceof ArrayBuffer)
                    return keep(value.slice(0));
                if (ArrayBuffer.isView(value)) {
                    const buffer = structured(value.buffer, seen);
                    return keep(new value.constructor(buffer, value.byteOffset, value instanceof DataView ? value.byteLength : value.length));
                }
                if (value instanceof Map) {
                    const copy = keep(new Map());
                    for (const [k, v] of [...value])
                        copy.set(structured(k, seen), structured(v, seen));
                    return copy;
                }
                if (value instanceof Set) {
                    const copy = keep(new Set());
                    for (const v of [...value])
                        copy.add(structured(v, seen));
                    return copy;
                }
                if (value instanceof Error) {
                    const make = { EvalError, RangeError, ReferenceError, SyntaxError, TypeError, URIError }[value.name] || Error;
                    const copy = keep(new make(value.message));
                    if ("cause" in value)
                        copy.cause = structured(value.cause, seen);
                    return copy;
                }
                if (value instanceof Number || value instanceof String || value instanceof Boolean)
                    return keep(Object(value.valueOf()));
                if (value === g || typeof value.nodeType === "number" && value instanceof g.Node || /^(Promise|WeakMap|WeakSet|WeakRef)$/.test(kind))
                    refuse();
                const copy = keep(Array.isArray(value) ? new Array(value.length) : {});
                for (const key of Object.keys(value))
                    copy[key] = structured(value[key], seen);
                return copy;
            };
            define("structuredClone", value => structured(value, new Map()));

            const ports = new WeakMap();
            const deliver = port => {
                const state = ports.get(port);
                if (state.closed || !state.started)
                    return;
                for (const data of state.queue.splice(0))
                    g.setTimeout(() => {
                        if (!state.closed)
                            port.dispatchEvent(Object.defineProperty(new g.Event("message"), "data", { configurable: true, enumerable: true, value: data }));
                    }, 0);
            };
            const Port = class MessagePort extends g.EventTarget {
                constructor(key) {
                    if (key !== MAKE)
                        throw new TypeError("Illegal constructor");
                    super();
                    ports.set(this, { other: null, queue: [], started: false, closed: false });
                }
                postMessage(message) {
                    const data = structured(message, new Map()), other = ports.get(this).other;
                    if (!other)
                        return;
                    ports.get(other).queue.push(data);
                    deliver(other);
                }
                start() { ports.get(this).started = true; deliver(this); }
                close() {
                    const state = ports.get(this);
                    state.closed = true;
                    if (state.other)
                        ports.get(state.other).other = null;
                    state.other = null;
                }
            };
            targetHandler(Port.prototype, "message");
            const handler = Object.getOwnPropertyDescriptor(Port.prototype, "onmessage");
            Object.defineProperty(Port.prototype, "onmessage", { ...handler, set(fn) { handler.set.call(this, fn); this.start(); } });
            define("MessagePort", Port);
            define("MessageChannel", class MessageChannel {
                constructor() {
                    this.port1 = new Port(MAKE);
                    this.port2 = new Port(MAKE);
                    ports.get(this.port1).other = this.port2;
                    ports.get(this.port2).other = this.port1;
                }
            });

            const PageHeaders = class Headers {
                #map = new Map();
                constructor(init) {
                    if (init === undefined || init === null)
                        return;
                    for (const [name, value] of typeof init[Symbol.iterator] === "function" ? init : Object.entries(init))
                        this.append(name, value);
                }
                static #name(name) {
                    if (!/^[!#$%&'*+.^_`|~0-9A-Za-z-]+$/.test(String(name)))
                        throw new TypeError("Invalid header name");
                    return String(name).toLowerCase();
                }
                static #value(value) {
                    const text = String(value).replace(/^[\t\n\r ]+|[\t\n\r ]+$/g, "");
                    if (/[\0\r\n]/.test(text))
                        throw new TypeError("Invalid header value");
                    return text;
                }
                append(name, value) {
                    const key = PageHeaders.#name(name), text = PageHeaders.#value(value);
                    this.#map.set(key, this.#map.has(key) ? this.#map.get(key) + ", " + text : text);
                }
                set(name, value) { this.#map.set(PageHeaders.#name(name), PageHeaders.#value(value)); }
                get(name) { return this.#map.get(PageHeaders.#name(name)) ?? null; }
                has(name) { return this.#map.has(PageHeaders.#name(name)); }
                delete(name) { this.#map.delete(PageHeaders.#name(name)); }
                forEach(fn, self) { for (const [name, value] of this) fn.call(self, value, name, this); }
                *entries() { for (const name of [...this.#map.keys()].sort()) yield [name, this.#map.get(name)]; }
                *keys() { for (const [name] of this) yield name; }
                *values() { for (const [, value] of this) yield value; }
                [Symbol.iterator]() { return this.entries(); }
            };
            define("Headers", PageHeaders);

            const bodyOf = (value, headers) => {
                if (value === null || value === undefined)
                    return null;
                let body = value, type = "text/plain;charset=UTF-8";
                if (readables.has(value)) {
                    type = "";
                } else if (blobs.has(value)) {
                    type = value.type;
                } else if (value instanceof ArrayBuffer || ArrayBuffer.isView(value)) {
                    body = bytesOf(value);
                    type = "";
                } else if (value instanceof URLSearchParams) {
                    body = String(value);
                    type = "application/x-www-form-urlencoded;charset=UTF-8";
                } else if (value instanceof g.FormData) {
                    const mark = "----LntWebFormBoundary" + Array.from(g.crypto.getRandomValues(new Uint8Array(12)), b => b.toString(16).padStart(2, "0")).join("");
                    const quote = name => name.replace(/\r\n|\r|\n/g, "%0D%0A").replace(/"/g, "%22");
                    const parts = [...value].flatMap(([name, item]) => ["--" + mark + "\r\nContent-Disposition: form-data; name=\"" + quote(name) + "\"" +
                        (blobs.has(item) ? "; filename=\"" + quote(item.name) + "\"\r\nContent-Type: " + (item.type || "application/octet-stream") : "") + "\r\n\r\n", item, "\r\n"]);
                    parts.push("--" + mark + "--\r\n");
                    body = parts.some(part => blobs.has(part)) ? bytesOf(new PageBlob(parts)) : parts.join("");
                    type = "multipart/form-data; boundary=" + mark;
                } else
                    body = String(value).toWellFormed();
                if (type && !headers.has("content-type"))
                    headers.set("content-type", type);
                return body;
            };
            installStreams(define);
            const bodies = new WeakMap();
            const bodyState = made => {
                const stream = readables.get(made);
                if (stream && (stream.reader || stream.disturbed))
                    throw new TypeError("The stream of the body is locked or was read");
                return { body: stream ? null : made, used: false, stream: stream ? made : null };
            };
            const splitBody = state => {
                if (!state.stream)
                    return state.body;
                const [kept, given] = state.stream.tee();
                state.stream = kept;
                return given;
            };
            const PageBody = class {
                get body() {
                    const state = bodies.get(this);
                    if (state.stream || state.body === null)
                        return state.stream;
                    const bytes = bytesOf(state.body), used = state.used;
                    state.stream = new g.ReadableStream({ start(c) { if (bytes.length && !used) c.enqueue(bytes.slice()); c.close(); } });
                    state.body = null;
                    return state.stream;
                }
                get bodyUsed() { const state = bodies.get(this); return state.used || (state.stream !== null && readables.get(state.stream).disturbed); }
                async #take() {
                    const state = bodies.get(this);
                    if (this.bodyUsed || state.stream?.locked)
                        throw new TypeError("body stream already read");
                    state.used = state.stream !== null || state.body !== null;
                    return state.stream ? readStream(readables.get(state.stream)) : state.body === null ? "" : state.body;
                }
                async text() { const body = await this.#take(); return typeof body === "string" ? body.replace(/^\ufeff/, "") : decode(bytesOf(body)); }
                async json() { return JSON.parse(await this.text()); }
                async arrayBuffer() { return bytesOf(await this.#take()).slice().buffer; }
                async bytes() { return bytesOf(await this.#take()).slice(); }
                async blob() { return new PageBlob([await this.#take()], { type: this.headers.get("content-type") || "" }); }
            };
            const PageRequest = class Request extends PageBody {
                constructor(input, init = {}) {
                    super();
                    const from = input instanceof PageRequest ? input : null, url = from ? from.url : resolve(String(input));
                    if (!url)
                        throw new TypeError("Failed to parse URL from " + input);
                    const method = String(init.method ?? (from ? from.method : "GET"));
                    this.url = url;
                    this.method = /^(delete|get|head|options|post|put)$/i.test(method) ? method.toUpperCase() : method;
                    this.headers = new PageHeaders(init.headers ?? (from ? from.headers : undefined));
                    this.signal = init.signal ?? (from ? from.signal : new Signal(MAKE));
                    this.credentials = init.credentials ?? (from ? from.credentials : "same-origin");
                    this.mode = init.mode ?? (from ? from.mode : "cors");
                    const given = init.body ?? null;
                    if (given !== null && /^(GET|HEAD)$/.test(this.method))
                        throw new TypeError("Request with GET/HEAD method cannot have body");
                    let body = given === null ? null : bodyOf(given, this.headers);
                    if (given === null && from) {
                        if (from.bodyUsed)
                            throw new TypeError("body stream already read");
                        body = bodies.get(from).stream ?? bodies.get(from).body;
                        bodies.set(this, bodyState(body));
                        bodies.set(from, { body: null, used: body !== null, stream: null });
                    } else
                        bodies.set(this, bodyState(body));
                }
                clone() {
                    if (this.bodyUsed)
                        throw new TypeError("body stream already read");
                    const body = splitBody(bodies.get(this));
                    return new PageRequest(this.url, { method: this.method, headers: this.headers, signal: this.signal, credentials: this.credentials,
                                                       mode: this.mode, ...(body === null ? {} : { body }) });
                }
            };
            const PageResponse = class Response extends PageBody {
                constructor(body = null, init = {}) {
                    super();
                    this.status = init.status === undefined ? 200 : +init.status;
                    if (!(this.status >= 200 && this.status <= 599))
                        throw new RangeError("Invalid response status");
                    this.statusText = init.statusText === undefined ? "" : String(init.statusText);
                    this.headers = new PageHeaders(init.headers);
                    this.url = "";
                    this.type = "default";
                    this.redirected = false;
                    bodies.set(this, bodyState(bodyOf(body, this.headers)));
                }
                get ok() { return this.status >= 200 && this.status < 300; }
                clone() {
                    if (this.bodyUsed)
                        throw new TypeError("body stream already read");
                    const copy = new PageResponse(null, this);
                    bodies.set(copy, bodyState(splitBody(bodies.get(this))));
                    copy.url = this.url;
                    copy.type = this.type;
                    return copy;
                }
                static json(data, init = {}) {
                    const response = new PageResponse(JSON.stringify(data), init);
                    if (!new PageHeaders(init.headers).has("content-type"))
                        response.headers.set("content-type", "application/json");
                    return response;
                }
            };
            define("Request", PageRequest);
            define("Response", PageResponse);
            const answerFor = (request, result, body) => {
                const raw = String(result.headers || ""), line = /^HTTP\/\S+\s+\d+\s*([^\r\n]*)/i.exec(raw), headers = new PageHeaders();
                for (const text of raw.split(/\r?\n/)) {
                    const at = text.indexOf(":");
                    if (at > 0 && !/^HTTP\//i.test(text) && /^[!#$%&'*+.^_`|~0-9A-Za-z-]+$/.test(text.slice(0, at)))
                        headers.append(text.slice(0, at), text.slice(at + 1));
                }
                const response = new PageResponse(null, { status: result.status, statusText: line ? line[1] : "", headers });
                bodies.set(response, bodyState([204, 205, 304].includes(result.status) || request.method === "HEAD" ? null : body));
                response.url = request.url;
                response.type = "basic";
                return response;
            };
            g.fetch = async (input, init) => {
                const request = new PageRequest(input, init), signal = request.signal, state = bodies.get(request);
                signal.throwIfAborted();
                const body = state.stream ? await readStream(readables.get(state.stream)) : state.body;
                signal.throwIfAborted();
                const data = body === null || typeof body === "string" ? body : bytesOf(body);
                state.used = body !== null;
                if (/^data:/i.test(request.url)) {
                    const local = dataAddress(request.url);
                    if (!local)
                        throw new TypeError("Failed to fetch");
                    return answerFor(request, { status: 200, headers: "HTTP/1.1 200 OK\r\nContent-Type: " + local.type }, local.bytes);
                }
                return new Promise((ok, fail) => {
                    const id = ++xhrSends;
                    let controller = null;
                    const end = error => {
                        if (controller)
                            controller.error(error);
                        else
                            fail(error);
                    };
                    const stop = () => {
                        if (!requestParts.delete(id))
                            return false;
                        xhrPending.delete(id);
                        N.stopRequest(id);
                        return true;
                    };
                    signals.get(signal).steps.push(() => { if (stop()) end(signal.reason); });
                    xhrPending.set(id, result => {
                        requestParts.delete(id);
                        if (result)
                            ok(answerFor(request, result, result.bytes ? new Uint8Array(result.bytes) : String(result.body ?? "")));
                        else
                            fail(new TypeError("Failed to fetch"));
                    });
                    requestParts.set(id, part => {
                        if (part instanceof ArrayBuffer) {
                            controller.enqueue(new Uint8Array(part));
                        } else if (typeof part === "object") {
                            const stream = new g.ReadableStream({ start(c) { controller = c; }, cancel() { stop(); } });
                            ok(answerFor(request, part, stream));
                        } else {
                            xhrPending.delete(id);
                            if (part && controller)
                                controller.close();
                            else
                                end(new TypeError(controller ? "network error" : "Failed to fetch"));
                        }
                    });
                    if (N.request(request.method, request.url, [...request.headers].map(([name, value]) => name + ": " + value).join("\r\n"), data, id, false, true) !== true) {
                        requestParts.delete(id);
                        xhrPending.delete(id);
                        fail(new TypeError("Failed to fetch"));
                    }
                });
            };

            const xhr = g.XMLHttpRequest.prototype, openXhr = xhr.open, sendXhr = xhr.send, answers = new WeakMap();
            const answerOf = request => {
                const type = request.responseType, text = request._body;
                if (type === "json") {
                    try { return JSON.parse(text.replace(/^\ufeff/, "")); } catch (e) { return null; }
                }
                if (type === "document")
                    return request.responseXML;
                const bytes = xhrBytes.get(request) ? new Uint8Array(xhrBytes.get(request)) : encode(text);
                return type === "blob" ? new PageBlob([bytes], { type: request.getResponseHeader("Content-Type") || "" }) : bytes.slice().buffer;
            };
            const xhrMembers = {
                open(...args) { answers.delete(this); xhrBytes.delete(this); return openXhr.apply(this, args); },
                send(body = null) {
                    if (/^(GET|HEAD)$/.test(this.method))
                        body = null;
                    const headers = { has: name => this._headers.some(h => h.toLowerCase().startsWith(name + ":")),
                                      set: (name, value) => this._headers.push("Content-Type: " + value) };
                    const data = this.readyState === 1 && !this._send ? bodyOf(body, headers) : null;
                    return sendXhr.call(this, data === null || typeof data === "string" ? data : bytesOf(data));
                }
            };
            for (const name of Object.keys(xhrMembers))
                Object.defineProperty(xhr, name, { configurable: true, writable: true, enumerable: true, value: xhrMembers[name] });
            Object.defineProperty(xhr, "responseType", { configurable: true, enumerable: true,
                get() { return this._responseType; },
                set(value) {
                    if (this.readyState > 2)
                        throw new PageException("The response type cannot be set if the object's state is LOADING or DONE.", "InvalidStateError");
                    if (["", "arraybuffer", "blob", "document", "json", "text"].includes(String(value)))
                        this._responseType = String(value);
                } });
            Object.defineProperty(xhr, "response", { configurable: true, enumerable: true,
                get() {
                    if (this._responseType === "" || this._responseType === "text")
                        return this.readyState < 3 || this._body === null ? "" : this._body;
                    if (this.readyState < 4 || this._body === null)
                        return null;
                    if (!answers.has(this))
                        answers.set(this, answerOf(this));
                    return answers.get(this);
                } });

            Object.defineProperty(Object.getPrototypeOf(document.createDocumentFragment()), "textContent", { configurable: true, enumerable: true,
                get() { return [...this.childNodes].filter(n => n.nodeType !== 8 && n.nodeType !== 7).map(n => n.textContent ?? "").join(""); },
                set(v) {
                    const text = v === null || v === undefined ? "" : String(v);
                    this.replaceChildren(...(text ? [document.createTextNode(text)] : []));
                } });

            const media = g.matchMedia;
            g.matchMedia = query => {
                const list = media.call(g, String(query).trim() || "all");
                list.addEventListener = (type, listener) => { if (type === "change") list.addListener(listener); };
                list.removeEventListener = (type, listener) => { if (type === "change") list.removeListener(listener); };
                return list;
            };
            g.crypto.randomUUID = () => {
                const b = g.crypto.getRandomValues(new Uint8Array(16));
                b[6] = b[6] & 15 | 64;
                b[8] = b[8] & 63 | 128;
                return Array.from(b, (v, i) => ([4, 6, 8, 10].includes(i) ? "-" : "") + v.toString(16).padStart(2, "0")).join("");
            };
            try { Object.defineProperty(document, "compatMode", { configurable: true, get: () => document.doctype ? "CSS1Compat" : "BackCompat" }); } catch (e) {}
        };
        let dataAddress = null;
        const scriptText = name => browserPage && /^data:/i.test(name) ? dataAddress(name)?.text() ?? null : N.fetch(name);
        const moduleImports = new Map(), moduleScopes = new Map();
        const moduleAddress = (name, base) => {
            try { return /^\.{0,2}\//.test(name) ? new URL(name, base).href : new URL(name).href; } catch (e) { return null; }
        };
        const addImportMap = text => {
            const isObject = value => typeof value === "object" && value !== null && !Array.isArray(value);
            const map = JSON.parse(text), base = document.baseURI || pageUrl.href;
            if (!isObject(map) || ![map.imports, map.scopes, ...Object.values(map.scopes ?? {})].every(value => value === undefined || isObject(value)))
                throw new TypeError("an import map and its parts must be objects");
            const add = (rules, entries) => {
                for (const [key, value] of Object.entries(entries)) {
                    const name = moduleAddress(key, base) ?? key, address = typeof value === "string" ? moduleAddress(value, base) : null;
                    if (name && !rules.has(name))
                        rules.set(name, address && (!key.endsWith("/") || address.endsWith("/")) ? address : null);
                }
            };
            add(moduleImports, map.imports ?? {});
            for (const [key, entries] of Object.entries(map.scopes ?? {})) {
                let scope;
                try { scope = new URL(key, base).href; } catch (e) { continue; }
                if (!moduleScopes.has(scope))
                    moduleScopes.set(scope, new Map());
                add(moduleScopes.get(scope), entries);
            }
        };
        const mappedModule = (rules, name, fail) => {
            if (rules.has(name))
                return rules.get(name) ?? fail();
            const key = [...rules.keys()].filter(k => k.endsWith("/") && name.startsWith(k)).sort((a, b) => b.length - a.length)[0];
            if (key === undefined)
                return null;
            const start = rules.get(key) ?? fail(), address = new URL(name.slice(key.length), start).href;
            return address.startsWith(start) ? address : fail();
        };
        g.__lntModuleName = (base, name) => {
            const from = /^[a-z][a-z0-9+.-]*:/i.test(base) && base !== pageUrl.href ? base : document.baseURI || pageUrl.href;
            const fail = () => { throw new TypeError("Failed to resolve module specifier \"" + name + "\""); };
            const address = moduleAddress(name, from), wanted = address ?? name;
            const scopes = [...moduleScopes.keys()].filter(k => k === from || k.endsWith("/") && from.startsWith(k)).sort((a, b) => b.length - a.length);
            for (const rules of [...scopes.map(k => moduleScopes.get(k)), moduleImports]) {
                const mapped = mappedModule(rules, wanted, fail);
                if (mapped !== null)
                    return mapped;
            }
            return address ?? fail();
        };
        g.__lntModuleMeta = (meta, name) => {
            meta.url = name;
            meta.resolve = specifier => g.__lntModuleName(name, String(specifier));
        };
        g.__lntModuleSource = name => {
            const code = scriptText(name);
            if (code === null || code === undefined)
                throw new TypeError("Failed to fetch module " + name);
            return code;
        };
        const scriptEvent = (script, type) => {
            if (browserPage && script.hasAttribute("src"))
                fire(script, type);
        };
        const isModule = script => browserPage && (script.getAttribute("type") || "").trim().toLowerCase() === "module";
        const evaluate = (script, code, name) => {
            if (!isModule(script)) {
                N.evalScript(code, name);
                return;
            }
            const done = N.evalModule(code, name);
            if (done && typeof done.then === "function")
                done.then(undefined, e => N.report("module " + name + ": " + e, e));
        };
        const runCode = (script, code, name) => {
            let event = "error";
            pageScripts++;
            try {
                evaluate(script, code, name);
                event = "load";
            } finally {
                pageScripts--;
                scriptEvent(script, event);
            }
        };

        const ranScripts = new WeakSet();
        let scriptsStarted = false;
        const boundScripts = [];
        const JS_LANGUAGE = /^(javascript|jscript|ecmascript|livescript)[\d.]*$/i;
        let defaultLanguage = null;
        const SCRIPT_TYPE = /^(text|application)\/(x-)?(javascript|ecmascript)$/;
        const fetchAhead = scripts => {
            const names = [];
            for (const script of scripts) {
                const src = script.getAttribute("src"), type = (script.getAttribute("type") || "").trim().toLowerCase();
                const module = type === "module";
                if (!src || script.hasAttribute("for") && script.hasAttribute("event") || !module && (type && !SCRIPT_TYPE.test(type) || script.hasAttribute("nomodule")))
                    continue;
                const name = resolve(src);
                if (name && /^https?:/i.test(name) && !names.includes(name))
                    names.push(name);
            }
            if (names.length > 1)
                N.fetchAhead(...names);
        };
        const runScriptBody = (script, afterParse) => {
            ranScripts.add(script);
            if (script.hasAttribute("for") && script.hasAttribute("event")) {
                boundScripts.push(script);
                return;
            }
            scriptStates.set(script, "interactive");
            g.__lntNameElements(document);
            const type = (script.getAttribute("type") || "").trim().toLowerCase();
            if (browserPage && type === "importmap") {
                try { addImportMap(script.textContent); }
                catch (e) { N.report("import map: " + e, e); }
                return;
            }
            let language = (script.getAttribute("language") || "").trim();
            if (defaultLanguage === null)
                defaultLanguage = type === "text/vbscript" ? "VBScript" : !type && language ? language : "JavaScript";
            else if (!type && !language && !JS_LANGUAGE.test(defaultLanguage))
                language = defaultLanguage;
            if (!type && language && !JS_LANGUAGE.test(language)) {
                current = script;
                runForeign(0, language, script.textContent, 0);
                return;
            }
            if (type === "text/vbscript") {
                current = script;
                runForeign(0, "VBScript", script.textContent, 0);
                return;
            }
            const module = isModule(script);
            if (type && !module && !SCRIPT_TYPE.test(type))
                return;
            if (browserPage && !module && script.hasAttribute("nomodule"))
                return;
            const src = script.getAttribute("src");
            const name = src ? resolve(src) : pageUrl.href;
            const code = src ? (name ? scriptText(name) : null) : script.textContent;
            if (code == null) {
                N.report("script not loaded: " + src);
                scriptEvent(script, "error");
                return;
            }
            if (afterParse && (module || src && script.hasAttribute("defer") && !script.hasAttribute("async"))) {
                scriptStates.set(script, "loaded");
                afterParse.push({ script, code, name });
                return true;
            }
            current = module ? null : script;
            runCode(script, code, name);
        };
        const completeScript = (script, later) => {
            if (!scriptStates.has(script))
                return;
            scriptStates.set(script, "complete");
            if (documentMode(document) < 11) {
                if (later)
                    addTimer(() => fire(script, "readystatechange"), 0, [], false);
                else
                    fire(script, "readystatechange");
            }
        };
        const runScript = (script, afterParse) => {
            const later = scriptsStarted && !parsing;
            let queued = false;
            try { queued = runScriptBody(script, afterParse); }
            finally {
                if (!queued)
                    completeScript(script, later);
            }
        };
        const bindScripts = () => {
            for (const script of boundScripts.splice(0)) {
                const name = String(script.getAttribute("for")).trim();
                const match = /^\s*(on[a-z]+)\s*(?:\(\s*\))?\s*$/i.exec(script.getAttribute("event"));
                const target = name === "document" ? document : name === "window" ? g : document.getElementById(name);
                if (!match || !target || !(match[1].toLowerCase() in target))
                    continue;
                const code = script.textContent;
                target[match[1].toLowerCase()] = function () { return (0, eval)(code); };
            }
        };
        const deferredScripts = [];
        Object.defineProperty(document, "__lntRunScript", { configurable: true, value: (script, defer) => {
            if (!scriptsStarted && !parsing)
                return;
            if (defer && parsing) {
                deferredScripts.push(script);
                return;
            }
            const previous = current;
            try { runScript(script); }
            catch (e) { N.report("script: " + e); }
            finally { current = previous; }
        } });
        let scriptLoadsPending = 0, afterScriptLoads = null;
        const parserScripts = new WeakSet(), loadingScripts = new WeakSet(), scriptEventPending = new WeakSet();
        const loadedText = new WeakMap();
        g.__lntWhenScriptsLoaded = fn => {
            if (scriptLoadsPending)
                afterScriptLoads = fn;
            else
                fn();
        };
        const scriptState = (script, state) => {
            scriptStates.set(script, state);
            const mode = documentMode(document);
            if (browserPage || (state !== "loaded" && mode >= 11) || state === "interactive" || scriptEventPending.has(script))
                return;
            scriptEventPending.add(script);
            addTimer(() => {
                if (!scriptEventPending.delete(script))
                    return;
                const now = scriptStates.get(script);
                if (now !== "loaded" || mode < 10)
                    fire(script, "readystatechange");
                if (now === "loaded")
                    fire(script, "load");
            }, 0, [], false);
        };
        const asyncScript = script => {
            if (script.hasAttribute("for") && script.hasAttribute("event"))
                return false;
            const type = (script.getAttribute("type") || "").trim().toLowerCase();
            const language = (script.getAttribute("language") || "").trim();
            if (type)
                return SCRIPT_TYPE.test(type) || isModule(script);
            return !language || JS_LANGUAGE.test(language);
        };
        const executeText = (script, code, name) => {
            ranScripts.add(script);
            g.__lntNameElements(document);
            const previous = current;
            current = isModule(script) ? null : script;
            try { runCode(script, code, name); }
            catch (e) { N.report("script: " + e); }
            finally { current = previous; }
        };
        const loadExternal = script => {
            if (loadingScripts.has(script) || ranScripts.has(script) || loadedText.has(script) ||
                script.ownerDocument !== document || !script.hasAttribute("src") || !asyncScript(script))
                return false;
            const name = resolve(script.getAttribute("src"));
            const local = browserPage && /^data:/i.test(name);
            if (!name || !local && !/^https?:/i.test(name))
                return false;
            const id = ++xhrSends, blocking = script.isConnected;
            const finish = result => {
                if (scriptEventPending.has(script)) {
                    addTimer(() => finish(result), 0, [], false);
                    return;
                }
                loadingScripts.delete(script);
                if (scriptStates.get(script) === "loading")
                    scriptState(script, "loaded");
                if (result && result.body != null && !(result.status >= 400)) {
                    if (script.isConnected)
                        executeText(script, result.body, name);
                    else
                        loadedText.set(script, [result.body, name]);
                } else {
                    N.report("script not loaded: " + name);
                    scriptEvent(script, "error");
                }
                if (blocking && !--scriptLoadsPending && afterScriptLoads) {
                    const fn = afterScriptLoads;
                    afterScriptLoads = null;
                    fn();
                }
            };
            loadingScripts.add(script);
            if (blocking)
                scriptLoadsPending++;
            if (local) {
                scriptState(script, "loading");
                addTimer(() => finish({ body: scriptText(name) }), 0, [], false);
                return true;
            }
            xhrPending.set(id, finish);
            if (N.request("GET", name, "", null, id, true) !== true) {
                xhrPending.delete(id);
                loadingScripts.delete(script);
                if (blocking)
                    scriptLoadsPending--;
                return false;
            }
            scriptState(script, "loading");
            return true;
        };
        const insertLoaded = script => {
            if (loadingScripts.has(script))
                return true;
            const loaded = loadedText.get(script);
            if (!loaded)
                return false;
            loadedText.delete(script);
            executeText(script, loaded[0], loaded[1]);
            scriptState(script, "complete");
            return true;
        };
        Object.defineProperty(document, "__lntLoadScript", { configurable: true, value: script => {
            if (ranScripts.has(script) || loadingScripts.has(script) || loadedText.has(script) ||
                script.ownerDocument !== document || loadExternal(script))
                return;
            if (!scriptsStarted || parsing || !script.isConnected)
                return;
            const mode = documentMode(document);
            const state = value => {
                scriptStates.set(script, value);
                if (mode < 11)
                    fire(script, "readystatechange");
            };
            ranScripts.add(script);
            if (mode < 11)
                state("loading");
            addTimer(() => {
                const previous = current;
                try { runScriptBody(script); }
                catch (e) { N.report("script: " + e); }
                finally { current = previous; }
                if (mode < 10)
                    state("loaded");
                else
                    scriptStates.set(script, "complete");
                if (!browserPage)
                    fire(script, "load");
            }, 0, [], false);
        } });
        Object.defineProperty(document, "__lntRunInserted", { configurable: true, value: scripts => {
            if (!scriptsStarted && !parsing)
                return;
            for (const script of scripts) {
                if (ranScripts.has(script) || !script.isConnected || script.ownerDocument !== document)
                    continue;
                if (parsing && parserScripts.has(script))
                    continue;
                if (insertLoaded(script) || loadExternal(script) || parsing && !browserPage)
                    continue;
                if (!script.hasAttribute("src") && script.textContent === "")
                    continue;
                const previous = current;
                try { runScript(script); }
                catch (e) { N.report("inserted script: " + e); }
                finally { current = previous; }
            }
        } });
        if (!g.__lntScriptHook) {
            g.__lntScriptHook = true;
            const isScript = n => !!n && n.nodeType === 1 && n.localName === "script";
            const candidates = n => !n || (n.nodeType !== 1 && n.nodeType !== 11) ? [] : [...(isScript(n) ? [n] : []), ...n.querySelectorAll("script")];
            for (const probe of [document.createElement("div"), document.createDocumentFragment()]) {
                for (const name of ["appendChild", "insertBefore", "replaceChild"]) {
                    let owner = probe;
                    while (owner && !Object.prototype.hasOwnProperty.call(owner, name))
                        owner = Object.getPrototypeOf(owner);
                    const hookedDesc = owner && getOwnDesc(owner, name);
                    if (!hookedDesc || typeof hookedDesc.value !== "function" || hookedDesc.value.__lntHooked)
                        continue;
                    const original = hookedDesc.value;
                    const hooked = function (node, ...rest) {
                        const scripts = candidates(node);
                        const result = original.call(this, node, ...rest);
                        const d = scripts.length ? scripts[0].ownerDocument : null;
                        if (d && typeof d.__lntRunInserted === "function")
                            d.__lntRunInserted(scripts);
                        return result;
                    };
                    hooked.__lntHooked = true;
                    Object.defineProperty(owner, name, { configurable: true, writable: true, value: hooked });
                    if (legacyToStringMode())
                        hostMethodProp(owner, name);
                }
            }
        }
        const WINDOW_INTERFACES = [
            "Attr", "CSSRule", "CSSStyleDeclaration", "CSSStyleRule", "CSSStyleSheet", "CharacterData", "ClientRect", "ClientRectList",
            "Comment", ["Console", 10], "ControlRangeCollection", ["Crypto", 11], "CustomEvent", "DOMException", "DOMImplementation", "DOMParser",
            ["DOMTokenList", 10], "Document", "DocumentFragment", "DocumentType", "Element", ["ErrorEvent", 10], "Event", "HTMLAnchorElement", "HTMLAreaElement",
            "HTMLBRElement", "HTMLBaseElement", "HTMLBaseFontElement", "HTMLBlockElement", "HTMLBodyElement", "HTMLButtonElement",
            "HTMLCollection", "HTMLDDElement", "HTMLDListElement", "HTMLDTElement", "HTMLDirectoryElement", "HTMLDivElement",
            ["HTMLDocument", 11], "HTMLElement", "HTMLEmbedElement", "HTMLFieldSetElement", "HTMLFontElement", "HTMLFormElement",
            "HTMLFrameElement", "HTMLFrameSetElement", "HTMLHRElement", "HTMLHeadElement", "HTMLHeadingElement", "HTMLHtmlElement",
            "HTMLIFrameElement", "HTMLImageElement", "HTMLInputElement", "HTMLLIElement", "HTMLLabelElement", "HTMLLegendElement",
            "HTMLLinkElement", "HTMLMenuElement", "HTMLMetaElement", "HTMLModElement", "HTMLOListElement", "HTMLObjectElement",
            "HTMLOptionElement", "HTMLParagraphElement", "HTMLParamElement", "HTMLPhraseElement", "HTMLPreElement", "HTMLQuoteElement",
            "HTMLScriptElement", "HTMLSelectElement", "HTMLSpanElement", "HTMLStyleElement", "HTMLTableCaptionElement",
            "HTMLTableCellElement", "HTMLTableColElement", "HTMLTableDataCellElement", "HTMLTableElement", "HTMLTableHeaderCellElement",
            "HTMLTableRowElement", "HTMLTableSectionElement", "HTMLTextAreaElement", "HTMLTitleElement", "HTMLUListElement",
            "HTMLUnknownElement", "History", "Image", "KeyboardEvent", "MSCSSProperties", "MSCSSRuleList", "MSCurrentStyleCSSProperties",
            "MSEventObj", ["MSNamespaceInfo", 9, 9], ["MSNamespaceInfoCollection", 9, 9], ["MSSelection", 9, 10], "MSStyleCSSProperties", ["MediaQueryList", 10],
            "MessageEvent", ["MimeTypeArray", 11], "MouseEvent", ["MutationObserver", 11], "NamedNodeMap", "Navigator", "Node", "NodeList",
            "Option", ["PageTransitionEvent", 11], "Performance", "PerformanceNavigation", "PerformanceTiming", ["PluginArray", 11],
            ["ProgressEvent", 10], "Range", "SVGCircleElement", "SVGElement", "SVGSVGElement", "SVGTSpanElement", "SVGTextContentElement",
            "SVGTextPositioningElement", "Screen", "Storage", "StorageEvent", "StyleSheet", "StyleSheetList", ["SubtleCrypto", 11], "Text",
            "TextRange", "UIEvent", "Window", ["XDomainRequest", 9, 10], ["XMLDocument", 11], "XMLHttpRequest", "XMLSerializer"];
        const CONSTRUCTIBLE = new Set(["DOMParser", "Image", "MutationObserver", "Option", "XDomainRequest", "XMLHttpRequest", "XMLSerializer"]);
        /* FIXME: these stay functions, linkedom makes new documents through the constructor property */
        const ENGINE_MADE = new Set(["Document", "HTMLDocument", "XMLDocument"]);
        /* from mode 9 on an interface without a constructor is an object, not a function (es5.js prototypes) */
        const interfaceObjects = () => {
            for (const entry of WINDOW_INTERFACES) {
                const name = typeof entry === "string" ? entry : entry[0], desc = Object.getOwnPropertyDescriptor(g, name);
                const ctor = desc && desc.value, proto = typeof ctor === "function" ? ctor.prototype : null;
                if (CONSTRUCTIBLE.has(name) || ENGINE_MADE.has(name) || !proto || typeof proto !== "object" || !desc.configurable)
                    continue;
                const object = {};
                for (const key of Reflect.ownKeys(ctor)) {
                    const member = Object.getOwnPropertyDescriptor(ctor, key);
                    if (!["length", "name", "prototype", "arguments", "caller", "toString"].includes(key))
                        Object.defineProperty(object, key, member);
                }
                engineClasses.set(name, ctor);
                Object.defineProperty(object, "prototype", { configurable: false, enumerable: false, writable: false, value: proto });
                Object.defineProperty(object, Symbol.toStringTag, { configurable: true, value: name });
                Object.defineProperty(object, Symbol.hasInstance, { configurable: true, value: o => isPrototypeOf.call(proto, o) });
                Object.defineProperty(proto, "constructor", { configurable: true, enumerable: false, writable: true, value: object });
                Object.defineProperty(g, name, { configurable: true, enumerable: false, writable: true, value: object });
            }
        };
        const isPrototypeOf = Object.prototype.isPrototypeOf;
        /* linkedom clones a fragment through its constructor property, which the interface of the window replaced */
        const fragmentClone = () => {
            let owner = document.createDocumentFragment();
            while (owner && !Object.prototype.hasOwnProperty.call(owner, "cloneNode"))
                owner = Object.getPrototypeOf(owner);
            const desc = owner && Object.getOwnPropertyDescriptor(owner, "cloneNode");
            if (!desc || !desc.configurable || typeof desc.value !== "function")
                return;
            const cloneNode = { cloneNode(deep) {
                if (this.nodeType !== 11)
                    return desc.value.call(this, deep);
                const copy = this.ownerDocument.createDocumentFragment();
                if (deep)
                    for (const child of [...this.childNodes])
                        copy.appendChild(child.cloneNode(true));
                return copy;
            } }.cloneNode;
            nativeSource(cloneNode, "cloneNode");
            Object.defineProperty(owner, "cloneNode", { ...desc, value: cloneNode });
        };
        const WINDOW_PROTO_MEMBERS = [
            "addEventListener", "alert", "atob", "attachEvent", "blur", "btoa", "cancelAnimationFrame", "clearInterval", "clearTimeout",
            "close", "closed", "confirm", "console", "createPopup", "crypto", "defaultStatus", "detachEvent", "devicePixelRatio", "dispatchEvent",
            "document", "event", "execScript", "external", "focus", "frames", "getComputedStyle", "getSelection", "globalThis", "history", "innerHeight", "innerWidth",
            "length", "localStorage", "location", "matchMedia", "msCrypto", "navigator", "open", "opener", "outerHeight", "outerWidth",
            "pageXOffset", "pageYOffset", "parent", "performance", "postMessage", "print", "prompt", "removeEventListener",
            "requestAnimationFrame", "screen", "scroll", "scrollBy", "scrollTo", "self", "sessionStorage", "setInterval", "setTimeout",
            "showModalDialog", "status", "toStaticHTML", "top", "window"];
        const windowInterface = name => {
            if (typeof window[name] === "function")
                return window[name];
            const ctor = { [name]: function () { throw new g.TypeError("Invalid calling object"); } }[name];
            Object.defineProperty(ctor.prototype, "constructor", { configurable: true, writable: true, enumerable: false, value: ctor });
            return ctor;
        };
        const IE_TAG_IFACES = {
            a: "Anchor", abbr: "Phrase", acronym: "Phrase", address: "Block", area: "Area", audio: "Audio", b: "Phrase", base: "Base",
            basefont: "BaseFont", bdi: "Unknown", bdo: "Phrase", big: "Phrase", blockquote: "Block", body: "Body", br: "BR", button: "Button",
            canvas: "Canvas", caption: "TableCaption", center: "Block", cite: "Phrase", code: "Phrase", col: "TableCol", colgroup: "TableCol",
            data: "Unknown", datalist: "DataList", dd: "DD", del: "Mod", details: "Unknown", dfn: "Phrase", dialog: "Unknown", dir: "Directory",
            div: "Div", dl: "DList", dt: "DT", em: "Phrase", embed: "Embed", fieldset: "FieldSet", font: "Font", form: "Form", frame: "Frame",
            frameset: "FrameSet", h1: "Heading", h2: "Heading", h3: "Heading", h4: "Heading", h5: "Heading", h6: "Heading", h7: "Unknown",
            head: "Head", hr: "HR", html: "Html", i: "Phrase", iframe: "IFrame", img: "Image", input: "Input", ins: "Mod", kbd: "Phrase",
            label: "Label", legend: "Legend", li: "LI", link: "Link", main: "Unknown", map: "Map", menu: "Menu", meta: "Meta", meter: "Unknown",
            object: "Object", ol: "OList", optgroup: "OptGroup", option: "Option", output: "Unknown", p: "Paragraph", param: "Param",
            picture: "Unknown", pre: "Pre", progress: "Progress", q: "Quote", rp: "Phrase", rt: "Phrase", ruby: "Phrase", s: "Phrase",
            samp: "Phrase", script: "Script", select: "Select", small: "Phrase", source: "Source", span: "Span", strike: "Phrase",
            strong: "Phrase", style: "Style", sub: "Phrase", summary: "Unknown", sup: "Phrase", svg: "Unknown", table: "Table",
            tbody: "TableSection", td: "TableDataCell", template: "Unknown", textarea: "TextArea", tfoot: "TableSection", th: "TableHeaderCell",
            thead: "TableSection", time: "Unknown", title: "Title", tr: "TableRow", track: "Track", tt: "Phrase", u: "Phrase", ul: "UList",
            var: "Phrase", video: "Video", winetest: "Unknown" };
        const IE_ELEMENT_TAGS = new Set(["article", "aside", "figcaption", "figure", "footer", "header", "mark", "nav", "noframes", "noscript",
                                         "section", "wbr"]);
        const ieAdopted = new WeakSet();
        const IE_SVG_IFACES = { svg: "SVGSVGElement", circle: "SVGCircleElement", tspan: "SVGTSpanElement" };
        const ieRetag = el => {
            if (foreignNames.has(el))
                return el;
            if (el && el.nodeType === 1 && el.namespaceURI === "http://www.w3.org/2000/svg") {
                const name = Object.prototype.hasOwnProperty.call(IE_SVG_IFACES, el.localName) ? IE_SVG_IFACES[el.localName] : null;
                const proto = name && typeof engineClass(name) === "function" ? engineClass(name).prototype : null, cur = Object.getPrototypeOf(el);
                if (proto && cur && cur !== proto && Object.prototype.isPrototypeOf.call(cur, proto))
                    Object.setPrototypeOf(el, proto);
                return el;
            }
            if (!el || el.nodeType !== 1 || (el.namespaceURI && el.namespaceURI !== "http://www.w3.org/1999/xhtml"))
                return el;
            const tag = String(el.localName).toLowerCase(), cur = Object.getPrototypeOf(el);
            const generic = g.HTMLElement && cur === g.HTMLElement.prototype && !IE_ELEMENT_TAGS.has(tag) ? engineClass("HTMLUnknownElement") : null;
            const ctor = Object.prototype.hasOwnProperty.call(IE_TAG_IFACES, tag) ? engineClass("HTML" + IE_TAG_IFACES[tag] + "Element") : generic;
            const target = typeof ctor === "function" ? ctor.prototype : null;
            if (!target || !cur || cur === target)
                return el;
            if (reflectProtoSet.has(cur) && Object.getPrototypeOf(cur) === target && ieReflectMergeable(tag, reflectMode(el))) {
                reflectInstall(target, tag, reflectMode(el));
                Object.setPrototypeOf(el, target);
                return el;
            }
            if (Object.prototype.isPrototypeOf.call(target, el))
                return el;
            if (IE_TAG_IFACES[tag] === "Unknown" && g.HTMLElement && Object.getPrototypeOf(target) === g.HTMLElement.prototype
                && Object.prototype.isPrototypeOf.call(g.HTMLElement.prototype, cur)) {
                Object.setPrototypeOf(el, target);
                return el;
            }
            if (Object.prototype.isPrototypeOf.call(cur, target)) {
                Object.setPrototypeOf(el, target);
                return el;
            }
            const between = [];
            let base = cur;
            while (base && !ieInterfaceProtos.has(base)) {
                between.push(base);
                base = Object.getPrototypeOf(base);
            }
            if (!base)
                return el;
            if (base !== target) {
                if (!ieAdopted.has(target) && Object.getPrototypeOf(target) === Object.prototype && Object.getOwnPropertyNames(target).length === 1) {
                    ieAdopted.add(target);
                    Object.setPrototypeOf(target, base);
                } else if (Object.getPrototypeOf(target) !== base)
                    return el;
            }
            if (ieColorMergeable(tag, target, base, between, reflectMode(el)) && colorMerge(target, tag)) {
                const skip = new Set(["constructor", "setAttribute", "getAttribute", "removeAttribute", ...COLOR_PROPS[tag]]);
                for (const b of between)
                    for (const k of Reflect.ownKeys(b))
                        if (!skip.has(k) && !Object.prototype.hasOwnProperty.call(target, k))
                            Object.defineProperty(target, k, Object.getOwnPropertyDescriptor(b, k));
                if (Object.prototype.hasOwnProperty.call(REFLECT_PROPS, tag))
                    reflectInstall(target, tag, reflectMode(el));
                Object.setPrototypeOf(el, target);
                return el;
            }
            const deepest = between[between.length - 1], owner = ieInserted.get(deepest);
            if (between.length === 1 && reflectProtoSet.has(deepest) && Object.getPrototypeOf(deepest) === base && Object.getPrototypeOf(target) === base && ieReflectMergeable(tag, reflectMode(el))) {
                reflectInstall(target, tag, reflectMode(el));
                Object.setPrototypeOf(el, target);
                return el;
            }
            if (deepest && owner === undefined && Object.getPrototypeOf(deepest) === base && (reflectProtoSet.has(deepest) || colorProtoSet.has(deepest))) {
                ieInserted.set(deepest, target);
                Object.setPrototypeOf(deepest, target);
            }
            return el;
        };
        const ieInterfaceProtos = new WeakSet(), ieInserted = new WeakMap();
        const ieColorMergeable = (tag, target, base, between, mode) => {
            const own = (o, k) => Object.prototype.hasOwnProperty.call(o, k);
            if (!own(COLOR_PROPS, tag) || Object.getPrototypeOf(target) !== base || !between.length
                || !between.every(b => colorProtoSet.has(b) || reflectProtoSet.has(b)) || Object.getPrototypeOf(between[between.length - 1]) !== base)
                return false;
            const allowed = IE_LAYOUT[mode] && IE_LAYOUT[mode]["HTML" + IE_TAG_IFACES[tag] + "Element"];
            const specs = own(REFLECT_PROPS, tag) ? REFLECT_PROPS[tag][1] : {};
            const names = [...COLOR_PROPS[tag], ...Object.keys(specs).filter(n => mode <= (specs[n].maxMode ?? 11))];
            if (!allowed || !names.every(n => allowed.includes(n)))
                return false;
            const colors = JSON.stringify(COLOR_PROPS[tag]), reflects = t => own(REFLECT_PROPS, t) ? REFLECT_PROPS[t] : null;
            return Object.keys(IE_TAG_IFACES).every(t => {
                if (IE_TAG_IFACES[t] !== IE_TAG_IFACES[tag])
                    return true;
                if (!own(COLOR_PROPS, t) || JSON.stringify(COLOR_PROPS[t]) !== colors)
                    return false;
                const a = reflects(t), b = reflects(tag);
                if (!a || !b)
                    return a === b;
                return a[0] === b[0] && Object.keys(a[1]).length === Object.keys(b[1]).length && Object.keys(b[1]).every(n => a[1][n] === b[1][n]);
            });
        };
        const ieReflectMergeable = (tag, mode) => {
            const own = (o, k) => Object.prototype.hasOwnProperty.call(o, k);
            if (!own(REFLECT_PROPS, tag) || own(COLOR_PROPS, tag))
                return false;
            const iface = "HTML" + IE_TAG_IFACES[tag] + "Element", allowed = IE_LAYOUT[mode] && IE_LAYOUT[mode][iface];
            const specs = REFLECT_PROPS[tag][1], names = Object.keys(specs).filter(n => mode <= (specs[n].maxMode ?? 11));
            const same = t => own(REFLECT_PROPS, t) && !own(COLOR_PROPS, t) && REFLECT_PROPS[t][0] === REFLECT_PROPS[tag][0]
                && Object.keys(REFLECT_PROPS[t][1]).length === Object.keys(specs).length && Object.keys(specs).every(n => REFLECT_PROPS[t][1][n] === specs[n]);
            if (Object.keys(IE_TAG_IFACES).every(t => IE_TAG_IFACES[t] !== IE_TAG_IFACES[tag] || same(t)))
                return true;
            if (!allowed || !names.every(n => allowed.includes(n)))
                return false;
            return Object.keys(IE_TAG_IFACES).every(t => IE_TAG_IFACES[t] !== IE_TAG_IFACES[tag] || !own(REFLECT_PROPS, t)
                || (!own(COLOR_PROPS, t) && REFLECT_PROPS[t][0] === REFLECT_PROPS[tag][0] && Object.keys(REFLECT_PROPS[t][1]).every(n => !own(specs, n) || REFLECT_PROPS[t][1][n] === specs[n])));
        };
        const ieElementToString = () => {
            const own = (o, k) => Object.prototype.hasOwnProperty.call(o, k);
            let owner = document.createElement("div");
            while (owner && !own(owner, "toString"))
                owner = Object.getPrototypeOf(owner);
            if (!owner || !g.Element || owner !== g.Element.prototype)
                return;
            const serialize = owner.toString, mine = new WeakSet();
            const markup = el => {
                for (let p = Object.getPrototypeOf(el); p && p !== owner; p = Object.getPrototypeOf(p)) {
                    if (own(p, "toString") && !mine.has(p.toString))
                        return withMarkup(p.toString, el, []);
                    if (ieFlatMarkup.has(p))
                        return withMarkup(ieFlatMarkup.get(p), el, []);
                }
                return withMarkup(serialize, el, []);
            };
            let outer = owner;
            while (outer && !own(outer, "outerHTML"))
                outer = Object.getPrototypeOf(outer);
            const outerDesc = outer && Object.getOwnPropertyDescriptor(outer, "outerHTML");
            if (!outerDesc || !outerDesc.get || !outerDesc.configurable)
                return;
            Object.defineProperty(outer, "outerHTML", { configurable: true, enumerable: outerDesc.enumerable,
                get: Object.getOwnPropertyDescriptor({ get outerHTML() { return markup(this); } }, "outerHTML").get,
                set: Object.getOwnPropertyDescriptor({ set outerHTML(v) {
                    const parent = this.parentNode;
                    outerDesc.set.call(this, v);
                    if (handlerMarkup(v))
                        installAttributeHandlers(parent);
                } }, "outerHTML").set });
            const serializer = g.XMLSerializer && g.XMLSerializer.prototype;
            const serializeToString = serializer && serializer.serializeToString;
            if (typeof serializeToString === "function" && own(serializer, "serializeToString"))
                Object.defineProperty(serializer, "serializeToString", { configurable: true, writable: true,
                    enumerable: Object.getOwnPropertyDescriptor(serializer, "serializeToString").enumerable,
                    value: ({ serializeToString(node, ...rest) { return node && node.nodeType === 1 ? markup(node) : serializeToString.call(this, node, ...rest); } }).serializeToString });
            const nodeProto = g.Node && g.Node.prototype && own(g.Node.prototype, "toString") && Object.prototype.isPrototypeOf.call(g.Node.prototype, owner) ? g.Node.prototype : null;
            const nodeToString = nodeProto && nodeProto.toString;
            const withMarkup = (fn, self, args) => {
                if (own(owner, "toString"))
                    return fn.apply(self, args);
                Object.defineProperty(owner, "toString", { configurable: true, writable: true, enumerable: false, value: serialize });
                if (nodeProto)
                    Object.defineProperty(nodeProto, "toString", { configurable: true, writable: true, enumerable: false, value: nodeToString });
                const swapped = [];
                for (const [proto, markupFn] of ieMarkupOverrides) {
                    const desc = Object.getOwnPropertyDescriptor(proto, "toString");
                    if (desc && !mine.has(desc.value))
                        continue;
                    swapped.push([proto, desc]);
                    if (markupFn)
                        Object.defineProperty(proto, "toString", { configurable: true, writable: true, enumerable: false, value: markupFn });
                    else
                        delete proto.toString;
                }
                try { return fn.apply(self, args); }
                finally {
                    for (const [proto, desc] of swapped)
                        if (desc)
                            Object.defineProperty(proto, "toString", desc);
                        else
                            delete proto.toString;
                    delete owner.toString;
                    if (nodeProto)
                        delete nodeProto.toString;
                }
            };
            let inner = owner;
            while (inner && !own(inner, "innerHTML"))
                inner = Object.getPrototypeOf(inner);
            const innerDesc = inner && Object.getOwnPropertyDescriptor(inner, "innerHTML");
            if (innerDesc && innerDesc.get && innerDesc.configurable)
                Object.defineProperty(inner, "innerHTML", { configurable: true, enumerable: innerDesc.enumerable,
                    get: Object.getOwnPropertyDescriptor({ get innerHTML() { return withMarkup(innerDesc.get, this, []); } }, "innerHTML").get,
                    set: Object.getOwnPropertyDescriptor({ set innerHTML(v) {
                        innerDesc.set.call(this, v);
                        if (handlerMarkup(v))
                            installAttributeHandlers(this);
                    } }, "innerHTML").set });
            const wrapped = new WeakSet();
            for (const start of [document, document.createDocumentFragment()])
                for (let p = start; p && p !== Object.prototype && p !== nodeProto; p = Object.getPrototypeOf(p)) {
                    if (wrapped.has(p) || !own(p, "toString"))
                        continue;
                    wrapped.add(p);
                    const desc = Object.getOwnPropertyDescriptor(p, "toString"), orig = desc.value;
                    if (typeof orig !== "function" || !desc.configurable)
                        continue;
                    Object.defineProperty(p, "toString", { configurable: true, writable: desc.writable, enumerable: desc.enumerable,
                        value: ({ toString(...args) { return withMarkup(orig, this, args); } }).toString });
                }
            delete owner.toString;
            if (nodeProto)
                delete nodeProto.toString;
            for (const name of ["HTMLAnchorElement", "HTMLAreaElement"]) {
                const proto = typeof engineClass(name) === "function" ? engineClass(name).prototype : null;
                if (!proto || own(proto, "toString"))
                    continue;
                const toString = ({ toString() { const href = this.href; return typeof href === "string" ? href : ""; } }).toString;
                const areaToString = name === "HTMLAreaElement" ? ({ toString() {
                    /* on anything but an area it fails with 0x8000ffff (documentmode prototypes) */
                    if (!this || this.localName !== "area")
                        reflectFail(0x8000ffff);
                    const href = this.href;
                    return typeof href === "string" ? href : "";
                } }).toString : toString;
                mine.add(areaToString);
                ieMarkupOverrides.push([proto, null]);
                Object.defineProperty(proto, "toString", { configurable: true, writable: true, enumerable: false, value: areaToString });
            }
        };
        const IE_ELEMENT_MEMBERS = [
            "childElementCount", "clientHeight", "clientLeft", "clientTop", "clientWidth", ["fireEvent", 9, 10], "firstElementChild",
            "getAttribute", "getAttributeNS", "getAttributeNode", "getAttributeNodeNS", "getBoundingClientRect", "getClientRects",
            "getElementsByTagName", "getElementsByTagNameNS", "hasAttribute", "hasAttributeNS", "lastElementChild",
            ["msContentZoomFactor", 10], ["msGetRegionContent", 10], ["msGetUntransformedBounds", 11], "msMatchesSelector",
            ["msRegionOverflow", 10], ["msReleasePointerCapture", 10], ["msRequestFullscreen", 11], ["msSetPointerCapture", 10],
            ["msZoomTo", 11], "nextElementSibling", ["ongotpointercapture", 11], ["onlostpointercapture", 11], ["onmsgesturechange", 10],
            ["onmsgesturedoubletap", 10], ["onmsgestureend", 10], ["onmsgesturehold", 10], ["onmsgesturestart", 10], ["onmsgesturetap", 10],
            ["onmsgotpointercapture", 10], ["onmsinertiastart", 10], ["onmslostpointercapture", 10], ["onmspointercancel", 10],
            ["onmspointerdown", 10], ["onmspointerenter", 11], ["onmspointerhover", 10, 10], ["onmspointerleave", 11], ["onmspointermove", 10],
            ["onmspointerout", 10], ["onmspointerover", 10], ["onmspointerup", 10], ["onpointercancel", 11], ["onpointerdown", 11],
            ["onpointerenter", 11], ["onpointerleave", 11], ["onpointermove", 11], ["onpointerout", 11], ["onpointerover", 11],
            ["onpointerup", 11], "previousElementSibling", "querySelector", "querySelectorAll", ["releasePointerCapture", 11],
            "removeAttribute", "removeAttributeNS", "removeAttributeNode", "scrollHeight", "scrollLeft", "scrollTop", "scrollWidth",
            "setAttribute", "setAttributeNS", "setAttributeNode", "setAttributeNodeNS", ["setPointerCapture", 11], "tagName", "constructor"];
        const IE_DOCUMENT_MEMBERS = [
            "Script", "URL", "URLUnencoded", "activeElement", "adoptNode", "alinkColor", "all", "anchors", "applets",
            ["attachEvent", 9, 10], "bgColor", "body", ["captureEvents", 11], "characterSet", "charset", ["clear", 10], "close",
            "compatMode", "compatible", "cookie", "createAttribute", "createAttributeNS", "createCDATASection", "createComment",
            "createDocumentFragment", "createElement", "createElementNS", "createEvent", ["createEventObject", 9, 10],
            "createNodeIterator", "createProcessingInstruction", "createRange", ["createStyleSheet", 9, 10], "createTextNode",
            "createTreeWalker", "defaultCharset", "defaultView", "designMode", ["detachEvent", 9, 10], "dir", "doctype", "documentElement",
            "documentMode", "domain", "elementFromPoint", "embeds", "execCommand", "execCommandShowHelp", "fgColor", "fileCreatedDate",
            "fileModifiedDate", ["fileSize", 9, 10], "fileUpdatedDate", ["fireEvent", 9, 10], "focus", "forms", "frames", "getElementById",
            "getElementsByClassName", "getElementsByName", "getElementsByTagName", "getElementsByTagNameNS", "getSelection", "hasFocus",
            "head", ["hidden", 10], "images", "implementation", "importNode", "inputEncoding", "lastModified", "linkColor", "links",
            "location", "media", "mimeType", ["msCSSOMElementFloatMetrics", 10], "msCapsLockWarningOff", ["msElementsFromPoint", 10],
            ["msElementsFromRect", 10], ["msExitFullscreen", 11], ["msFullscreenElement", 11], ["msFullscreenEnabled", 11],
            ["msHidden", 10], ["msVisibilityState", 10], "nameProp", ["namespaces", 9, 9], "onabort", "onactivate",
            ["onafterupdate", 9, 10], "onbeforeactivate", "onbeforedeactivate", ["onbeforeeditfocus", 9, 10], ["onbeforeupdate", 9, 10],
            "onblur", "oncanplay", "oncanplaythrough", ["oncellchange", 9, 10], "onchange", "onclick", "oncontextmenu",
            ["oncontrolselect", 9, 10], ["ondataavailable", 9, 10], ["ondatasetchanged", 9, 10], ["ondatasetcomplete", 9, 10],
            "ondblclick", "ondeactivate", "ondrag", "ondragend", "ondragenter", "ondragleave", "ondragover", "ondragstart", "ondrop",
            "ondurationchange", "onemptied", "onended", "onerror", ["onerrorupdate", 9, 10], "onfocus", "onfocusin", "onfocusout",
            "onhelp", "oninput", "onkeydown", "onkeypress", "onkeyup", "onload", "onloadeddata", "onloadedmetadata", "onloadstart",
            "onmousedown", "onmousemove", "onmouseout", "onmouseover", "onmouseup", "onmousewheel", ["onmscontentzoom", 10],
            ["onmsfullscreenchange", 11], ["onmsfullscreenerror", 11], ["onmsgesturechange", 10], ["onmsgesturedoubletap", 10],
            ["onmsgestureend", 10], ["onmsgesturehold", 10], ["onmsgesturestart", 10], ["onmsgesturetap", 10], ["onmsinertiastart", 10],
            ["onmsmanipulationstatechanged", 10], ["onmspointercancel", 10], ["onmspointerdown", 10], ["onmspointerenter", 11],
            "onmspointerhover", ["onmspointerleave", 11], ["onmspointermove", 10], ["onmspointerout", 10], ["onmspointerover", 10],
            ["onmspointerup", 10], "onmssitemodejumplistitemremoved", "onmsthumbnailclick", "onpause", "onplay", "onplaying",
            ["onpointercancel", 11], ["onpointerdown", 11], ["onpointerenter", 11], ["onpointerleave", 11], ["onpointermove", 11],
            ["onpointerout", 11], ["onpointerover", 11], ["onpointerup", 11], "onprogress", ["onpropertychange", 9, 10], "onratechange",
            "onreadystatechange", "onreset", ["onrowenter", 9, 10], ["onrowexit", 9, 10], ["onrowsdelete", 9, 10],
            ["onrowsinserted", 9, 10], "onscroll", "onseeked", "onseeking", "onselect", "onselectionchange", "onselectstart", "onstalled",
            "onstop", "onstoragecommit", "onsubmit", "onsuspend", "ontimeupdate", "onvolumechange", "onwaiting", "open", "parentWindow",
            "plugins", "protocol", "queryCommandEnabled", "queryCommandIndeterm", "queryCommandState", "queryCommandSupported",
            "queryCommandText", "queryCommandValue", "querySelector", "querySelectorAll", "readyState", "referrer", "releaseCapture",
            ["releaseEvents", 11], "removeNode", "replaceNode", "rootElement", "scripts", "security", ["selection", 9, 10], "styleSheets",
            "swapNode", "title", "uniqueID", "updateSettings", ["visibilityState", 10], "vlinkColor", "write", "writeln", "xmlEncoding",
            "xmlStandalone", "xmlVersion", "constructor"];
        const IE_HTMLELEMENT_MEMBERS = [
            "accessKey", ["addBehavior", 9, 10], ["addFilter", 9, 9], ["all", 9, 10], "applyElement", ["attachEvent", 9, 10],
            ["behaviorUrns", 9, 10], "blur", "canHaveChildren", "canHaveHTML", "children", ["classList", 10], "className",
            "clearAttributes", "click", "componentFromPoint", "contains", "contentEditable", "createControlRange", "currentStyle",
            ["dataset", 11], ["detachEvent", 9, 10], "dir", "disabled", ["doScroll", 9, 10], ["document", 9, 9], "dragDrop",
            ["draggable", 10], ["filters", 9, 9], "focus", "getAdjacentText", "getElementsByClassName", ["hidden", 11], "hideFocus", "id",
            "innerHTML", "innerText", "insertAdjacentElement", "insertAdjacentHTML", "insertAdjacentText", "isContentEditable",
            "isDisabled", "isMultiLine", "isTextEdit", "lang", "language", "mergeAttributes", ["msGetInputContext", 11], "offsetHeight",
            "offsetLeft", "offsetParent", "offsetTop", "offsetWidth", "onabort", "onactivate", ["onafterupdate", 9, 10],
            "onbeforeactivate", "onbeforecopy", "onbeforecut", "onbeforedeactivate", ["onbeforeeditfocus", 9, 10], "onbeforepaste",
            ["onbeforeupdate", 9, 10], "onblur", "oncanplay", "oncanplaythrough", ["oncellchange", 9, 10], "onchange", "onclick",
            "oncontextmenu", ["oncontrolselect", 9, 10], "oncopy", ["oncuechange", 10], "oncut", ["ondataavailable", 9, 10],
            ["ondatasetchanged", 9, 10], ["ondatasetcomplete", 9, 10], "ondblclick", "ondeactivate", "ondrag", "ondragend", "ondragenter",
            "ondragleave", "ondragover", "ondragstart", "ondrop", "ondurationchange", "onemptied", "onended", "onerror",
            ["onerrorupdate", 9, 10], ["onfilterchange", 9, 10], "onfocus", "onfocusin", "onfocusout", "onhelp", "oninput", "onkeydown",
            "onkeypress", "onkeyup", ["onlayoutcomplete", 9, 10], "onload", "onloadeddata", "onloadedmetadata", "onloadstart",
            ["onlosecapture", 9, 10], "onmousedown", "onmouseenter", "onmouseleave", "onmousemove", "onmouseout", "onmouseover",
            "onmouseup", "onmousewheel", ["onmove", 9, 10], ["onmoveend", 9, 10], ["onmovestart", 9, 10], ["onmscontentzoom", 10],
            ["onmsmanipulationstatechanged", 10], "onpaste", "onpause", "onplay", "onplaying", "onprogress", ["onpropertychange", 9, 10],
            "onratechange", ["onreadystatechange", 9, 10], "onreset", ["onresize", 9, 10], ["onresizeend", 9, 10],
            ["onresizestart", 9, 10], ["onrowenter", 9, 10], ["onrowexit", 9, 10], ["onrowsdelete", 9, 10], ["onrowsinserted", 9, 10],
            "onscroll", "onseeked", "onseeking", "onselect", "onselectstart", "onstalled", "onsubmit", "onsuspend", "ontimeupdate",
            "onvolumechange", "onwaiting", "outerHTML", "outerText", "parentElement", "parentTextEdit", ["readyState", 9, 10],
            "recordNumber", "releaseCapture", ["removeBehavior", 9, 10], ["removeFilter", 9, 9], "removeNode", "replaceAdjacentText",
            "replaceNode", "runtimeStyle", ["scopeName", 9, 9], "scrollIntoView", "setActive", "setCapture", "sourceIndex",
            ["spellcheck", 10], "style", "swapNode", "tabIndex", ["tagUrn", 9, 9], "title", "uniqueID", "uniqueNumber", "constructor"];
        const ieHiddenLayers = new WeakMap(), ieDispatchers = new WeakSet();
        const ieResolve = (obj, name, withOwn) => {
            for (let p = withOwn ? obj : Object.getPrototypeOf(obj); p; p = Object.getPrototypeOf(p)) {
                const desc = Object.getOwnPropertyDescriptor(p, name);
                if (desc && !ieDispatchers.has(desc.get || desc.value))
                    return desc;
            }
            return null;
        };
        const ieHiddenHolders = new WeakSet();
        const ieOwner = (samples, name) => {
            for (const sample of samples)
                for (let p = sample; p; p = Object.getPrototypeOf(p)) {
                    const desc = Object.getOwnPropertyDescriptor(p, name);
                    if (desc && !ieDispatchers.has(desc.get || desc.value))
                        return p;
                }
            return null;
        };
        const ieCopyMissing = (proto, members, mode, samples, opts = null) => {
            if (!proto || typeof proto !== "object")
                return;
            const allowed = members.filter(m => typeof m === "string" || (mode >= m[1] && (m.length < 3 || mode <= m[2]))).map(m => typeof m === "string" ? m : m[0]);
            for (const name of allowed) {
                if (name === "constructor" || Object.prototype.hasOwnProperty.call(proto, name) || (opts && /^[A-Z_]+$/.test(name)))
                    continue;
                let found = null;
                for (const sample of samples)
                    if (sample && (found = ieResolve(sample, name, true)))
                        break;
                if (!opts && (!found || (!found.get && typeof found.value !== "function")))
                    continue;
                if (opts ? !opts.methods.test(name) : found.get) {
                    const get = Object.getOwnPropertyDescriptor({ get [name]() {
                        const target = opts ? opts.target(this) : undefined;
                        if (target)
                            return opts.wrap(name, Reflect.get(target, name));
                        const desc = ieResolve(this, name, !!opts);
                        return desc && desc.get ? desc.get.call(this) : desc ? desc.value : undefined;
                    } }, name).get;
                    const set = Object.getOwnPropertyDescriptor({ set [name](v) {
                        const target = opts ? opts.target(this) : undefined;
                        if (target) {
                            Reflect.set(target, name, opts.unwrap(v));
                            return;
                        }
                        const desc = ieResolve(this, name, !!opts);
                        if (desc && desc.set)
                            desc.set.call(this, v);
                        else if (opts && (!desc || desc.writable))
                            Object.defineProperty(this, name, { configurable: true, enumerable: true, writable: true, value: v });
                    } }, name).set;
                    ieDispatchers.add(get);
                    Object.defineProperty(proto, name, { configurable: true, enumerable: true, get, set: opts || found.set ? set : undefined });
                } else {
                    const method = ({ [name](...args) {
                        const target = opts ? opts.target(this) : undefined;
                        if (target) {
                            const f = Reflect.get(target, name);
                            if (typeof f !== "function")
                                throw new g.TypeError("Invalid calling object");
                            return opts.wrap(name, f.apply(target, args.map(opts.unwrap)));
                        }
                        const desc = ieResolve(this, name, !!opts);
                        const f = desc ? (opts && desc.get ? desc.get.call(this) : desc.value) : undefined;
                        if (typeof f !== "function")
                            throw new g.TypeError("Invalid calling object");
                        return f.apply(this, args);
                    } })[name];
                    ieDispatchers.add(method);
                    Object.defineProperty(proto, name, { configurable: true, enumerable: true, writable: true, value: method });
                }
            }
        };
        const ieHideExtras = (proto, members, mode, into) => {
            if (!proto || typeof proto !== "object")
                return;
            const allowed = members.filter(m => typeof m === "string" || (mode >= m[1] && (m.length < 3 || mode <= m[2]))).map(m => typeof m === "string" ? m : m[0]);
            if (into) {
                for (const name of Object.getOwnPropertyNames(proto)) {
                    const desc = Object.getOwnPropertyDescriptor(proto, name);
                    if (!allowed.includes(name) && desc.configurable && !Object.prototype.hasOwnProperty.call(into, name)) {
                        Object.defineProperty(into, name, desc);
                        delete proto[name];
                    }
                }
                return;
            }
            const hidden = {};
            ieHiddenLayers.set(proto, hidden);
            ieHiddenHolders.add(hidden);
            for (const name of Object.getOwnPropertyNames(proto)) {
                const desc = Object.getOwnPropertyDescriptor(proto, name);
                if (!allowed.includes(name) && desc.configurable) {
                    Object.defineProperty(hidden, name, desc);
                    delete proto[name];
                }
            }
            if (Object.getOwnPropertyNames(hidden).length) {
                Object.setPrototypeOf(hidden, Object.getPrototypeOf(proto));
                Object.setPrototypeOf(proto, hidden);
            }
        };
        const IE_LAYOUT_KEEP = new Set(["Node", "Element", "HTMLElement", "Document", "Attr", "Text", "Comment", "CharacterData", "DocumentFragment", "DocumentType"]);
        const IE_LAYOUT = Object.fromEntries(Object.entries(ieLayoutSource).map(([mode, table]) => [mode, Object.fromEntries(Object.entries(table)
            .filter(([name]) => IE_LAYOUT_KEEP.has(name) || /^HTML\w+Element$/.test(name)).map(([name, entry]) => [name, entry[1]]))]));
        const IE_GAPS = { Element: IE_ELEMENT_MEMBERS, HTMLElement: IE_HTMLELEMENT_MEMBERS, Document: IE_DOCUMENT_MEMBERS };
        const ieMembers = (name, mode) => (IE_LAYOUT[mode] && IE_LAYOUT[mode][name] || []).concat("constructor", IE_GAPS[name] || []);
        const ieNodeMembers = () => {
            const proto = g.Node && g.Node.prototype;
            if (!proto || typeof engineClass("Node") !== "function")
                return;
            const constants = { ELEMENT_NODE: 1, ATTRIBUTE_NODE: 2, TEXT_NODE: 3, CDATA_SECTION_NODE: 4, ENTITY_REFERENCE_NODE: 5, ENTITY_NODE: 6,
                                PROCESSING_INSTRUCTION_NODE: 7, COMMENT_NODE: 8, DOCUMENT_NODE: 9, DOCUMENT_TYPE_NODE: 10, DOCUMENT_FRAGMENT_NODE: 11,
                                NOTATION_NODE: 12, DOCUMENT_POSITION_DISCONNECTED: 1, DOCUMENT_POSITION_PRECEDING: 2, DOCUMENT_POSITION_FOLLOWING: 4,
                                DOCUMENT_POSITION_CONTAINS: 8, DOCUMENT_POSITION_CONTAINED_BY: 16, DOCUMENT_POSITION_IMPLEMENTATION_SPECIFIC: 32 };
            for (const target of [proto, g.Node])
                for (const name of Object.keys(constants))
                    if (!Object.prototype.hasOwnProperty.call(target, name))
                        try { Object.defineProperty(target, name, { configurable: false, enumerable: true, writable: false, value: constants[name] }); } catch (e) {}
            const IE_NODE_MEMBERS = ["ATTRIBUTE_NODE", "CDATA_SECTION_NODE", "COMMENT_NODE", "DOCUMENT_FRAGMENT_NODE", "DOCUMENT_NODE",
                "DOCUMENT_POSITION_CONTAINED_BY", "DOCUMENT_POSITION_CONTAINS", "DOCUMENT_POSITION_DISCONNECTED", "DOCUMENT_POSITION_FOLLOWING",
                "DOCUMENT_POSITION_IMPLEMENTATION_SPECIFIC", "DOCUMENT_POSITION_PRECEDING", "DOCUMENT_TYPE_NODE", "ELEMENT_NODE", "ENTITY_NODE",
                "ENTITY_REFERENCE_NODE", "NOTATION_NODE", "PROCESSING_INSTRUCTION_NODE", "TEXT_NODE", "addEventListener", "appendChild",
                "attributes", "childNodes", "cloneNode", "compareDocumentPosition", "dispatchEvent", "firstChild", "hasAttributes",
                "hasChildNodes", "insertBefore", "isDefaultNamespace", "isEqualNode", "isSameNode", "isSupported", "lastChild", "localName",
                "lookupNamespaceURI", "lookupPrefix", "namespaceURI", "nextSibling", "nodeName", "nodeType", "nodeValue", "normalize",
                "ownerDocument", "parentNode", "prefix", "previousSibling", "removeChild", "removeEventListener", "replaceChild",
                "textContent", "constructor"];
            const hiddenNode = {};
            for (const name of Object.getOwnPropertyNames(proto)) {
                const desc = Object.getOwnPropertyDescriptor(proto, name);
                if (!ieMembers("Node", 11).includes(name) && !IE_NODE_MEMBERS.includes(name) && desc.configurable) {
                    Object.defineProperty(hiddenNode, name, desc);
                    delete proto[name];
                }
            }
            if (Object.getOwnPropertyNames(hiddenNode).length) {
                Object.setPrototypeOf(hiddenNode, Object.getPrototypeOf(proto));
                Object.setPrototypeOf(proto, hiddenNode);
            }
            ieCopyMissing(proto, IE_NODE_MEMBERS, 11, [document.createElement("div"), document.createTextNode(""), document]);
            for (const name of ["addEventListener", "dispatchEvent", "removeEventListener"]) {
                if (Object.prototype.hasOwnProperty.call(proto, name))
                    continue;
                let owner = Object.getPrototypeOf(proto);
                while (owner && owner !== Object.prototype && !Object.prototype.hasOwnProperty.call(owner, name))
                    owner = Object.getPrototypeOf(owner);
                const desc = owner && owner !== Object.prototype ? Object.getOwnPropertyDescriptor(owner, name) : null;
                if (desc)
                    Object.defineProperty(proto, name, desc);
            }
        };
        const ieCompatBusy = new WeakMap();
        const ieCompatCall = (self, name, proto, run) => {
            const busy = self !== null && (typeof self === "object" || typeof self === "function") ? ieCompatBusy.get(self) || new Set() : null;
            if (busy && busy.has(name)) {
                const desc = ieResolve(self, name, true);
                return { fallback: desc };
            }
            if (busy) {
                busy.add(name);
                ieCompatBusy.set(self, busy);
            }
            try { return { value: run() }; }
            catch (e) {
                const m = e instanceof Error && /^lntweb-hresult:(\d+)$/.exec(e.message);
                if (!m)
                    throw e;
                const hr = Number(m[1]);
                if ((hr & 0xffff0000) >>> 0 === 0x80700000)
                    throw newDomException(hr & 0xffff);
                reflectFail(hr);
            }
            finally { if (busy) busy.delete(name); }
        };
        const ieFallbackStore = new WeakMap();
        let ieFallbackCommon = null;
        const ieFallbackByName = new Map();
        const ieFallbackSamples = name => {
            /* the samples only take part in checks made while members are installed, so one set serves a document */
            if (!ieFallbackCommon)
                ieFallbackCommon = [document, document.doctype, document.implementation, document.createElement("div"), document.createTextNode(""),
                                    document.createComment(""), document.createAttribute("x"), document.createDocumentFragment(), g.navigator,
                                    g.crypto, g.msCrypto, g.crypto && g.crypto.subtle, g.msCrypto && g.msCrypto.subtle]
                    .filter(o => o !== null && typeof o === "object");
            let out = ieFallbackByName.get(name);
            if (!out) {
                out = ieFallbackCommon.slice();
                for (const tag of Object.keys(IE_TAG_IFACES))
                    if ("HTML" + IE_TAG_IFACES[tag] + "Element" === name)
                        out.push(document.createElement(tag));
                ieFallbackByName.set(name, out);
            }
            return out;
        };
        const IE_STYLE_IFACE = /^IHTML(Style|CSSStyleDeclaration|RuleStyle|CurrentStyle)\d*$/;
        const ieFallbackMember = (proto, name, member, ifaces, kinds) => {
            const ownData = self => {
                const d = self !== null && (typeof self === "object" || typeof self === "function") ? Object.getOwnPropertyDescriptor(self, member) : null;
                return d && "value" in d ? d : null;
            };
            const samples = ieFallbackSamples(name).filter(o => Object.prototype.isPrototypeOf.call(proto, o));
            const handler = /^on[a-z]+$/.test(member);
            const styled = ifaces.some(i => IE_STYLE_IFACE.test(i));
            const reflected = kinds.includes("p") && !!g.HTMLElement && Object.prototype.isPrototypeOf.call(g.HTMLElement.prototype, proto);
            if (kinds === "f") {
                if (!samples.some(o => ownData(o) && typeof ownData(o).value === "function"))
                    return;
                const method = ({ [member](...args) {
                    const d = ownData(this);
                    if (!d || typeof d.value !== "function")
                        throw new g.TypeError("Invalid calling object");
                    return functionApply.call(d.value, this, args);
                } })[member];
                ieDispatchers.add(method);
                Object.defineProperty(proto, member, { configurable: true, enumerable: true, writable: true, value: method });
                return;
            }
            if (!handler && !styled && !reflected && !kinds.includes("p") && !samples.some(o => ownData(o)))
                return;
            const attr = member.toLowerCase(), css = member.replace(/[A-Z]/g, c => "-" + c.toLowerCase());
            const get = Object.getOwnPropertyDescriptor({ get [member]() {
                const d = ownData(this);
                if (d)
                    return d.value;
                if (handler && isEventNode(this))
                    return getHandler(this, member.slice(2));
                if (styled && this && pageFunction(this.getPropertyValue))
                    return String(this.getPropertyValue(css) || "");
                if (reflected && this && this.nodeType === 1) {
                    const v = this.getAttribute(attr);
                    /* FIXME: non-string reflected members return the attribute text instead of the IDL type */
                    return v === null ? (kinds.includes("s") ? "" : null) : v;
                }
                const stored = ieFallbackStore.get(this);
                return stored && stored.has(member) ? stored.get(member) : undefined;
            } }, member).get;
            const set = Object.getOwnPropertyDescriptor({ set [member](v) {
                if (ownData(this) || !kinds.includes("p")) {
                    Object.defineProperty(this, member, { configurable: true, enumerable: true, writable: true, value: v });
                    return;
                }
                if (handler && isEventNode(this)) {
                    setHandler(this, member.slice(2), v);
                    return;
                }
                if (styled && this && pageFunction(this.setProperty)) {
                    if (v === null || v === undefined || v === "")
                        this.removeProperty(css);
                    else
                        this.setProperty(css, String(v));
                    return;
                }
                if (reflected && this && this.nodeType === 1) {
                    this.setAttribute(attr, String(v));
                    return;
                }
                let stored = ieFallbackStore.get(this);
                if (!stored)
                    ieFallbackStore.set(this, stored = new Map());
                stored.set(member, v);
            } }, member).set;
            ieDispatchers.add(get);
            Object.defineProperty(proto, member, { configurable: true, enumerable: true, get, set });
        };
        /* Cached per layout text: the set-up of a document asks for thousands of members */
        const ieMemberInfos = new Map();
        const ieMemberInfo = text => {
            let entry = ieMemberInfos.get(text);
            if (!entry) {
                const [ifaces, kinds] = nativeSplit.call(text, ":");
                entry = [nativeSplit.call(ifaces, ","), kinds];
                ieMemberInfos.set(text, entry);
            }
            return entry;
        };
        const ieCompatMembers = mode => {
            const table = ieLayoutSource[mode] || {};
            ieFallbackCommon = null;
            ieFallbackByName.clear();
            for (const name of Object.keys(table)) {
                const ctor = ownClass(name), info = table[name] && table[name][2];
                if (typeof ctor !== "function" || !ctor.prototype || !info || name === "Window")
                    continue;
                const proto = ctor.prototype;
                for (const member of table[name][1]) {
                    if (Object.prototype.hasOwnProperty.call(proto, member) || !Object.prototype.hasOwnProperty.call(info, member))
                        continue;
                    const [ifaceList, kinds] = ieMemberInfo(info[member]);
                    const key = ifaceList.map(i => i + "." + member).find(k => Object.prototype.hasOwnProperty.call(compat, k));
                    if (!key) {
                        ieFallbackMember(proto, name, member, ifaceList, kinds);
                        continue;
                    }
                    const f = compat[key];
                    if (kinds === "f") {
                        const method = ({ [member](...args) {
                            const r = ieCompatCall(this, member, proto, () => f.call(this, 0, args));
                            if (!("fallback" in r))
                                return r.value;
                            if (!r.fallback || typeof r.fallback.value !== "function")
                                throw new g.TypeError("Invalid calling object");
                            return functionApply.call(r.fallback.value, this, args);
                        } })[member];
                        ieDispatchers.add(method);
                        Object.defineProperty(proto, member, { configurable: true, enumerable: true, writable: true, value: method });
                        continue;
                    }
                    const get = Object.getOwnPropertyDescriptor({ get [member]() {
                        const r = ieCompatCall(this, member, proto, () => f.call(this, 1, []));
                        if (!("fallback" in r))
                            return kinds.includes("s") && (r.value === null || r.value === undefined) ? "" : r.value;
                        return r.fallback ? (r.fallback.get ? r.fallback.get.call(this) : r.fallback.value) : undefined;
                    } }, member).get;
                    const set = kinds.includes("p") ? Object.getOwnPropertyDescriptor({ set [member](v) {
                        const r = ieCompatCall(this, member, proto, () => f.call(this, 2, [v]));
                        if ("fallback" in r && r.fallback && r.fallback.set)
                            r.fallback.set.call(this, v);
                    } }, member).set : Object.getOwnPropertyDescriptor({ set [member](v) {
                        Object.defineProperty(this, member, { configurable: true, enumerable: true, writable: true, value: v });
                    } }, member).set;
                    ieDispatchers.add(get);
                    Object.defineProperty(proto, member, { configurable: true, enumerable: true, get, set });
                }
            }
        };
        const IE_LIFT_SKIP = new Set(["Node", "Element", "HTMLElement", "Document", "HTMLDocument", "XMLDocument"]);
        const ieLiftBusy = new WeakMap();
        const ieLiftDispatch = (childProto, cd, od) => {
            const token = {};
            const run = (self, fn) => {
                const own = self !== null && (typeof self === "object" || typeof self === "function");
                const busy = own ? ieLiftBusy.get(self) || new Set() : null;
                if (!(self === childProto || Object.prototype.isPrototypeOf.call(childProto, self)) || (busy && busy.has(token)))
                    return fn(od);
                if (!busy)
                    return fn(cd);
                busy.add(token);
                ieLiftBusy.set(self, busy);
                try { return fn(cd); }
                finally { busy.delete(token); }
            };
            if ((cd.get || cd.set) && (od.get || od.set)) {
                const get = cd.get || od.get ? function () { return run(this, d => d.get ? d.get.call(this) : undefined); } : undefined;
                const set = cd.set || od.set ? function (v) { run(this, d => { if (d.set) d.set.call(this, v); }); } : undefined;
                return { configurable: true, enumerable: od.enumerable, get, set };
            }
            if (typeof cd.value === "function" && typeof od.value === "function") {
                const name = od.value.name;
                const value = ({ [name](...args) { return run(this, d => functionApply.call(d.value, this, args)); } })[name];
                if (Object.prototype.hasOwnProperty.call(od.value, "toString"))
                    Object.defineProperty(value, "toString", Object.getOwnPropertyDescriptor(od.value, "toString"));
                return { configurable: true, enumerable: od.enumerable, writable: od.writable !== false, value };
            }
            return null;
        };
        const ieLiftExtras = mode => {
            const table = ieLayoutSource[mode] || {};
            for (const name of Object.keys(table)) {
                const ctor = ownClass(name);
                if (IE_LIFT_SKIP.has(name) || typeof ctor !== "function" || !ctor.prototype)
                    continue;
                const proto = ctor.prototype, allowed = table[name][1].concat("constructor", IE_GAPS[name] || []);
                for (const member of Object.getOwnPropertyNames(proto)) {
                    const cd = Object.getOwnPropertyDescriptor(proto, member);
                    if (allowed.includes(member) || !cd.configurable)
                        continue;
                    let owner = Object.getPrototypeOf(proto);
                    while (owner && !Object.prototype.hasOwnProperty.call(owner, member))
                        owner = Object.getPrototypeOf(owner);
                    if (!owner || owner === Object.prototype)
                        continue;
                    const od = Object.getOwnPropertyDescriptor(owner, member);
                    const lifted = od.configurable && !ieDispatchers.has(od.get || od.value) && ieLiftDispatch(proto, cd, od);
                    if (!lifted)
                        continue;
                    Object.defineProperty(owner, member, lifted);
                    delete proto[member];
                }
            }
        };
        /* Members of leaf prototypes outside the lists of IE, each with the modes it is outside in */
        const IE_LEAF_EXTRAS = [
            ["Attr", ["isDefaultNamespace", "lookupNamespaceURI", "lookupPrefix", "namespaceURI", "toJSON", "toString"]],
            ["CharacterData", ["after", "before", "remove", "replaceWith", "toJSON"]],
            ["Comment", ["toJSON", "toString"]],
            ["Text", ["toString"]],
            ["DocumentType", ["toJSON", "toString"]],
            ["Event", ["NONE"]],
            ["HTMLAnchorElement", ["download"]],
            ["HTMLButtonElement", ["disabled"]],
            ["HTMLFrameElement", [["onreadystatechange", 11, 11]]],
            ["HTMLIFrameElement", ["allow", "allowFullscreen", "loading", "referrerPolicy", "srcdoc", ["onreadystatechange", 11, 11]]],
            ["HTMLImageElement", ["sizes", "srcset"]],
            ["HTMLInputElement", ["disabled", ["autofocus", 9, 9], ["placeholder", 9, 9]]],
            ["HTMLLinkElement", ["disabled"]],
            ["HTMLMetaElement", ["media"]],
            ["HTMLScriptElement", ["nomodule", "referrerPolicy", ["async", 9, 9]]],
            ["HTMLSelectElement", ["disabled"]],
            ["HTMLStyleElement", ["disabled", "innerHTML", "innerText"]],
            ["HTMLTextAreaElement", ["disabled", ["placeholder", 9, 9]]],
            ["XMLDocument", ["toString"]]
        ];
        const IE_SHARED_NODE_METHODS = new Set(["before", "after", "replaceWith", "remove"]);
        const ieNamespaceMethods = () => {
            /* The namespace methods of a node (DOM Level 3 Core, Node) */
            const proto = g.Node && g.Node.prototype;
            if (!proto || typeof engineClass("Node") !== "function")
                return;
            const subject = node => node.nodeType === 2 ? node.ownerElement : node.nodeType === 9 ? node.documentElement : node.nodeType === 1 ? node : null;
            const declared = (el, prefix) => {
                for (let e = el; e && e.nodeType === 1; e = e.parentNode) {
                    const attrs = e.attributes;
                    for (let i = 0; attrs && i < attrs.length; i++) {
                        const a = attrs[i];
                        if (String(a.name) === (prefix ? "xmlns:" + prefix : "xmlns"))
                            return a.value ? String(a.value) : null;
                    }
                }
                return null;
            };
            const methods = {
                lookupNamespaceURI(prefix) {
                    const el = subject(this);
                    return el ? declared(el, prefix == null ? "" : String(prefix)) : null;
                },
                lookupPrefix(namespaceURI) {
                    const el = subject(this);
                    if (!el || namespaceURI == null || namespaceURI === "")
                        return null;
                    for (let e = el; e && e.nodeType === 1; e = e.parentNode) {
                        const attrs = e.attributes;
                        for (let i = 0; attrs && i < attrs.length; i++) {
                            const a = attrs[i], name = String(a.name);
                            if (name.startsWith("xmlns:") && name.length > 6 && a.value === namespaceURI)
                                return name.slice(6);
                        }
                    }
                    return null;
                },
                isDefaultNamespace(namespaceURI) {
                    const el = subject(this);
                    return !!el && declared(el, "") === (namespaceURI == null ? null : String(namespaceURI));
                }
            };
            for (const name of Object.keys(methods))
                Object.defineProperty(proto, name, { configurable: true, writable: true, enumerable: true, value: methods[name] });
            const uri = Object.getOwnPropertyDescriptor(proto, "namespaceURI");
            if (uri && uri.get && !uri.get.__lntAttrNull) {
                const get = function () { return this.nodeType === 2 ? null : uri.get.call(this); };
                Object.defineProperty(get, "__lntAttrNull", { value: true });
                ieDispatchers.add(get);
                Object.defineProperty(proto, "namespaceURI", { configurable: true, enumerable: uri.enumerable, get });
            }
        };
        const ieLeafExtras = mode => {
            /* CharacterData keeps its node methods in the hidden layer of Node: the mutation methods of linkedom call them */
            const nodeProto = g.Node && g.Node.prototype;
            let shared = nodeProto && ieHiddenLayers.get(nodeProto);
            for (const [name, extras] of IE_LEAF_EXTRAS) {
                const proto = typeof engineClass(name) === "function" ? engineClass(name).prototype : null;
                if (!proto || typeof proto !== "object")
                    continue;
                for (const extra of extras) {
                    const ranged = typeof extra !== "string", member = ranged ? extra[0] : extra;
                    const desc = ranged && (mode < extra[1] || mode > extra[2]) ? null : Object.getOwnPropertyDescriptor(proto, member);
                    if (!desc || !desc.configurable)
                        continue;
                    if (name === "CharacterData" && IE_SHARED_NODE_METHODS.has(member) && nodeProto) {
                        if (!shared) {
                            shared = {};
                            Object.setPrototypeOf(shared, Object.getPrototypeOf(nodeProto));
                            Object.setPrototypeOf(nodeProto, shared);
                            ieHiddenLayers.set(nodeProto, shared);
                            ieHiddenHolders.add(shared);
                        }
                        if (!Object.prototype.hasOwnProperty.call(shared, member))
                            Object.defineProperty(shared, member, desc);
                    }
                    if (member === "toString" && typeof desc.value === "function" && !ieMarkupOverrides.some(([p]) => p === proto))
                        ieMarkupOverrides.push([proto, desc.value]);
                    delete proto[member];
                }
            }
            if (mode >= 11) {
                /* Elements have no onreadystatechange outside the lists of IE from mode 11 on (documentmode frame_props) */
                for (let p = Object.getPrototypeOf(document.createElement("div")); p && p !== Object.prototype; p = Object.getPrototypeOf(p)) {
                    const desc = Object.getOwnPropertyDescriptor(p, "onreadystatechange");
                    if (desc && desc.configurable && !ieInterfaceProtos.has(p))
                        delete p.onreadystatechange;
                }
            }
        };
        const ieMissingMembers = (mode = 11) => {
            /* DOM Level 3 Core (Element, DocumentType) and HTML (Document.getSelection) */
            const own = (o, k) => Object.prototype.hasOwnProperty.call(o, k);
            const element = g.Element && g.Element.prototype, documentProto = g.Document && g.Document.prototype, doctype = g.DocumentType && g.DocumentType.prototype;
            if (element && !own(element, "getAttributeNodeNS"))
                Object.defineProperty(element, "getAttributeNodeNS", { configurable: true, writable: true, enumerable: true, value: function getAttributeNodeNS(namespaceURI, localName) {
                    const attrs = this.attributes;
                    for (let i = 0; attrs && i < attrs.length; i++) {
                        const a = attrs[i];
                        if ((a.namespaceURI ?? null) === (namespaceURI ?? null) && a.localName === localName)
                            return a;
                    }
                    return null;
                } });
            if (documentProto && !own(documentProto, "getSelection"))
                Object.defineProperty(documentProto, "getSelection", { configurable: true, writable: true, enumerable: true, value: function getSelection() {
                    return typeof g.getSelection === "function" ? g.getSelection() : null;
                } });
            if (doctype && !own(doctype, "internalSubset"))
                Object.defineProperty(doctype, "internalSubset", { configurable: true, enumerable: true, get() { return null; } });
            /* Answers measured on Windows 11 on 2026-12-13; a member that was not measured answers "" */
            const nullGet = { configurable: true, enumerable: true, get() { return null; } };
            const text = get => ({ configurable: true, enumerable: true, get });
            const method = value => ({ configurable: true, writable: true, enumerable: true, value });
            const lastPart = s => { const path = String(s || ""); return path.slice(path.lastIndexOf("/") + 1); };
            const longProtocol = s => /^http:/i.test(s) ? "HyperText Transfer Protocol" : /^https:/i.test(s) ? "HyperText Transfer Protocol with Privacy" : /^file:/i.test(s) ? "File Protocol" : "";
            const define = (ctor, members) => {
                const proto = typeof ctor === "function" ? ctor.prototype : null;
                if (!proto)
                    return;
                for (const name of Object.keys(members))
                    if (!own(proto, name))
                        Object.defineProperty(proto, name, members[name]);
            };
            if (doctype)
                for (const name of ["entities", "notations"])
                    if (!own(doctype, name))
                        Object.defineProperty(doctype, name, nullGet);
            if (documentProto && !own(documentProto, "Script"))
                Object.defineProperty(documentProto, "Script", text(() => g));
            define(g.HTMLAnchorElement, {
                mimeType: text(() => ""),
                nameProp: text(function () { return this.href ? lastPart(this.href) : ""; }),
                protocolLong: text(function () { return longProtocol(this.href || ""); })
            });
            define(g.HTMLImageElement, {
                mimeType: text(() => ""),
                fileCreatedDate: text(() => ""),
                fileModifiedDate: text(() => ""),
                fileUpdatedDate: text(() => ""),
                href: text(function () { return this.src; }),
                nameProp: text(function () { return this.getAttribute("src") ? lastPart(this.src) : ""; }),
                protocol: text(function () { const src = String(this.src || ""); return /^data:/i.test(src) ? "Unknown Protocol" : longProtocol(src); })
            });
            define(g.HTMLEmbedElement, {
                palette: text(function () { return this.getAttribute("palette") || ""; }),
                pluginspage: text(function () { return this.getAttribute("pluginspage") || ""; })
            });
            define(g.HTMLObjectElement, {
                BaseHref: text(function () { return String((this.ownerDocument || g.document).URL || ""); }),
                form: text(function () { for (let e = this.parentNode; e && e.nodeType === 1; e = e.parentNode) if (String(e.tagName).toUpperCase() === "FORM") return e; return null; }),
                recordset: nullGet,
                // namedRecordset without an argument throws 0x8000ffff, with one it answers null (measured as above)
                namedRecordset: method(function (name) {
                    if (arguments.length === 0)
                        reflectFail(0x8000ffff);
                    return null;
                })
            });
            define(g.HTMLUnknownElement, {
                recordset: nullGet,
                namedRecordset: method(function (name) {
                    if (arguments.length === 0)
                        reflectFail(0x8000ffff);
                    return null;
                })
            });
            /* clearAttributes keeps the id alone; the adjacent text stops at the first child element (measured on Windows 11) */
            const adjacent = (el, where) => {
                const forward = where === "afterBegin" || where === "afterEnd";
                let node = where === "beforeBegin" ? el.previousSibling : where === "afterEnd" ? el.nextSibling
                    : where === "afterBegin" ? el.firstChild : where === "beforeEnd" ? el.lastChild : null;
                const nodes = [];
                for (; node && node.nodeType === 3; node = forward ? node.nextSibling : node.previousSibling)
                    nodes.push(node);
                if (!forward)
                    nodes.reverse();
                return nodes;
            };
            define(g.HTMLElement, {
                clearAttributes: method(function () {
                    const names = [];
                    for (let i = 0; this.attributes && i < this.attributes.length; i++)
                        names.push(String(this.attributes[i].name));
                    for (const name of names)
                        if (name.toLowerCase() !== "id")
                            this.removeAttribute(name);
                }),
                getAdjacentText: method(function (where) {
                    return adjacent(this, String(where)).map(n => n.data).join("");
                }),
                replaceAdjacentText: method(function (where, newText) {
                    const position = String(where), nodes = adjacent(this, position), old = nodes.map(n => n.data).join("");
                    const parent = position === "beforeBegin" || position === "afterEnd" ? this.parentNode : this;
                    if (parent) {
                        for (const n of nodes)
                            parent.removeChild(n);
                        const text = newText == null ? "" : String(newText);
                        if (text)
                            parent.insertBefore(this.ownerDocument.createTextNode(text),
                                position === "beforeBegin" ? this : position === "afterEnd" ? this.nextSibling : position === "afterBegin" ? this.firstChild : null);
                    }
                    return old;
                })
            });
            // form.tags(tag) answers the descendants of the tag (measured as above)
            define(g.HTMLFormElement, { tags: method(function (tag) { return this.getElementsByTagName(tag); }) });
            /* select takes the whole value, as the documentation of IE9 and later says */
            const createTextRange = function () {
                const range = textRanges.create(this.ownerDocument, this), control = this;
                const text = /^(input|textarea)$/i.test(String(control.localName)) ? () => String(control.value ?? "") : () => String(control.textContent ?? "");
                Object.defineProperty(range, "text", { configurable: true, get: text });
                return range;
            };
            const select = function () {
                this.focus();
                if (selectable(this))
                    this.setSelectionRange(0, String(this.value ?? "").length);
            };
            define(g.HTMLButtonElement, { createTextRange: method(createTextRange) });
            define(g.HTMLInputElement, { createTextRange: method(createTextRange), select: method(select) });
            define(g.HTMLTextAreaElement, { createTextRange: method(createTextRange), select: method(select) });
            /* -1 is the last row and the last place; an index out of range throws 0x80070057 (measured on Windows 11) */
            const moveRow = function (sourceIndex, targetIndex) {
                const rows = this.rows, length = rows.length, list = [];
                for (let i = 0; i < length; i++)
                    list.push(rows[i]);
                let from = Number(sourceIndex), to = Number(targetIndex);
                if (from === -1)
                    from = length - 1;
                if (to === -1)
                    to = length - 1;
                if (!(from >= 0 && from < length && to >= 0 && to < length))
                    reflectFail(0x80070057);
                const row = list[from], after = list.filter((r, i) => i !== from)[to];
                (after ? after.parentNode : row.parentNode).insertBefore(row, after || null);
                return row;
            };
            define(g.HTMLTableElement, { moveRow: method(moveRow) });
            /* FIXME: no table is bound to a data source here, so there is no page of records to show */
            define(g.HTMLTableElement, { firstPage: method(function firstPage() {}), lastPage: method(function lastPage() {}),
                                         nextPage: method(function nextPage() {}), previousPage: method(function previousPage() {}),
                                         refresh: method(function refresh() {}) });
            /* DOM Level 3 Core: the node leaves its tree and its document, with all that is in it. TODO: createProcessingInstruction, no such node exists here */
            if (documentProto && !own(documentProto, "adoptNode"))
                Object.defineProperty(documentProto, "adoptNode", method(function adoptNode(source) {
                    if (source === null || typeof source !== "object" || typeof source.nodeType !== "number")
                        reflectFail(0x80070057);
                    if (source.nodeType === 9)
                        throw newDomException(9);
                    if (source.nodeType === 2) {
                        if (source.ownerElement)
                            source.ownerElement.removeAttributeNode(source);
                    } else if (source.parentNode) {
                        source.parentNode.removeChild(source);
                    }
                    const adopt = node => {
                        node.ownerDocument = this;
                        for (let child = node.firstChild; child; child = child.nextSibling)
                            adopt(child);
                    };
                    if (source.ownerDocument !== this)
                        adopt(source);
                    return source;
                }));
            define(g.HTMLTableSectionElement, { moveRow: method(moveRow) });
            /* "outside" is the documented default */
            define(g.HTMLElement, {
                applyElement: method(function (element, where) {
                    const position = where == null ? "outside" : String(where);
                    if (position === "outside") {
                        if (this.parentNode)
                            this.parentNode.insertBefore(element, this);
                        element.appendChild(this);
                    } else if (position === "inside") {
                        while (this.firstChild)
                            element.appendChild(this.firstChild);
                        this.appendChild(element);
                    }
                    return element;
                })
            });
            /* The texts measured on Windows 11 on 2026-12-13; a button and an object are not validated */
            if (mode >= 10) {
                const validationMessage = function () {
                    /* The validity flags of lntweb only tell "required and empty" from the rest, so the constraints are read here */
                    if (!this.willValidate)
                        return "";
                    const el = this, tag = String(el.localName).toLowerCase();
                    const type = tag === "input" ? String(el.getAttribute("type") || "text").toLowerCase() : "";
                    const value = el.value == null ? "" : String(el.value), required = el.hasAttribute("required");
                    if (required && (type === "checkbox" || type === "radio" ? !el.checked : tag === "select" ? (!el.value && el.selectedIndex < 0) : value === ""))
                        return tag === "select" ? "You must choose an item from the list" : type === "checkbox" ? "You must select this checkbox"
                            : type === "radio" ? "You must choose an option" : "This is a required field";
                    if (!value)
                        return "";
                    if (type === "email" && !/^[^@\s]+@[^@\s]+\.[^@\s]+$/.test(value))
                        return "You must enter a valid email address";
                    if (type === "url" && !/^[a-z][a-z0-9+.-]*:\/\/\S+$/i.test(value))
                        return "You must enter a valid URL";
                    if (type === "number") {
                        const n = Number(value);
                        if (value.trim() === "" || !isFinite(n))
                            return "";
                        const min = el.getAttribute("min"), max = el.getAttribute("max");
                        if (min !== null && min !== "" && n < Number(min))
                            return "Please enter a value greater than " + min;
                        if (max !== null && max !== "" && n > Number(max))
                            return "Please enter a value less than " + max;
                        const step = el.getAttribute("step"), stepValue = step === null || step === "" ? 1 : /^any$/i.test(step) ? 0 : Number(step);
                        const scaled = (n - (min !== null && min !== "" && isFinite(Number(min)) ? Number(min) : 0)) / stepValue;
                        if (stepValue > 0 && isFinite(stepValue) && Math.abs(scaled - Math.round(scaled)) > 1e-6)
                            return "You must enter a valid value";
                        return "";
                    }
                    const pattern = el.getAttribute("pattern");
                    if (pattern) {
                        let matches = true;
                        try { matches = new RegExp("^(?:" + pattern + ")$").test(value); } catch (e) {}
                        if (!matches)
                            return "You must use this format: " + (el.getAttribute("title") || "");
                    }
                    return "";
                };
                for (const ctor of [g.HTMLButtonElement, g.HTMLInputElement, g.HTMLSelectElement, g.HTMLTextAreaElement, g.HTMLObjectElement])
                    define(ctor, { validationMessage: text(validationMessage) });
                for (const ctor of [g.HTMLButtonElement, g.HTMLObjectElement])
                    if (typeof ctor === "function" && ctor.prototype)
                        Object.defineProperty(ctor.prototype, "willValidate", text(() => false));
            }
            /* createControlRange as measured on Windows 11 on 2026-12-13: null for an element outside the document */
            if (mode >= 9 && g.HTMLElement && g.HTMLElement.prototype && !own(g.HTMLElement.prototype, "createControlRange") &&
                typeof engineClass("ControlRangeCollection") === "function" && engineClass("ControlRangeCollection").prototype && typeof engineClass("ControlRangeCollection").prototype === "object") {
                const proto = g.ControlRangeCollection.prototype, lists = new WeakMap();
                const order = ["length", "add", "addElement", "execCommand", "item", "queryCommandEnabled", "queryCommandIndeterm", "queryCommandState",
                               "queryCommandSupported", "queryCommandText", "queryCommandValue", "remove", "scrollIntoView", "select"];
                // the members are defined in the order IE lists them, so for-in reads them in it
                for (const name of order)
                    if (own(proto, name) && Object.getOwnPropertyDescriptor(proto, name).configurable)
                        delete proto[name];
                const known = command => COMMANDS.has(String(command).toLowerCase());
                const supported = command => { if (!known(command)) reflectFail(0x800a0100); };
                const members = {
                    get length() { return (lists.get(this) || []).length; },
                    add(item) { (lists.get(this) || []).push(item); },
                    addElement(item) { (lists.get(this) || []).push(item); },
                    execCommand() { return false; },
                    item(index) {
                        const list = lists.get(this) || [], i = Math.trunc(Number(index));
                        if (!(i >= 0 && i < list.length))
                            reflectFail(0x80020003);
                        return list[i];
                    },
                    queryCommandEnabled(command) { supported(command); return false; },
                    queryCommandIndeterm(command) { supported(command); return false; },
                    queryCommandState(command) { supported(command); return false; },
                    queryCommandSupported(command) { return known(command); },
                    queryCommandText(command) { if (arguments.length < 1) reflectFail(0x8000ffff); supported(command); return ""; },
                    queryCommandValue(command) { supported(command); return false; },
                    remove(item) {
                        const list = lists.get(this) || [], i = list.indexOf(item);
                        if (i >= 0)
                            list.splice(i, 1);
                    },
                    scrollIntoView() {},
                    /* FIXME: lntweb cannot select the text of the controls; Windows 11 also throws 0x4005 in a page that is not shown */
                    select() { reflectFail(0x4005); }
                };
                for (const name of order)
                    Object.defineProperty(proto, name, Object.assign({ configurable: true, enumerable: true }, Object.getOwnPropertyDescriptor(members, name)));
                Object.defineProperty(proto, "constructor", { configurable: true, writable: true, enumerable: false, value: g.ControlRangeCollection });
                Object.defineProperty(g.HTMLElement.prototype, "createControlRange", method(function createControlRange() {
                    if (!this.isConnected)
                        return null;
                    const range = Object.create(proto);
                    lists.set(range, []);
                    return range;
                }));
            }
            /* FIXME: the operations of SubtleCrypto are not implemented and answer E_NOTIMPL */
            if (mode >= 11 && g.Crypto && g.Crypto.prototype && g.SubtleCrypto && g.SubtleCrypto.prototype && g.msCrypto) {
                const cryptoProto = g.Crypto.prototype, subtleProto = g.SubtleCrypto.prototype;
                if (typeof g.msCrypto.getRandomValues === "function" && !own(cryptoProto, "getRandomValues"))
                    Object.defineProperty(cryptoProto, "getRandomValues", method(g.msCrypto.getRandomValues));
                if (!own(cryptoProto, "subtle"))
                    Object.defineProperty(cryptoProto, "subtle", text(() => g.msCrypto && g.msCrypto.subtle));
                for (const name of ["decrypt", "deriveKey", "digest", "encrypt", "exportKey", "generateKey", "importKey", "sign", "unwrapKey", "verify", "wrapKey"])
                    if (!own(subtleProto, name))
                        Object.defineProperty(subtleProto, name, method(function () { reflectFail(0x80004001); }));
            }
            /* The native text comes from an object between the function and Function.prototype (documentmode constructors) */
            if (mode >= 9) {
                const create = g.XMLHttpRequest && g.XMLHttpRequest.create, d = create && Object.getOwnPropertyDescriptor(create, "toString");
                if (d && typeof d.value === "function")
                    try {
                        delete create.toString;
                        Object.setPrototypeOf(create, Object.assign(Object.create(Function.prototype), { toString: d.value }));
                    } catch (e) {}
            }
            /* Typed arrays lead to Function.prototype and Object.prototype from mode 10 on (documentmode typed arrays) */
            if (mode >= 10 && g.Int8Array) {
                const shared = Object.getPrototypeOf(g.Int8Array);
                const sharedProto = g.Int8Array.prototype && Object.getPrototypeOf(g.Int8Array.prototype);
                if (shared && shared !== Function.prototype && sharedProto && Object.getPrototypeOf(sharedProto) === Object.prototype)
                    for (const name of ["Int8Array", "Uint8Array", "Uint8ClampedArray", "Int16Array", "Uint16Array", "Int32Array", "Uint32Array", "Float32Array", "Float64Array"]) {
                        const ctor = g[name], proto = ctor && ctor.prototype;
                        if (!proto || Object.getPrototypeOf(ctor) !== shared || Object.getPrototypeOf(proto) !== sharedProto)
                            continue;
                        for (const member of ["buffer", "byteLength", "byteOffset", "length"]) {
                            const d = Object.getOwnPropertyDescriptor(sharedProto, member);
                            if (d && d.get)
                                Object.defineProperty(proto, member, { configurable: true, enumerable: true, get() { return d.get.call(this); } });
                        }
                        const tag = Object.getOwnPropertyDescriptor(sharedProto, Symbol.toStringTag);
                        if (tag && tag.get)
                            Object.defineProperty(proto, Symbol.toStringTag, { configurable: true, get() { return tag.get.call(this); } });
                        for (const member of ["set", "subarray"])
                            if (typeof sharedProto[member] === "function")
                                Object.defineProperty(proto, member, { configurable: true, writable: true, enumerable: true, value: sharedProto[member] });
                        Object.setPrototypeOf(proto, Object.prototype);
                        Object.setPrototypeOf(ctor, Function.prototype);
                        for (const key of ["name", "fromBase64", "fromHex"])
                            if (Object.getOwnPropertyDescriptor(ctor, key)?.configurable)
                                delete ctor[key];
                        for (const key of ["setFromBase64", "setFromHex", "toBase64", "toHex"])
                            if (Object.getOwnPropertyDescriptor(proto, key)?.configurable)
                                delete proto[key];
                    }
            }
        };
        const ieLinkConstructors = mode => {
            for (const name of Object.keys(ieLayoutSource[mode] || {})) {
                const ctor = ownClass(name);
                const proto = typeof ctor === "function" ? ctor.prototype : null;
                if (!proto || typeof proto !== "object" || proto.constructor === ctor)
                    continue;
                const desc = Object.getOwnPropertyDescriptor(proto, "constructor");
                if (desc && !desc.configurable)
                    continue;
                Object.defineProperty(proto, "constructor", { configurable: true, writable: true, enumerable: false, value: ctor });
            }
        };
        /* The members of document.implementation belong to the prototype, which has a name of its own (es5 prototypes) */
        const liftImplementation = implementation => {
            const proto = implementation && Object.getPrototypeOf(implementation);
            if (!proto || proto === Object.prototype)
                return;
            for (const name of Object.getOwnPropertyNames(implementation)) {
                Object.defineProperty(proto, name, Object.getOwnPropertyDescriptor(implementation, name));
                delete implementation[name];
            }
            Object.defineProperty(proto, Symbol.toStringTag, { configurable: true, get() {
                return this === proto ? "DOMImplementationPrototype" : "DOMImplementation";
            } });
        };
        const ieAdoptHosts = () => {
            const adopt = (o, name, base) => {
                const ctor = ownClass(name);
                if (o && typeof o === "object" && typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object"
                    && Object.getPrototypeOf(o) === base && ctor.prototype !== o)
                    Object.setPrototypeOf(o, ctor.prototype);
            };
            adopt(g.document && g.document.implementation, "DOMImplementation", Object.prototype);
            liftImplementation(g.document && g.document.implementation);
            adopt(g.navigator && g.navigator.plugins, "PluginArray", Array.prototype);
            adopt(g.navigator && g.navigator.mimeTypes, "MimeTypeArray", Array.prototype);
            adopt(g.crypto && g.crypto.subtle, "SubtleCrypto", Object.prototype);
            adopt(g.crypto, "Crypto", Object.prototype);
            adopt(g.msCrypto && g.msCrypto.subtle, "SubtleCrypto", Object.prototype);
            adopt(g.msCrypto, "Crypto", Object.prototype);
        };
        const ieCopyAll = mode => {
            ieCopyMissing(g.Element && g.Element.prototype, IE_ELEMENT_MEMBERS, mode, [document.createElement("div")]);
            /* the getters move up from the class below it, where a page that deletes them would still find them */
            for (const name of ["clientWidth", "clientHeight", "scrollWidth", "scrollHeight", "scrollLeft", "scrollTop"]) {
                const top = g.Element.prototype;
                for (let p = Object.getPrototypeOf(top); p; p = Object.getPrototypeOf(p)) {
                    const below = Object.getOwnPropertyDescriptor(p, name), own = Object.getOwnPropertyDescriptor(top, name);
                    if (!below)
                        continue;
                    delete p[name];
                    Object.defineProperty(top, name, { configurable: true, enumerable: !own || own.enumerable, get: below.get, set: below.set });
                    break;
                }
            }
            ieCopyMissing(g.HTMLElement && g.HTMLElement.prototype, IE_HTMLELEMENT_MEMBERS, mode, [document.createElement("div")]);
            ieCopyMissing(g.Document && g.Document.prototype, IE_DOCUMENT_MEMBERS, mode, [document]);
            const layout = IE_LAYOUT[mode] || {};
            const tagsOf = {};
            for (const tag of Object.keys(IE_TAG_IFACES))
                (tagsOf["HTML" + IE_TAG_IFACES[tag] + "Element"] = tagsOf["HTML" + IE_TAG_IFACES[tag] + "Element"] || []).push(tag);
            for (const name of Object.keys(layout)) {
                const ctor = ownClass(name);
                if (typeof ctor !== "function" || !ctor.prototype)
                    continue;
                const samples = (tagsOf[name] || []).map(tag => document.createElement(tag));
                if (name === "Text" || name === "CharacterData")
                    samples.push(document.createTextNode(""));
                if (name === "Comment" || name === "CharacterData")
                    samples.push(document.createComment(""));
                if (name === "Attr")
                    samples.push(document.createAttribute("x"));
                if (name === "DocumentFragment")
                    samples.push(document.createDocumentFragment());
                ieCopyMissing(ctor.prototype, layout[name], mode, samples);
            }
        };
        const ieFlatExtras = new WeakMap(), ieFlatMarkup = new WeakMap(), ieMarkupOverrides = [];
        const ieFlatInstance = el => {
            const extras = el && typeof el === "object" ? ieFlatExtras.get(Object.getPrototypeOf(el)) : null;
            if (extras)
                for (const [k, d] of extras)
                    if (!Object.prototype.hasOwnProperty.call(el, k))
                        Object.defineProperty(el, k, d);
            return el;
        };
        const ieFlattenElements = mode => {
            const own = (o, k) => Object.prototype.hasOwnProperty.call(o, k);
            for (const entry of WINDOW_INTERFACES) {
                const name = typeof entry === "string" ? entry : entry[0];
                if (!/^HTML\w+Element$/.test(name) || name === "HTMLElement" || !own(g, name) || typeof engineClass(name) !== "function")
                    continue;
                const layoutEntry = ieLayoutSource[mode] && ieLayoutSource[mode][name], parentName = layoutEntry && layoutEntry[0] || "HTMLElement";
                const target = g[name].prototype, parent = typeof g[parentName] === "function" ? g[parentName].prototype : null;
                if (!target || !parent || target === parent || Object.getPrototypeOf(target) === parent)
                    continue;
                if (!Object.prototype.isPrototypeOf.call(parent, target)) {
                    if (Object.getPrototypeOf(parent) === Object.getPrototypeOf(target) && !Object.prototype.isPrototypeOf.call(target, parent))
                        Object.setPrototypeOf(target, parent);
                    continue;
                }
                const between = [];
                for (let p = Object.getPrototypeOf(target); p && p !== parent; p = Object.getPrototypeOf(p))
                    between.push(p);
                if (between.some(p => ieInterfaceProtos.has(p) || ieHiddenHolders.has(p)))
                    continue;
                const allowed = ieMembers(name, mode), extras = new Map();
                for (const p of between)
                    for (const k of Reflect.ownKeys(p))
                        if (k !== "constructor" && k !== Symbol.toStringTag && !own(target, k) && !extras.has(k)) {
                            if (k === "toString" && typeof p[k] === "function") {
                                ieFlatMarkup.set(target, p[k]);
                                ieMarkupOverrides.push([target, p[k]]);
                            }
                            else if (typeof k === "string" && allowed.includes(k))
                                Object.defineProperty(target, k, Object.getOwnPropertyDescriptor(p, k));
                            else
                                extras.set(k, { ...Object.getOwnPropertyDescriptor(p, k), configurable: true });
                        }
                if (extras.size)
                    ieFlatExtras.set(target, extras);
                Object.setPrototypeOf(target, parent);
            }
        };
        const ieShapeInterfaces = mode => {
            for (const entry of WINDOW_INTERFACES) {
                const name = typeof entry === "string" ? entry : entry[0];
                const ctor = ownClass(name);
                if (typeof ctor !== "function" || name === "Image" || name === "Option")
                    continue;
                if (ctor.prototype && typeof ctor.prototype === "object")
                    ieInterfaceProtos.add(ctor.prototype);
                try {
                    if (!Object.prototype.hasOwnProperty.call(ctor, Symbol.toStringTag))
                        Object.defineProperty(ctor, Symbol.toStringTag, { configurable: true, value: name });
                    if (ctor.prototype && !Object.prototype.hasOwnProperty.call(ctor.prototype, Symbol.toStringTag))
                        Object.defineProperty(ctor.prototype, Symbol.toStringTag, { configurable: true, value: name });
                } catch (e) {}
            }
            if (!elementFixups.includes(ieRetag))
                elementFixups.push(ieRetag);
            ieElementToString();
            ieNodeMembers();
            ieHideExtras(g.Element && g.Element.prototype, ieMembers("Element", mode), mode);
            if (g.Element && ieHiddenLayers.has(g.Element.prototype))
                ieHideExtras(g.HTMLElement && g.HTMLElement.prototype, ieMembers("HTMLElement", mode), mode, ieHiddenLayers.get(g.Element.prototype));
            ieHideExtras(g.Document && g.Document.prototype, ieMembers("Document", mode), mode);
            ieFlattenElements(mode);
            ieCopyAll(mode);
            /* Owners are read before the shields go in: a walk that shields as it goes finds the member on each shield forever */
            if (mode === 9) {
                const owners = new Set();
                for (const sample of [document.createElement("div"), document.createElement("style")])
                    for (let p = sample; p && p !== Object.prototype; p = Object.getPrototypeOf(p))
                        if (Object.prototype.hasOwnProperty.call(p, "classList") || Object.prototype.hasOwnProperty.call(p, "spellcheck"))
                            owners.add(p);
                for (const p of owners)
                    shieldModeProps(p, { spellcheck: 10, classList: 10 });
            }
            for (const [child, parent] of [["SVGTextContentElement", "SVGElement"], ["SVGTextPositioningElement", "SVGTextContentElement"],
                                           ["SVGTSpanElement", "SVGTextPositioningElement"], ["SVGSVGElement", "SVGElement"], ["SVGCircleElement", "SVGElement"]]) {
                const c = engineClass(child)?.prototype, p = engineClass(parent)?.prototype;
                if (c && p && Object.getPrototypeOf(c) === Object.prototype && Object.getOwnPropertyNames(c).length === 1 && !Object.prototype.isPrototypeOf.call(c, p))
                    Object.setPrototypeOf(c, p);
            }
            // a data cell leads to the table cell, as a header cell does (documentmode prototypes, the mode 11)
            const dataCell = typeof engineClass("HTMLTableDataCellElement") === "function" ? engineClass("HTMLTableDataCellElement").prototype : null;
            const tableCell = typeof engineClass("HTMLTableCellElement") === "function" ? engineClass("HTMLTableCellElement").prototype : null;
            if (dataCell && tableCell && g.HTMLElement && Object.getPrototypeOf(dataCell) === g.HTMLElement.prototype
                && Object.getPrototypeOf(tableCell) === g.HTMLElement.prototype)
                Object.setPrototypeOf(dataCell, tableCell);
            let nsOwner = document;
            while (nsOwner && !Object.prototype.hasOwnProperty.call(nsOwner, "createElementNS"))
                nsOwner = Object.getPrototypeOf(nsOwner);
            const nsDesc = nsOwner && Object.getOwnPropertyDescriptor(nsOwner, "createElementNS");
            if (nsDesc && typeof nsDesc.value === "function" && nsDesc.configurable && !nsDesc.value.__lntIeRetag) {
                const createNS = nsDesc.value;
                const wrappedNS = ({ createElementNS(...args) {
                    const el = createNS.apply(this, args), uri = args[0] === null || args[0] === undefined || args[0] === "" ? null : String(args[0]);
                    if (args.length > 1 && uri !== "http://www.w3.org/1999/xhtml" && uri !== "http://www.w3.org/2000/svg")
                        foreignNames.set(el, { uri, name: String(args[1]) });
                    return ieRetag(el);
                } }).createElementNS;
                Object.defineProperty(wrappedNS, "__lntIeRetag", { value: true });
                Object.defineProperty(nsOwner, "createElementNS", { configurable: true, writable: true, enumerable: nsDesc.enumerable, value: wrappedNS });
            }
            if (!elementFixups.includes(ieFlatInstance))
                elementFixups.push(ieFlatInstance);
            if (!elementFixups.includes(hostMethodElement))
                elementFixups.push(hostMethodElement);
            for (const el of [...document.querySelectorAll("*")])
                ieFlatInstance(ieRetag(el));
        };
        const installDocumentMode = () => {
            const mode = documentMode(document);
            N.legacyScript(mode < 9);
            N.jscriptFunctions(true);
            N.plainProtoLiterals(mode < 11);
            g.__lntDomExceptionMode(mode);
            const hide = names => { for (const name of names) delete g[name]; };
            if (mode < 9 && !hiddenDoctypes.has(document)) {
                hiddenDoctypes.set(document, document.doctype);
                documentModes = null;
                try { Object.defineProperty(document, "doctype", { configurable: true, get: () => null }); } catch (e) {}
            }
            if (mode < 9)
                hide(["addEventListener", "removeEventListener", "dispatchEvent", "getComputedStyle", "DOMParser", "Document"]);
            hide(["WeakSet"]);
            if (mode < 8)
                hide(["JSON", "toStaticHTML"]);
            hide(["AggregateError", "AsyncDisposableStack", "Atomics", "BigInt", "BigInt64Array", "BigUint64Array", "DisposableStack",
                  "FinalizationRegistry", "Float16Array", "InternalError", "Iterator", "Promise", "Proxy", "Reflect", "SharedArrayBuffer",
                  "SuppressedError", "Symbol", "WeakRef"]);
            hide(["CSS", "EventTarget", "HTMLTemplateElement", "InputEvent", "IntersectionObserver", "ResizeObserver", "ShadowRoot",
                  "TextDecoder", "TextEncoder", "cancelIdleCallback", "customElements", "fetch", "queueMicrotask", "requestIdleCallback",
                  "scrollX", "scrollY"]);
            if (mode < 10)
                hide(["ArrayBuffer", "DataView", "Float32Array", "Float64Array", "FormData", "Int16Array", "Int32Array", "Int8Array",
                      "Uint16Array", "Uint32Array", "Uint8Array"]);
            if (mode < 11)
                hide(["Intl", "Uint8ClampedArray"]);
            if (mode < 10)
                hide(["URL"]);
            else
                defineProp(g, "URL", { configurable: true, writable: true, enumerable: false, value: urlObject });
            hide(["URLSearchParams"]);
            if (mode < 11) {
                delete Object.prototype.__proto__;
                delete Object.prototype.__defineGetter__;
                delete Object.prototype.__defineSetter__;
            }
            if (mode < 9) {
                shieldModeProps(Array.prototype, { forEach: 9, indexOf: 9, map: 9 });
                shieldModeProps(g.Array, { isArray: 9 });
                shieldModeProps(String.prototype, { trim: 9 });
                shieldModeProps(Date.prototype, { toISOString: 9 });
            }
            if (mode < 9) {
                const hiddenStatics = mode < 8 ? ["defineProperties", "defineProperty", "getOwnPropertyDescriptor", "getOwnPropertyNames", "getPrototypeOf"]
                                               : ["defineProperties", "getOwnPropertyNames", "getPrototypeOf"];
                const hasInstance = Function.prototype[hasInstanceKey];
                /* the objects of the page are host objects below document mode 9: not instances of Object */
                const objectInstance = function (o) { return legacyHostObject(o) ? false : hasInstance.call(this, o); };
                g.Object = new Proxy(g.Object, {
                    get: (t, k) => hiddenStatics.includes(k) ? undefined : k === hasInstanceKey ? objectInstance : t[k],
                    has: (t, k) => !hiddenStatics.includes(k) && k in t,
                });
            }
            const bridgeProp = (proto, name, key, isMethod) => {
                const f = compat[key];
                if (!proto || !f || name in proto)
                    return;
                if (isMethod)
                    Object.defineProperty(proto, name, { configurable: true, writable: true, value: function (...args) { return f.call(this, 0, args); } });
                else
                    Object.defineProperty(proto, name, { configurable: true, get() { return f.call(this, 1, []); }, set(v) { f.call(this, 2, [v]); } });
            };
            const htmlProto = window.HTMLElement && window.HTMLElement.prototype;
            const commentProto = Object.getPrototypeOf(document.createComment(""));
            const styleProto = Object.getPrototypeOf(document.createElement("style"));
            const fragProto = Object.getPrototypeOf(document.createDocumentFragment());
            const textProto = Object.getPrototypeOf(document.createTextNode(""));
            for (const name of ["removeNode", "replaceNode", "swapNode"]) {
                bridgeProp(htmlProto, name, "IHTMLDOMNode." + name, true);
                bridgeProp(fragProto, name, "IHTMLDOMNode." + name, true);
                bridgeProp(textProto, name, "IHTMLDOMNode." + name, true);
            }
            if (mode < 9) {
                shieldModeProps(textProto, { compareDocumentPosition: 9, isEqualNode: 9 });
                shieldModeProps(fragProto, { textContent: 9, prefix: 9, addEventListener: 9, removeEventListener: 9, dispatchEvent: 9,
                                             compareDocumentPosition: 9 });
                bridgeProp(fragProto, "createStyleSheet", "IHTMLDocument2.createStyleSheet", true);
                bridgeProp(fragProto, "fileSize", "IHTMLDocument2.fileSize", false);
                bridgeProp(fragProto, "selection", "IHTMLDocument2.selection", false);
                if (fragProto && !("doctype" in fragProto))
                    Object.defineProperty(fragProto, "doctype", { configurable: true, get() { return null; } });
                if (fragProto && !("onstorage" in fragProto))
                    handlerAccessors(fragProto, ["storage", "storagecommit"], null);
            }
            if (mode === 8 && commentProto) {
                /* IE8 gives a comment element the selectors of an element; a comment has no descendants */
                const probe = document.createElement("div");
                for (const name of ["querySelectorAll", "querySelector"]) {
                    const plain = probe[name];
                    Object.defineProperty(commentProto, name, { configurable: true, enumerable: true, writable: true, value: { [name](...args) {
                        const r = plain.apply(probe, args);
                        return r === undefined ? null : r;
                    } }[name] });
                    hostMethodProp(commentProto, name);
                }
            }
            bridgeProp(styleProto, "disabled", "IHTMLElement3.disabled", false);
            if (document.body)
                for (const proto of [typeof engineClass("HTMLBodyElement") === "function" ? engineClass("HTMLBodyElement").prototype : null, Object.getPrototypeOf(document.body)])
                    bridgeProp(proto, "createTextRange", "IHTMLBodyElement.createTextRange", true);
            bridgeProp(htmlProto, "currentStyle", "IHTMLElement2.currentStyle", false);
            if (mode < 11) {
                const plainProtos = new Set(["b", "body", "br", "hr", "p", "td", "li", "ul", "font", "form", "h1", "tr"].map(t =>
                    Object.getPrototypeOf(document.createElement(t))));
                const bindingProps = proto => {
                    for (const name of ["dataFld", "dataFormatAs", "dataSrc"]) {
                        if (Object.prototype.hasOwnProperty.call(proto, name))
                            continue;
                        Object.defineProperty(proto, name, { configurable: true, enumerable: true,
                            get() {
                                if (String(this.localName).toLowerCase() !== "option")
                                    return this.getAttribute(name) ?? "";
                                if (mode < 9)
                                    throw N.typeofUnknown(scriptError(g.TypeError, 0x1ae));
                                return "";
                            },
                            set(v) { this.setAttribute(name, String(v)); } });
                    }
                };
                const shared = new Map();
                for (const tag of [...DATABINDING, "option"]) {
                    const proto = Object.getPrototypeOf(document.createElement(tag));
                    if (!proto)
                        continue;
                    if (proto === htmlProto || plainProtos.has(proto)) {
                        if (!shared.has(proto)) {
                            const sub = Object.create(proto);
                            bindingProps(sub);
                            shared.set(proto, sub);
                        }
                        bindingProtos.set(tag, shared.get(proto));
                    } else {
                        bindingProps(proto);
                    }
                }
                const docProto = Object.getPrototypeOf(document);
                if (docProto && !bindingCreateOwners.has(docProto)) {
                    bindingCreateOwners.add(docProto);
                    const create = docProto.createElement;
                    Object.defineProperty(docProto, "createElement", { configurable: true, writable: true, value: function (...args) {
                        const el = create.apply(this, args);
                        if (el && el.nodeType === 1)
                            bindingFixup(el);
                        return el;
                    } });
                }
                bindingFixup(document);
            }
            bridgeProp(htmlProto, "addBehavior", "IHTMLElement2.addBehavior", true);
            if (mode >= 9)
                for (let proto of [document, document.createElement("div")])
                    for (proto = Object.getPrototypeOf(proto); proto && proto !== Object.prototype; proto = Object.getPrototypeOf(proto))
                    for (const name of Object.getOwnPropertyNames(proto)) {
                        const d = Object.getOwnPropertyDescriptor(proto, name);
                        if (name === "constructor" || !d || typeof d.value !== "function" ||
                            Object.prototype.hasOwnProperty.call(d.value, "arguments"))
                            continue;
                        try {
                            delete d.value.length;
                            delete d.value.name;
                            Object.defineProperty(d.value, "arguments", { value: null });
                            Object.defineProperty(d.value, "caller", { value: null });
                            if (!Object.prototype.hasOwnProperty.call(d.value, "prototype"))
                                Object.defineProperty(d.value, "prototype", { writable: true, value: {} });
                        } catch (e) {}
                    }
            if (mode < 9)
                for (const fn of [htmlProto && htmlProto.addBehavior, g.showModalDialog])
                    if (typeof fn === "function")
                        N.hostMethod(fn);
            const docProto = Object.getPrototypeOf(document);
            bridgeProp(docProto, "styleSheets", "IHTMLDocument2.styleSheets", false);
            const cssStyle = document.createElement("div").style;
            const cssProto = Object.getPrototypeOf((() => { try { return cssStyle[Symbol.for("lnt.styleInner")]; } catch (e) { return undefined; } })() || cssStyle);
            if (cssProto && !("removeAttribute" in cssProto)) {
                const cssName = n => n.replace(/[A-Z]/g, c => "-" + c.toLowerCase());
                const expandoName = (style, n) => !n.includes("-") && Object.prototype.hasOwnProperty.call(style, n);
                Object.defineProperties(cssProto, {
                    setAttribute: { configurable: true, writable: true, value: function (name, v) {
                        const n = String(name);
                        if (expandoName(this, n))
                            this[n] = v;
                        else
                            this.setProperty(cssName(n), String(v));
                    } },
                    getAttribute: { configurable: true, writable: true, value: function (name) {
                        const n = String(name);
                        return expandoName(this, n) ? this[n] : this.getPropertyValue(cssName(n));
                    } },
                    removeAttribute: { configurable: true, writable: true, value: function (name) {
                        const n = String(name);
                        if (expandoName(this, n)) {
                            if (mode >= 9)
                                return false;
                            delete this[n];
                            return true;
                        }
                        const had = this.getPropertyValue(cssName(n)) !== "";
                        this.removeProperty(cssName(n));
                        return had;
                    } },
                });
            }
            const curStyle = document.body && compat["IHTMLElement2.currentStyle"] ? compat["IHTMLElement2.currentStyle"].call(document.body, 1, []) : null;
            const curProto = curStyle && typeof curStyle === "object" ? Object.getPrototypeOf(curStyle) : null;
            if (curProto && curProto !== Object.prototype && !Object.prototype.hasOwnProperty.call(curProto, "zIndex")) {
                const curProps = {};
                if (mode >= 9)
                    for (const name of ["setProperty", "removeProperty"])
                        curProps[name] = { configurable: true, enumerable: true, writable: true,
                            value: function (...args) { const r = styleBridge(this, "IHTMLCSSStyleDeclaration", name, 0, args); return r === styleBridge.NONE ? undefined : r; } };
                for (const name of styleExposed(mode, true))
                    curProps[name] = name === "removeAttribute" ? { configurable: true, enumerable: true, writable: true, value: function () { return false; } }
                        : { configurable: true, enumerable: true, get() {
                            const r = styleBridge(this, "IHTMLCurrentStyle", name.replace(/-([a-z])/g, (m, c) => c.toUpperCase()), 1, []);
                            return r === styleBridge.NONE || r === null || r === undefined ? "" : typeof r === "object" && "__lntVt" in r ? r.v ?? "" : r;
                        } };
                Object.defineProperties(curProto, curProps);
            }
            const cssSelf = cssProto && Object.getOwnPropertySymbols(cssProto).find(k =>
                typeof (Object.getOwnPropertyDescriptor(cssProto, k) || {}).get === "function");
            if (cssSelf && !Object.prototype.hasOwnProperty.call(cssProto, "zIndex")) {
                const mapGet = Map.prototype.get;
                const rawCss = (o, css) => {
                    const t = o[cssSelf];
                    t.getPropertyValue("length");
                    return mapGet.call(t, css) ?? "";
                };
                const cssValue = css => ({ configurable: true, enumerable: true,
                    get() { return rawCss(this, css); }, set(v) { this.setProperty(css, v === null || v === undefined ? "" : String(v)); } });
                const props = { zIndex: cssValue("z-index"), "z-index": cssValue("z-index"), filter: cssValue("filter"), float: cssValue("float"),
                    pixelTop: { configurable: true, enumerable: true, get() { return parseInt(rawCss(this, "top"), 10) || 0; },
                                set(v) { this.setProperty("top", (Math.trunc(+v) || 0) + "px"); } } };
                if (mode < 9)
                    props.setExpression = { configurable: true, enumerable: true, writable: true, value: function () {} };
                if (mode >= 9)
                    Object.assign(props, { "background-clip": cssValue("background-clip"), msTransform: cssValue("-ms-transform") });
                if (mode >= 10)
                    Object.assign(props, { msTransition: cssValue("-ms-transition"), transform: cssValue("transform"), transition: cssValue("transition") });
                for (const name of Object.keys(props))
                    if (name in cssProto)
                        delete props[name];
                Object.defineProperties(cssProto, props);
            }
            let styleOwner = htmlProto;
            while (styleOwner && !Object.prototype.hasOwnProperty.call(styleOwner, "style"))
                styleOwner = Object.getPrototypeOf(styleOwner);
            const styleDesc = styleOwner && Object.getOwnPropertyDescriptor(styleOwner, "style");
            if (cssSelf && styleDesc && styleDesc.get && !styleDesc.get.__lntStyleView)
                Object.defineProperty(styleOwner, "style", { configurable: true, enumerable: styleDesc.enumerable, set: styleDesc.set,
                    get: Object.assign(function () { return styleView(styleDesc.get.call(this), "MSStyleCSSProperties"); }, { __lntStyleView: true }) });
            if (mode < 9)
                installLegacyToString(document);
            installParsedDocToString();
            installInputValue();
            const curDesc = htmlProto && Object.getOwnPropertyDescriptor(htmlProto, "currentStyle");
            if (curProto && curDesc && curDesc.get && !curDesc.get.__lntStyleView)
                Object.defineProperty(htmlProto, "currentStyle", { configurable: true, enumerable: curDesc.enumerable, set: curDesc.set,
                    get: Object.assign(function () { return styleView(curDesc.get.call(this), "MSCurrentStyleCSSProperties"); }, { __lntStyleView: true }) });
            const imageProto = Object.getPrototypeOf(document.createElement("img"));
            for (const name of ["src", "width", "height"]) {
                const own = Object.getOwnPropertyDescriptor(imageProto, name), read = compat["IHTMLImgElement." + name];
                if (own && own.configurable)
                    Object.defineProperty(imageProto, name, { configurable: true, enumerable: own.enumerable,
                        get() { return read.call(this, 1, []); }, set: own.set });
                else
                    bridgeProp(imageProto, name, "IHTMLImgElement." + name, false);
            }
            if (mode < 10)
                bridgeProp(docProto, "namespaces", "IHTMLDocument4.namespaces", false);
            if (mode < 11) {
                bridgeProp(docProto, "createEventObject", "IHTMLDocument4.createEventObject", true);
                bridgeProp(docProto, "selection", "IHTMLDocument2.selection", false);
                bridgeProp(docProto, "createStyleSheet", "IHTMLDocument2.createStyleSheet", true);
                bridgeProp(docProto, "fileSize", "IHTMLDocument2.fileSize", false);
                bridgeProp(Object.getPrototypeOf(document.createElement("img")), "fileSize", "IHTMLImgElement.fileSize", false);
            }
            bridgeProp(g.Document && g.Document.prototype || docProto, "parentWindow", "IHTMLDocument2.parentWindow", false);
            if (mode < 9)
                bridgeProp(docProto, "mimeType", "IHTMLDocument2.mimeType", false);
            if (mode < 9 && docProto && !("onstorage" in docProto))
                handlerAccessors(docProto, ["storage", "storagecommit"], null);
            if (mode >= 9 && !("onstorage" in g))
                handlerAccessors(g, ["storage"], g);
            if (mode >= 9 && g.Node && !("prefix" in g.Node.prototype))
                Object.defineProperty(g.Node.prototype, "prefix", { configurable: true, get() { return null; } });
            bridgeProp(Object.getPrototypeOf(document.createElement("table")), "tBodies", "IHTMLTable.tBodies", false);
            for (const tag of ["tbody", "thead", "tfoot"])
                for (const name of ["insertRow", "deleteRow"])
                    bridgeProp(Object.getPrototypeOf(document.createElement(tag)), name, "IHTMLTableSection." + name, true);
            const plainCreateElement = document.createElement;
            if (mode < 9 && typeof plainCreateElement === "function")
                Object.defineProperty(document, "createElement", { configurable: true, writable: true, value: function createElement(tag, ...rest) {
                    if (new.target)
                        reflectFail(0x800a01b6);
                    if (!this || this.nodeType !== 9)
                        reflectFail(0x800a0005);
                    /* a missing tag is null, and null, undefined and anything but a string are the tag as they are */
                    const value = arguments.length === 0 ? null : tag, text = String(value);
                    if (!text.startsWith("<")) {
                        const el = plainCreateElement.call(this, typeof value === "string" ? value : text, ...rest);
                        if (value === null || value === undefined)
                            for (const name of ["tagName", "nodeName", "localName"])
                                Object.defineProperty(el, name, { configurable: true, enumerable: true, writable: true, value });
                        return el;
                    }
                    const m = /^<\s*([A-Za-z][\w:-]*)((?:\s+[^\s=\/>]+(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>]+))?)*)\s*\/?>$/.exec(text);
                    if (!m)
                        reflectFail(0x80004005);
                    const el = plainCreateElement.call(this, m[1]);
                    if (m[2].trim()) {
                        const box = plainCreateElement.call(this, "div");
                        box.innerHTML = "<span" + m[2] + "></span>";
                        for (const attr of [...(box.firstChild ? realAttributes(box.firstChild) : [])]) {
                            el.setAttribute(attr.name, attr.value);
                            if (!(attr.name in el))
                                el[attr.name] = attr.value;
                        }
                    }
                    return el;
                } });
            const nativeCreateEvent = document.createEvent;
            const liveGetter = (start, name) => {
                let p = start;
                while (p && !Object.prototype.hasOwnProperty.call(p, name))
                    p = Object.getPrototypeOf(p);
                const d = p && Object.getOwnPropertyDescriptor(p, name);
                if (!d || !d.configurable || (d.get && d.get.__lntLive) || (d.value && d.value.__lntLive))
                    return;
                const wrapped = d.get ? { get [name]() { return liveArray(d.get.call(this)); } } : { [name](...args) { return liveArray(d.value.apply(this, args)); } };
                const fn = d.get ? Object.getOwnPropertyDescriptor(wrapped, name).get : wrapped[name];
                Object.defineProperty(fn, "__lntLive", { value: true });
                Object.defineProperty(p, name, d.get ? { configurable: true, enumerable: d.enumerable, get: fn, set: d.set } : { configurable: true, enumerable: d.enumerable, writable: d.writable, value: fn });
            };
            const enumeratedPut = (tag, name, keywords, invalid, anyTag) => {
                for (let q = Object.getPrototypeOf(document.createElement(tag)); q && q !== Object.prototype; q = Object.getPrototypeOf(q)) {
                    const d = Object.getOwnPropertyDescriptor(q, name);
                    if (!d || typeof d.set !== "function" || !d.configurable || d.set.__lntEnumerated)
                        continue;
                    const write = d.set;
                    const set = { set [name](v) {
                        const lower = typeof v === "string" ? v.toLowerCase() : v;
                        write.call(this, typeof v === "string" && keywords.includes(lower) ? lower : v);
                    } };
                    const wrapped = Object.getOwnPropertyDescriptor(set, name).set;
                    Object.defineProperty(wrapped, "__lntEnumerated", { value: true });
                    const read = d.get;
                    const get = invalid === undefined || typeof read !== "function" ? read : Object.getOwnPropertyDescriptor({ get [name]() {
                        const raw = read.call(this);
                        if (typeof raw !== "string" || (!anyTag && this.localName !== tag))
                            return raw;
                        const lower = raw.toLowerCase();
                        return keywords.includes(lower) ? lower : invalid;
                    } }, name).get;
                    Object.defineProperty(q, name, { configurable: true, enumerable: d.enumerable, get, set: wrapped });
                }
            };
            const labelProto = [typeof engineClass("HTMLLabelElement") === "function" ? engineClass("HTMLLabelElement").prototype : null, Object.getPrototypeOf(document.createElement("label"))]
                .find(q => q && q.isPrototypeOf(document.createElement("label")) && !q.isPrototypeOf(document.createElement("div")));
            if (labelProto && !("htmlFor" in labelProto))
                Object.defineProperty(labelProto, "htmlFor", { configurable: true, enumerable: true,
                    get() { return this.getAttribute("for") ?? ""; }, set(v) { this.setAttribute("for", String(v)); } });
            enumeratedPut("div", "dir", ["ltr", "rtl"], "", true);
            enumeratedPut("form", "method", ["get", "post"]);
            enumeratedPut("input", "type", ["button", "checkbox", "color", "date", "datetime-local", "email", "file", "hidden", "image", "month",
                "number", "password", "radio", "range", "reset", "search", "submit", "tel", "text", "time", "url", "week"], "text");
            let nsOwner = document.createElement("div");
            while (nsOwner && (!Object.prototype.hasOwnProperty.call(nsOwner, "getAttributeNS") || colorProtoSet.has(nsOwner) || reflectProtoSet.has(nsOwner)))
                nsOwner = Object.getPrototypeOf(nsOwner);
            if (nsOwner && !attrNamespaceOwners.has(nsOwner)) {
                attrNamespaceOwners.add(nsOwner);
                const nsName = ns => ns === null || ns === undefined ? null :
                    (s => s === "" ? null : s)(typeof ns === "object" && documentMode(g.document) < 10 ? "" + ns : String(ns));
                const localOf = name => name.slice(name.indexOf(":") + 1);
                const shadowOf = el => attrShadows.get(el) || [];
                const findNS = (el, ns, local) => [...realAttributes(el), ...shadowOf(el)].find(a =>
                    (attrNamespaces.has(a) ? attrNamespaces.get(a) : a.shadowNamespace !== undefined ? a.shadowNamespace : null) === ns &&
                    localOf(a.name) === local) || null;
                const methods = {
                    getAttributeNS(ns, local) { const a = findNS(this, nsName(ns), String(local)); return a ? a.value : ""; },
                    hasAttributeNS(ns, local) { return !!findNS(this, nsName(ns), String(local)); },
                    removeAttributeNS(ns, local) {
                        const a = findNS(this, nsName(ns), String(local));
                        if (a && a.shadowNamespace !== undefined)
                            attrShadows.set(this, shadowOf(this).filter(x => x !== a));
                        else if (a) {
                            this.removeAttributeNode(a);
                            const next = shadowOf(this).find(x => x.name === a.name);
                            if (next) {
                                attrShadows.set(this, shadowOf(this).filter(x => x !== next));
                                this.setAttribute(next.name, next.value);
                                const promoted = realAttrNode(this, next.name);
                                if (promoted)
                                    attrNamespaces.set(promoted, next.shadowNamespace);
                            }
                        }
                    },
                    setAttributeNS(ns, qname, v) {
                        const space = nsName(ns), name = String(qname);
                        if (space === null && name.includes(":"))
                            throw newDomException(14);
                        const found = findNS(this, space, localOf(name));
                        if (found) {
                            found.value = String(v);
                            return;
                        }
                        if (this.hasAttribute(name)) {
                            attrShadows.set(this, [...shadowOf(this), { name, value: String(v), shadowNamespace: space }]);
                            return;
                        }
                        this.setAttribute(name, String(v));
                        const a = realAttrNode(this, name);
                        if (a)
                            attrNamespaces.set(a, space);
                    },
                };
                for (const name of Object.keys(methods))
                    Object.defineProperty(nsOwner, name, { configurable: true, writable: true, enumerable: true, value: methods[name] });
            }
            for (const [name, attr] of [["tabIndex", "tabIndex"], ["accessKey", "accessKey"]]) {
                let q = document.createElement("div");
                while (q && !Object.prototype.hasOwnProperty.call(q, name))
                    q = Object.getPrototypeOf(q);
                const d = q && Object.getOwnPropertyDescriptor(q, name);
                if (!d || !d.configurable || (d.get && d.get.__lntAttrReflect))
                    continue;
                const base = d.get;
                const accessor = name === "tabIndex" ? { get tabIndex() {
                    const raw = this.getAttribute(attr);
                    if (raw === null)
                        return base ? base.call(this) : -1;
                    const m = /^\s*([-+]?\d+)/.exec(raw);
                    return m ? Math.max(Math.min(parseInt(m[1], 10), 32767), -32768) : 0;
                }, set tabIndex(v) { this.setAttribute(attr, String(Number(v) | 0)); } }
                    : { get accessKey() { return this.getAttribute(attr) ?? ""; }, set accessKey(v) { this.setAttribute(attr, String(v)); } };
                const own = Object.getOwnPropertyDescriptor(accessor, name);
                Object.defineProperty(own.get, "__lntAttrReflect", { value: true });
                Object.defineProperty(q, name, { configurable: true, enumerable: d.enumerable, get: own.get, set: own.set });
            }
            let textOwner = document.createElement("div");
            while (textOwner && !Object.prototype.hasOwnProperty.call(textOwner, "innerText"))
                textOwner = Object.getPrototypeOf(textOwner);
            const textDesc = textOwner && Object.getOwnPropertyDescriptor(textOwner, "innerText");
            if (textDesc && textDesc.get && !textDesc.set && textDesc.configurable)
                Object.defineProperty(textOwner, "innerText", { configurable: true, enumerable: textDesc.enumerable, get: textDesc.get,
                    set(v) { this.textContent = v; } });
            if (textOwner && Object.getOwnPropertyDescriptor(textOwner, "innerText").set)
                propertyOnly.add(Object.getOwnPropertyDescriptor(textOwner, "innerText").set);
            let listOwner = document.createElement("div");
            while (listOwner && !Object.prototype.hasOwnProperty.call(listOwner, "attributes"))
                listOwner = Object.getPrototypeOf(listOwner);
            const listDesc = listOwner && Object.getOwnPropertyDescriptor(listOwner, "attributes");
            if (listDesc && listDesc.get && listDesc.configurable && !plainAttributes) {
                plainAttributes = listDesc.get;
                Object.defineProperty(listOwner, "attributes", { configurable: true, enumerable: listDesc.enumerable, set: listDesc.set,
                    get() { return this.nodeType === 1 && documentMode(this.ownerDocument || g.document) < 9 ? attrCollection(this) : plainAttributes.call(this); } });
            }
            let nodeOwner = document.createElement("div");
            while (nodeOwner && !Object.prototype.hasOwnProperty.call(nodeOwner, "getAttributeNode"))
                nodeOwner = Object.getPrototypeOf(nodeOwner);
            if (nodeOwner && !plainAttrNode) {
                plainAttrNode = nodeOwner.getAttributeNode;
                const plainCall = f => function (...args) {
                    plainAttrDepth++;
                    try {
                        return f.apply(this, args);
                    } finally {
                        plainAttrDepth--;
                    }
                };
                for (const name of ["getAttribute", "hasAttribute", "setAttributeNode"]) {
                    const d = Object.getOwnPropertyDescriptor(nodeOwner, name);
                    if (d && typeof d.value === "function")
                        Object.defineProperty(nodeOwner, name, Object.assign({}, d, { value: Object.defineProperty(plainCall(d.value), "name", { value: name }) }));
                }
                const setDesc = Object.getOwnPropertyDescriptor(nodeOwner, "setAttribute");
                if (setDesc && setDesc.get) {
                    const wrappedSets = new WeakMap();
                    Object.defineProperty(nodeOwner, "setAttribute", { configurable: true, enumerable: setDesc.enumerable, set: setDesc.set,
                        get() {
                            const f = setDesc.get.call(this);
                            if (typeof f !== "function")
                                return f;
                            let w = wrappedSets.get(f);
                            if (!w)
                                wrappedSets.set(f, w = Object.defineProperty(plainCall(f), "name", { value: "setAttribute" }));
                            return w;
                        } });
                } else if (setDesc && typeof setDesc.value === "function") {
                    Object.defineProperty(nodeOwner, "setAttribute", Object.assign({}, setDesc, { value: plainCall(setDesc.value) }));
                }
                Object.defineProperty(nodeOwner, "getAttributeNode", { configurable: true, enumerable: true, writable: true, value: function getAttributeNode(name) {
                    if (plainAttrDepth || name === "class" || name === "style" || this.nodeType !== 1 || documentMode(this.ownerDocument || g.document) >= 9)
                        return plainAttrNode.call(this, name);
                    return namedAttr(attrCollection(this), String(name));
                } });
            }
            liveGetter(document, "childNodes");
            liveGetter(document, "styleSheets");
            liveGetter(document.createElement("div"), "getClientRects");
            for (let p = document.createElement("div"); p && p !== Object.prototype; p = Object.getPrototypeOf(p)) {
                const d = Object.getOwnPropertyDescriptor(p, "toString");
                if (!d || typeof d.value !== "function" || d.value.__lntProtoSafe)
                    continue;
                const nodeString = d.value;
                const toString = { toString() {
                    return Object.prototype.hasOwnProperty.call(this, "constructor") ? Object.prototype.toString.call(this) : nodeString.call(this);
                } }.toString;
                Object.defineProperty(toString, "__lntProtoSafe", { value: true });
                Object.defineProperty(p, "toString", { configurable: d.configurable, enumerable: d.enumerable, writable: d.writable, value: toString });
            }
            if (!g.Option)
                g.Option = function Option(text, value, defaultSelected, selected) {
                    const option = document.createElement("option");
                    if (text !== undefined)
                        option.textContent = String(text);
                    if (value !== undefined)
                        option.setAttribute("value", String(value));
                    if (defaultSelected)
                        option.setAttribute("selected", "");
                    if (selected !== undefined)
                        option.selected = !!selected;
                    return option;
                };
            if (mode >= 9) {
                const imgProto = Object.getPrototypeOf(document.createElement("img"));
                const optionProto = Object.getPrototypeOf(document.createElement("option"));
                if (typeof g.Image === "function" && g.Image.prototype !== imgProto) {
                    const Image = function Image(width, height) {
                        const img = document.createElement("img");
                        if (width !== undefined)
                            img.width = width;
                        if (height !== undefined)
                            img.height = height;
                        return img;
                    };
                    Image.prototype = imgProto;
                    g.Image = Image;
                }
                if (typeof g.Option === "function" && g.Option.prototype !== optionProto)
                    try { g.Option.prototype = optionProto; } catch (e) {}
            }
            if (mode >= 9)
                for (const name of ["DOMParser", "Image", "Option", "XMLHttpRequest", "XDomainRequest", "MutationObserver"]) {
                    let ctor = ownClass(name);
                    if (typeof ctor !== "function" || Object.prototype.hasOwnProperty.call(ctor, "caller"))
                        continue;
                    if (name === "DOMParser") {
                        /* IE11 makes a parser also when DOMParser is called without new (Wine's es5 DOMParser) */
                        const Parser = ctor;
                        ctor = function DOMParser(...args) { return reflectConstruct(Parser, args, new.target === undefined ? Parser : new.target); };
                        ctor.prototype = Parser.prototype;
                        g.DOMParser = ctor;
                    }
                    if (name === "MutationObserver") {
                        /* "Argument not optional" without a function (documentmode MutationObserver, mode 11) */
                        const Observer = ctor;
                        ctor = function MutationObserver(callback) {
                            if (typeof callback !== "function") {
                                const error = new g.TypeError("Argument not optional");
                                errorNumbers.set(error, 0x8000ffff | 0);
                                throw error;
                            }
                            return reflectConstruct(Observer, [callback], new.target === undefined ? ctor : new.target);
                        };
                        ctor.prototype = Observer.prototype;
                        g.MutationObserver = ctor;
                    }
                    const text = "\nfunction " + name + "() {\n    [native code]\n}\n";
                    if (!Object.prototype.hasOwnProperty.call(ctor, "toString"))
                        Object.defineProperty(ctor, "toString", { configurable: true, writable: true, value: { toString() { return text; } }.toString });
                    for (const own of ["arguments", "caller"])
                        Object.defineProperty(ctor, own, { configurable: true, writable: false, value: null });
                    delete ctor.length;
                }
            for (const name of ["XMLHttpRequest", "XDomainRequest"]) {
                const Xhr = ownClass(name);
                if (typeof Xhr !== "function" || Object.prototype.hasOwnProperty.call(Xhr, "create"))
                    continue;
                const create = function create() {
                    if (new.target)
                        reflectFail(0x8000ffff);
                    return new Xhr();
                };
                for (const own of ["arguments", "caller"])
                    Object.defineProperty(create, own, { configurable: true, writable: false, value: null });
                delete create.length;
                delete create.name;
                Object.defineProperty(create, "toString", { configurable: true, writable: true, value: () => "\nfunction create() {\n    [native code]\n}\n" });
                Object.defineProperty(Xhr, "create", { configurable: true, writable: true, value: create });
            }
            if (mode >= 9 && typeof nativeCreateEvent === "function" && g.MessageEvent) {
                Object.defineProperty(document, "createEvent", { configurable: true, writable: true, value: function (name) {
                    return /^messageevent$/i.test(String(name)) ? new (engineClass("MessageEvent"))("") : nativeCreateEvent.call(this, name);
                } });
                const messageProto = g.MessageEvent.prototype, messageFields = new WeakMap();
                const messageDefaults = { data: () => documentMode(g.document) < 10 ? "" : undefined, origin: () => "", source: () => null };
                for (const name of Object.keys(messageDefaults))
                    if (!Object.prototype.hasOwnProperty.call(messageProto, name))
                        Object.defineProperty(messageProto, name, { configurable: true, enumerable: true, get() {
                            const fields = messageFields.get(this);
                            return fields && name in fields ? fields[name] : messageDefaults[name]();
                        } });
                if (!Object.prototype.hasOwnProperty.call(messageProto, "initMessageEvent"))
                    Object.defineProperty(messageProto, "initMessageEvent", { configurable: true, writable: true,
                        value: function initMessageEvent(type, bubbles, cancelable, data, origin, lastEventId, source) {
                            if (eventState(this).target)
                                return;
                            this.initEvent(type, bubbles, cancelable);
                            messageFields.set(this, { data: String(data), origin: String(origin), source: source ?? null });
                        } });
            }
            if (mode < 9)
                for (const name of ["Image", "Option"])
                    if (g[name] && !("create" in g[name]))
                        g[name].create = (...args) => new g[name](...args);
            if (mode >= 9)
                for (const proto of [htmlProto, fragProto])
                    if (proto && !("prefix" in proto))
                        Object.defineProperty(proto, "prefix", { configurable: true, get() { return null; } });
            bridgeProp(htmlProto, "clientTop", "IHTMLElement2.clientTop", false);
            bridgeProp(commentProto, "text", "IHTMLCommentElement.text", false);
            if (mode < 9)
                bridgeProp(commentProto, "atomic", "IHTMLCommentElement.atomic", false);
            bridgeProp(styleProto, "media", "IHTMLStyleElement.media", false);
            bridgeProp(styleProto, "type", "IHTMLStyleElement.type", false);
            if (mode < 11) {
                bridgeProp(htmlProto, "doScroll", "IHTMLElement2.doScroll", true);
                bridgeProp(htmlProto, "readyState", "IHTMLElement2.readyState", false);
                /* styleSheet answers below mode 11 only; as a bridge table entry it was lifted into every mode from 9 on */
                const pageSheet = function () { return pageSheetOf ? pageSheetOf(this) : sheetOf(this); };
                for (const proto of [styleProto, Object.getPrototypeOf(document.createElement("link"))])
                    try { Object.defineProperty(proto, "styleSheet", { configurable: true, enumerable: true, get: pageSheet, set() {} }); } catch (e) {}
            }
            if (mode < 9) {
                bridgeProp(commentProto, "removeNode", "IHTMLDOMNode.removeNode", true);
                bridgeProp(commentProto, "doScroll", "IHTMLElement2.doScroll", true);
                bridgeProp(commentProto, "clientTop", "IHTMLElement2.clientTop", false);
                bridgeProp(commentProto, "readyState", "IHTMLElement2.readyState", false);
                bridgeProp(commentProto, "title", "IHTMLElement.title", false);
            }
            const attrProto = document.createAttribute ? Object.getPrototypeOf(document.createAttribute("x")) : null;
            if (mode >= 9 && typeof engineClass("Node") === "function" && !("isSupported" in engineClass("Node").prototype))
                Object.defineProperty(g.Node.prototype, "isSupported", { configurable: true, enumerable: true, writable: true,
                    value: function isSupported() { return true; } });
            const nodeValueProbe = attrProto && document.createAttribute("x");
            if (nodeValueProbe) {
                nodeValueProbe.value = "x";
                let nvOwner = attrProto;
                while (nvOwner && !Object.prototype.hasOwnProperty.call(nvOwner, "nodeValue"))
                    nvOwner = Object.getPrototypeOf(nvOwner);
                const nv = nvOwner && Object.getOwnPropertyDescriptor(nvOwner, "nodeValue");
                if (nodeValueProbe.nodeValue === null && nv && nv.get && nv.configurable)
                    Object.defineProperty(nvOwner, "nodeValue", { configurable: true, enumerable: nv.enumerable,
                        get() { return attrProto.isPrototypeOf(this) ? (this.ownerElement || mode >= 9 ? this.value : null) : nv.get.call(this); },
                        set(v) { if (attrProto.isPrototypeOf(this)) this.value = v; else if (nv.set) nv.set.call(this, v); } });
            }
            const nodeProto = typeof engineClass("Node") === "function" && engineClass("Node").prototype;
            if (mode >= 9 && attrProto && nodeProto) {
                /* FIXME: a change of the text node does not reach its attribute */
                const attrTexts = new WeakMap();
                const attrText = a => {
                    if (a.value === "")
                        return null;
                    let text = attrTexts.get(a);
                    if (!text)
                        attrTexts.set(a, text = (a.ownerDocument || document).createTextNode(a.value));
                    else if (text.data !== a.value)
                        text.data = a.value;
                    return text;
                };
                const listProto = Object.getPrototypeOf(document.createElement("div").childNodes);
                const attrMember = (name, read) => {
                    const d = Object.getOwnPropertyDescriptor(nodeProto, name);
                    if (!d || !d.configurable)
                        return;
                    if (d.get)
                        Object.defineProperty(nodeProto, name, { configurable: true, enumerable: d.enumerable, set: d.set,
                            get() { return attrProto.isPrototypeOf(this) ? read(attrText(this)) : d.get.call(this); } });
                    else if (typeof d.value === "function")
                        Object.defineProperty(nodeProto, name, { configurable: true, enumerable: d.enumerable, writable: d.writable,
                            value: { [name]() { return attrProto.isPrototypeOf(this) ? read(attrText(this)) : d.value.call(this); } }[name] });
                };
                attrMember("firstChild", text => text);
                attrMember("lastChild", text => text);
                attrMember("hasChildNodes", text => text !== null);
                attrMember("childNodes", text => Object.setPrototypeOf(text ? [text] : [], listProto));
            }
            if (attrProto && nodeProto && nodeProto.isPrototypeOf(document.createAttribute("x")) && !("attributes" in nodeProto))
                Object.defineProperty(nodeProto, "attributes", { configurable: true, enumerable: true, get() { return null; } });
            if (attrProto && !("specified" in attrProto)) {
                const owner = a => a.ownerElement || null;
                Object.defineProperties(attrProto, {
                    specified: { configurable: true, get() {
                        const info = attrState.get(this);
                        return !!owner(this) || (!!info && !info.only && !info.alias && expandoProp(info.el, info.name));
                    } },
                    expando: { configurable: true, get() {
                        const el = owner(this) || (attrState.get(this) || {}).el;
                        return !!el && (!(this.name in el) || pageFunction(el[this.name]) || expandoProp(el, this.name));
                    } },
                });
                if (mode >= 9)
                    Object.defineProperties(attrProto, {
                    namespaceURI: { configurable: true, get() { return null; } },
                    prefix: { configurable: true, get() { return null; } },
                });
            }
            const ie8Desc = name => {
                let o = attrProto;
                while (o && !Object.prototype.hasOwnProperty.call(o, name))
                    o = Object.getPrototypeOf(o);
                return o && Object.getOwnPropertyDescriptor(o, name);
            };
            const ie8Value = ie8Desc("value");
            if (attrProto && ie8Value && ie8Value.get && !ie8Value.get.__lntIE8) {
                const ie8Wrap = (name, fn) => {
                    const d = ie8Desc(name);
                    if (!d || !d.get)
                        return;
                    const get = function () { return fn.call(this, d.get); };
                    Object.defineProperty(get, "__lntIE8", { value: true });
                    Object.defineProperty(attrProto, name, { configurable: true, enumerable: d.enumerable, get, set: d.set });
                };
                const ie8Own = (a, orig, removed) => {
                    const info = attrState.get(a);
                    if (info && info.ie8 === "default")
                        return info.value;
                    if (info && info.ie8 === "expando")
                        return String(info.el[info.name]);
                    if (info && info.ie8 === "handler")
                        return typeof info.el[info.name] === "string" ? info.el[info.name] : removed;
                    return ie8Removed(a) ? removed : orig.call(a);
                };
                ie8Wrap("value", function (orig) { return ie8Own(this, orig, "null"); });
                ie8Wrap("nodeValue", function (orig) { return ie8Own(this, orig, null); });
                ie8Wrap("nodeName", function (orig) { return ie8Names.has(this) ? ie8Names.get(this) : orig.call(this); });
                ie8Wrap("specified", function (orig) {
                    const info = attrState.get(this);
                    return info && info.ie8 ? info.ie8 === "expando" || (info.ie8 === "handler" ? typeof info.el[info.name] === "string" : info.specified) : orig.call(this);
                });
                ie8Wrap("expando", function (orig) {
                    const info = attrState.get(this), el = this.ownerElement || (info && info.el);
                    if (!el || documentMode(el.ownerDocument) !== 8)
                        return orig.call(this);
                    const lower = String(this.name).toLowerCase();
                    return !(info && info.ie8 === "default") && !builtinNames(el).some(n => n.toLowerCase() === lower);
                });
            }
            if (mode < 9) {
                const from = (lo, names) => Object.fromEntries(names.map(n => [n, lo]));
                const dom9 = ["textContent", "prefix", "addEventListener", "removeEventListener", "dispatchEvent"];
                shieldModeProps(htmlProto, Object.assign(from(8, ["querySelectorAll", "hasAttribute"]),
                    from(9, dom9.concat(["firstElementChild", "onsubmit", "getElementsByClassName", "removeAttributeNS"])),
                    from(10, ["msSetPointerCapture", "spellcheck", "classList"])));
                shieldModeProps(styleProto, from(9, ["sheet"]));
                const attrBase = Object.getPrototypeOf(document.createAttribute("x"));
                for (const k of ["ownerElement", "localName"])
                    if (attrBase && !Object.prototype.hasOwnProperty.call(attrBase, k) && !shielded.has(attrBase)) {
                        const store = new WeakMap();
                        Object.defineProperty(attrBase, k, { configurable: true, enumerable: true,
                            get() { return store.has(this) ? store.get(this) : k === "localName" ? this.name : null; },
                            set(v) { store.set(this, v); } });
                    }
                shieldModeProps(Object.getPrototypeOf(document.createAttribute("x")), Object.assign(from(8, ["ownerElement"]),
                    from(9, ["compareDocumentPosition", "isDefaultNamespace", "isEqualNode", "isSameNode", "isSupported", "localName",
                             "lookupNamespaceURI", "lookupPrefix", "namespaceURI", "prefix", "textContent"])));
                shieldModeProps(document.constructor && document.constructor.prototype, from(9, dom9.concat(["defaultView", "head", "createEvent"])), ["createEvent"]);
            }
            if (mode >= 9 && document.defaultView !== g) {
                let viewOwner = document;
                while (viewOwner && !Object.prototype.hasOwnProperty.call(viewOwner, "defaultView"))
                    viewOwner = Object.getPrototypeOf(viewOwner);
                const viewDesc = viewOwner && Object.getOwnPropertyDescriptor(viewOwner, "defaultView");
                if (viewDesc && viewDesc.configurable)
                    Object.defineProperty(viewOwner, "defaultView", { configurable: true, enumerable: viewDesc.enumerable,
                        get() { return this === document ? g : viewDesc.get ? viewDesc.get.call(this) : viewDesc.value; } });
            }
            if (mode < 10 && g.performance && typeof g.performance === "object" && Object.prototype.hasOwnProperty.call(g.performance, "now"))
                delete g.performance.now;
            if (typeof g.XMLHttpRequest === "function")
                for (const [name, since] of [["addEventListener", 9], ["removeEventListener", 9], ["dispatchEvent", 9],
                                             ["response", 10], ["responseType", 10], ["overrideMimeType", 11]])
                    if (mode < since)
                        delete g.XMLHttpRequest.prototype[name];
            if (mode >= 9)
                handlerAccessors(g, ["focusout"], g);
            if (mode >= 10 && !g.ProgressEvent && g.Event)
                g.ProgressEvent = class extends g.Event {
                    /* the flags of initEvent and the three measures (Wine's es5 initProgressEvent) */
                    initProgressEvent(type, bubbles, cancelable, lengthComputable, loaded, total) {
                        this.initEvent(type, bubbles, cancelable);
                        /* the three measures are members of the prototype there: the event carries its own */
                        for (const [name, value] of [["lengthComputable", !!lengthComputable], ["loaded", loaded], ["total", total]])
                            Object.defineProperty(this, name, { configurable: true, enumerable: true, writable: true, value });
                    }
                };
            if (mode < 11 && !g.createPopup)
                g.createPopup = () => null;
            if (mode < 10)
                hide(["matchMedia", "requestAnimationFrame", "cancelAnimationFrame", "console"]);
            if (mode < 11)
                hide(["MutationObserver", "XMLDocument", "Map", "Set", "WeakMap"]);
            let eventOwner = Object.getPrototypeOf(document.createComment(""));
            while (eventOwner && !Object.prototype.hasOwnProperty.call(eventOwner, "attachEvent"))
                eventOwner = Object.getPrototypeOf(eventOwner);
            if (mode >= 9 && mode < 11 && eventOwner) {
                const target = eventOwner, frag = Object.getPrototypeOf(document.createDocumentFragment());
                for (const name of ["attachEvent", "detachEvent"]) {
                    if (frag && !Object.prototype.hasOwnProperty.call(frag, name))
                        Object.defineProperty(frag, name, Object.getOwnPropertyDescriptor(target, name));
                    delete target[name];
                }
            }
            if (mode >= 11) {
                hide(["execScript", "attachEvent", "detachEvent", "XDomainRequest"]);
                for (const node of [document, document.documentElement, document.createDocumentFragment(), document.createComment("")])
                    for (let p = node; p; p = Object.getPrototypeOf(p))
                        for (const name of ["attachEvent", "detachEvent"])
                            if (Object.prototype.hasOwnProperty.call(p, name))
                                delete p[name];
                /* The engine has a crypto under the window, so the window answers undefined for it (measured on Windows 11) */
                if (!pageRandomValues && g.crypto)
                    pageRandomValues = g.crypto.getRandomValues;
                g.msCrypto = mode >= 11 ? { getRandomValues: pageRandomValues, subtle: {} } : undefined;
                Object.defineProperty(g, "crypto", { configurable: true, enumerable: false, writable: true, value: undefined });
                for (const name of ["__defineGetter__", "__defineSetter__"]) {
                    const define = Object.prototype[name];
                    if (typeof define === "function")
                        Object.defineProperty(Object.prototype, name, { configurable: true, writable: true, value: {
                            [name](prop, fn) { return this === null || this === undefined ? undefined : define.call(this, prop, fn); },
                        }[name] });
                }
                const negativeZero = {};
                const entryKey = k => Object.is(k, -0) ? negativeZero : k;
                /* "Invalid calling object", 0x800a13fc (documentmode set_obj, map_obj and weakmap_obj) */
                const wrongCollection = () => {
                    const error = scriptError(g.TypeError, 0x13fc);
                    error.message = "Invalid calling object";
                    throw error;
                };
                const pageCollection = (name, adder) => {
                    const stores = new WeakMap();
                    const store = o => {
                        const v = stores.get(o);
                        if (!v) {
                            if (o === null || o === undefined)
                                throw scriptError(g.TypeError, 0x138f);
                            wrongCollection();
                        }
                        return v;
                    };
                    const Page = { [name]: function () {
                        if (!new.target)
                            wrongCollection();
                        stores.set(this, new Map());
                    } }[name];
                    const methods = {
                        clear() { store(this).clear(); },
                        delete(key) { return store(this).delete(entryKey(key)); },
                        forEach(callback) {
                            const self = this, thisArg = arguments[1];
                            store(this).forEach(entry => { callback.call(thisArg, entry[1], entry[0], self); });
                        },
                        has(key) { return store(this).has(entryKey(key)); },
                    };
                    if (adder === "set") {
                        methods.get = function get(key) { const entry = store(this).get(entryKey(key)); return entry ? entry[1] : undefined; };
                        methods.set = function set(key, value) { store(this).set(entryKey(key), [key, value]); };
                    } else
                        methods.add = function add(value) { store(this).set(entryKey(value), [value, value]); };
                    for (const m of Object.keys(methods))
                        Object.defineProperty(Page.prototype, m, { configurable: true, writable: true, value: methods[m] });
                    Object.defineProperty(Page.prototype, "size", { configurable: true, get() { return store(this).size; } });
                    Object.defineProperty(g, name, { configurable: true, writable: true, value: Page });
                };
                pageCollection("Map", "set");
                pageCollection("Set", "add");
                const weakStores = new WeakMap();
                const weakStore = m => {
                    const s = weakStores.get(m);
                    if (!s) {
                        if (m === null || m === undefined)
                            throw scriptError(g.TypeError, 0x138f);
                        wrongCollection();
                    }
                    return s;
                };
                const PageWeakMap = function WeakMap() {
                    if (!new.target)
                        wrongCollection();
                    weakStores.set(this, new weakStores.constructor());
                };
                const weakMethods = {
                    clear() { weakStores.set(this, (weakStore(this), new weakStores.constructor())); },
                    delete(key) { return weakStore(this).delete(key); },
                    get(key) { return weakStore(this).get(key); },
                    has(key) { return weakStore(this).has(key); },
                    set(key, value) {
                        weakStore(this);
                        /* A primitive or a host object is refused as a key, 0x800a13fd (documentmode weakmap_obj) */
                        if (key === null || (typeof key !== "object" && typeof key !== "function") || hostIds.has(key) || methodViewSet.has(key))
                            throw scriptError(g.TypeError, 0x13fd);
                        weakStore(this).set(key, value);
                    },
                };
                for (const name of Object.keys(weakMethods))
                    Object.defineProperty(PageWeakMap.prototype, name, { configurable: true, writable: true, value: weakMethods[name] });
                Object.defineProperty(g, "WeakMap", { configurable: true, writable: true, value: PageWeakMap });
                if (!g.PageTransitionEvent && g.Event)
                    g.PageTransitionEvent = class extends g.Event {};
                if (!g.HTMLDocument && document.constructor)
                    g.HTMLDocument = document.constructor;
            }
            if (mode >= 10 && !g.ErrorEvent && g.Event)
                g.ErrorEvent = class extends g.Event {};
            if (mode >= 9)
                for (const entry of WINDOW_INTERFACES) {
                    const [name, min, max] = typeof entry === "string" ? [entry, 9, 11] : entry;
                    if (mode < min || mode > (max || 11) || Object.prototype.hasOwnProperty.call(g, name))
                        continue;
                    Object.defineProperty(g, name, { configurable: true, writable: true, enumerable: false, value: windowInterface(name) });
                }
            if (mode >= 9) {
                const pick = f => { try { return f(); } catch (e) { return null; } };
                const perf = pick(() => g.performance);
                for (const [name, obj] of [["Navigator", pick(() => g.navigator)], ["Storage", pick(() => g.sessionStorage)],
                                           ["Storage", pick(() => g.localStorage)], ["Screen", pick(() => g.screen)],
                                           ["History", pick(() => g.history)], ["Performance", perf],
                                           ["PerformanceTiming", perf && pick(() => perf.timing)],
                                           ["PerformanceNavigation", perf && pick(() => perf.navigation)],
                                           ["Console", mode >= 10 ? pick(() => g.console) : null]]) {
                    const ctor = ownClass(name);
                    if (obj && typeof obj === "object" && typeof ctor === "function" && ctor.prototype &&
                        Object.getPrototypeOf(obj) === Object.prototype && Object.getPrototypeOf(ctor.prototype) === Object.prototype)
                        Object.setPrototypeOf(obj, ctor.prototype);
                }
                const movedMembers = new WeakMap();
                const moveToProto = (obj, name, names) => {
                    const ctor = ownClass(name);
                    if (!obj || typeof ctor !== "function" || Object.getPrototypeOf(obj) !== ctor.prototype)
                        return;
                    const proto = ctor.prototype, own = movedMembers.get(obj) || {};
                    movedMembers.set(obj, own);
                    for (const key of names) {
                        const d = Object.getOwnPropertyDescriptor(obj, key);
                        if (!d || !d.configurable || Object.prototype.hasOwnProperty.call(proto, key))
                            continue;
                        own[key] = d;
                        delete obj[key];
                        const entry = self => {
                            const members = movedMembers.get(self);
                            if (members && members[key])
                                return members[key];
                            /* A value of the type unknown on the prototype, else "Invalid calling object" (Windows 11, mode 11) */
                            const error = new g.TypeError("Invalid calling object");
                            errorNumbers.set(error, 0x8000ffff | 0);
                            if (self === proto)
                                N.typeofUnknown(error);
                            throw error;
                        };
                        if (typeof d.value === "function")
                            Object.defineProperty(proto, key, { configurable: true, writable: true, enumerable: true,
                                value: { [key](...args) { return entry(this).value.apply(this, args); } }[key] });
                        else
                            Object.defineProperty(proto, key, { configurable: true, enumerable: true,
                                get() { const e = entry(this); return e.get ? e.get.call(this) : e.value; },
                                set(v) { const e = entry(this); if (e.set) e.set.call(this, v); else if (e.writable) e.value = v; } });
                    }
                };
                if (perf) {
                    moveToProto(pick(() => perf.timing), "PerformanceTiming", ["connectEnd", "connectStart", "domComplete", "domContentLoadedEventEnd",
                        "domContentLoadedEventStart", "domInteractive", "domLoading", "domainLookupEnd", "domainLookupStart", "fetchStart", "loadEventEnd",
                        "loadEventStart", "msFirstPaint", "navigationStart", "redirectEnd", "redirectStart", "requestStart", "responseEnd", "responseStart",
                        "unloadEventEnd", "unloadEventStart"]);
                    moveToProto(pick(() => perf.navigation), "PerformanceNavigation", ["redirectCount", "type"]);
                    moveToProto(perf, "Performance", ["navigation", ...(mode >= 10 ? ["now"] : []), "timing"]);
                    /* The JSON forms of Windows 11, mode 11: the timing in the order of its interface */
                    const jsonForm = (self, members) => {
                        const stored = movedMembers.get(self);
                        if (!stored)
                            throw new g.TypeError("Invalid calling object");
                        const result = {};
                        for (const member of members) {
                            const value = stored[member] && stored[member].value;
                            result[member] = value && typeof value === "object" && typeof value.toJSON === "function" ? value.toJSON() : value;
                        }
                        return result;
                    };
                    for (const [name, members] of [
                        ["PerformanceTiming", ["navigationStart", "unloadEventStart", "unloadEventEnd", "redirectStart", "redirectEnd", "fetchStart",
                                               "domainLookupStart", "domainLookupEnd", "connectStart", "connectEnd", "requestStart", "responseStart",
                                               "responseEnd", "domLoading", "domInteractive", "domContentLoadedEventStart", "domContentLoadedEventEnd",
                                               "domComplete", "loadEventStart", "loadEventEnd", "msFirstPaint"]],
                        ["PerformanceNavigation", ["redirectCount", "type"]],
                        ["Performance", ["timing", "navigation"]]]) {
                        const proto = typeof engineClass(name) === "function" ? engineClass(name).prototype : null;
                        if (proto)
                            Object.defineProperty(proto, "toJSON", { configurable: true, writable: true, enumerable: true, value: { toJSON() { return jsonForm(this, members); } }.toJSON });
                    }
                }
                const memberStore = new WeakMap();
                const storedMembers = (name, names) => {
                    const ctor = ownClass(name);
                    const proto = typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object" ? ctor.prototype : null;
                    if (!proto)
                        return;
                    for (const key of names)
                        if (!Object.prototype.hasOwnProperty.call(proto, key))
                            Object.defineProperty(proto, key, { configurable: true, enumerable: true,
                                get() { const m = memberStore.get(this); return m && Object.prototype.hasOwnProperty.call(m, key) ? m[key] : undefined; },
                                set(v) { let m = memberStore.get(this); if (!m) memberStore.set(this, m = {}); m[key] = v; } });
                };
                storedMembers("XMLHttpRequest", ["onload", "onreadystatechange", "ontimeout", "readyState", "responseBody", "responseText", "responseXML",
                    "status", "statusText", "timeout", ...(mode >= 10 ? ["onabort", "onerror", "onloadend", "onloadstart", "onprogress", "upload", "withCredentials"] : [])]);
                if (mode < 11 && typeof g.XDomainRequest === "function")
                    storedMembers("XDomainRequest", ["onerror", "onload", "onprogress", "ontimeout", "responseText", "timeout"]);
                const xhrProto = typeof g.XMLHttpRequest === "function" ? g.XMLHttpRequest.prototype : null;
                if (xhrProto) {
                    for (const key of mode < 10 ? ["response", "responseType", "overrideMimeType"] : mode < 11 ? ["overrideMimeType"] : [])
                        delete xhrProto[key];
                }
                const IE_STYLE_PROTOS = [["CSSStyleDeclaration", null, [["alignContent", 11], ["alignItems", 11], ["alignSelf", 11], "alignmentBaseline", ["animation", 10], ["animationDelay", 10], ["animationDirection", 10], ["animationDuration", 10], ["animationFillMode", 10], ["animationIterationCount", 10], ["animationName", 10], ["animationPlayState", 10], ["animationTimingFunction", 10], ["backfaceVisibility", 10], "background", "backgroundAttachment", "backgroundClip", "backgroundColor", "backgroundImage", "backgroundOrigin", "backgroundPosition", "backgroundRepeat", "backgroundSize", "baselineShift", "border", "borderBottom", "borderBottomColor", "borderBottomLeftRadius", "borderBottomRightRadius", "borderBottomStyle", "borderBottomWidth", "borderCollapse", "borderColor", ["borderImage", 11], ["borderImageOutset", 11], ["borderImageRepeat", 11], ["borderImageSlice", 11], ["borderImageSource", 11], ["borderImageWidth", 11], "borderLeft", "borderLeftColor", "borderLeftStyle", "borderLeftWidth", "borderRadius", "borderRight", "borderRightColor", "borderRightStyle", "borderRightWidth", "borderSpacing", "borderStyle", "borderTop", "borderTopColor", "borderTopLeftRadius", "borderTopRightRadius", "borderTopStyle", "borderTopWidth", "borderWidth", "bottom", "boxShadow", "boxSizing", ["breakAfter", 10], ["breakBefore", 10], ["breakInside", 10], "captionSide", "clear", "clip", "clipPath", "clipRule", "color", ["colorInterpolationFilters", 10], ["columnCount", 10], ["columnFill", 10], ["columnGap", 10], ["columnRule", 10], ["columnRuleColor", 10], ["columnRuleStyle", 10], ["columnRuleWidth", 10], ["columnSpan", 10], ["columnWidth", 10], ["columns", 10], "content", "counterIncrement", "counterReset", "cssFloat", "cssText", "cursor", "direction", "display", "dominantBaseline", "emptyCells", ["enableBackground", 10], "fill", "fillOpacity", "fillRule", ["filter", 10], ["flex", 11], ["flexBasis", 11], ["flexDirection", 11], ["flexFlow", 11], ["flexGrow", 11], ["flexShrink", 11], ["flexWrap", 11], ["floodColor", 10], ["floodOpacity", 10], "font", "fontFamily", ["fontFeatureSettings", 10], "fontSize", "fontSizeAdjust", "fontStretch", "fontStyle", "fontVariant", "fontWeight", "getPropertyPriority", "getPropertyValue", "glyphOrientationHorizontal", "glyphOrientationVertical", "height", "item", ["justifyContent", 11], "kerning", "left", "length", "letterSpacing", ["lightingColor", 10], "lineHeight", "listStyle", "listStyleImage", "listStylePosition", "listStyleType", "margin", "marginBottom", "marginLeft", "marginRight", "marginTop", "marker", "markerEnd", "markerMid", "markerStart", "mask", "maxHeight", "maxWidth", "minHeight", "minWidth", ["msAnimation", 10], ["msAnimationDelay", 10], ["msAnimationDirection", 10], ["msAnimationDuration", 10], ["msAnimationFillMode", 10], ["msAnimationIterationCount", 10], ["msAnimationName", 10], ["msAnimationPlayState", 10], ["msAnimationTimingFunction", 10], ["msBackfaceVisibility", 10], ["msContentZoomChaining", 10], ["msContentZoomLimit", 10], ["msContentZoomLimitMax", 10], ["msContentZoomLimitMin", 10], ["msContentZoomSnap", 10], ["msContentZoomSnapPoints", 10], ["msContentZoomSnapType", 10], ["msContentZooming", 10], ["msFlex", 10], ["msFlexAlign", 10], ["msFlexDirection", 10], ["msFlexFlow", 10], ["msFlexItemAlign", 10], ["msFlexLinePack", 10], ["msFlexNegative", 10], ["msFlexOrder", 10], ["msFlexPack", 10], ["msFlexPositive", 10], ["msFlexPreferredSize", 10], ["msFlexWrap", 10], ["msFlowFrom", 10], ["msFlowInto", 10], ["msFontFeatureSettings", 10], ["msGridColumn", 10], ["msGridColumnAlign", 10], ["msGridColumnSpan", 10], ["msGridColumns", 10], ["msGridRow", 10], ["msGridRowAlign", 10], ["msGridRowSpan", 10], ["msGridRows", 10], ["msHighContrastAdjust", 10], ["msHyphenateLimitChars", 10], ["msHyphenateLimitLines", 10], ["msHyphenateLimitZone", 10], ["msHyphens", 10], ["msImeAlign", 11], ["msOverflowStyle", 10], ["msPerspective", 10], ["msPerspectiveOrigin", 10], ["msScrollChaining", 10], ["msScrollLimit", 10], ["msScrollLimitXMax", 10], ["msScrollLimitXMin", 10], ["msScrollLimitYMax", 10], ["msScrollLimitYMin", 10], ["msScrollRails", 10], ["msScrollSnapPointsX", 10], ["msScrollSnapPointsY", 10], ["msScrollSnapType", 10], ["msScrollSnapX", 10], ["msScrollSnapY", 10], ["msScrollTranslation", 10], ["msTextCombineHorizontal", 11], ["msTextSizeAdjust", 11], ["msTouchAction", 10], ["msTouchSelect", 10], "msTransform", "msTransformOrigin", ["msTransformStyle", 10], ["msTransition", 10], ["msTransitionDelay", 10], ["msTransitionDuration", 10], ["msTransitionProperty", 10], ["msTransitionTimingFunction", 10], ["msUserSelect", 10], ["msWrapFlow", 10], ["msWrapMargin", 10], ["msWrapThrough", 10], "opacity", ["order", 11], "orphans", "outline", "outlineColor", "outlineStyle", "outlineWidth", "overflow", "overflowX", "overflowY", "padding", "paddingBottom", "paddingLeft", "paddingRight", "paddingTop", "pageBreakAfter", "pageBreakBefore", "pageBreakInside", "parentRule", ["perspective", 10], ["perspectiveOrigin", 10], "pointerEvents", "position", "quotes", "removeProperty", "right", "rubyAlign", "rubyOverhang", "rubyPosition", "setProperty", "stopColor", "stopOpacity", "stroke", "strokeDasharray", "strokeDashoffset", "strokeLinecap", "strokeLinejoin", "strokeMiterlimit", "strokeOpacity", "strokeWidth", "tableLayout", "textAlign", "textAlignLast", "textAnchor", "textDecoration", "textIndent", "textJustify", "textOverflow", ["textShadow", 10], "textTransform", "textUnderlinePosition", "top", ["touchAction", 11], ["transform", 10], ["transformOrigin", 10], ["transformStyle", 10], ["transition", 10], ["transitionDelay", 10], ["transitionDuration", 10], ["transitionProperty", 10], ["transitionTimingFunction", 10], "unicodeBidi", "verticalAlign", "visibility", "whiteSpace", "widows", "width", "wordBreak", "wordSpacing", "wordWrap", "zIndex"]],
                    ["MSCSSProperties", "CSSStyleDeclaration", ["accelerator", "backgroundPositionX", "backgroundPositionY", ["behavior", 9, 10], ["filter", 9, 9], "getAttribute", "imeMode", "layoutFlow", "layoutGrid", "layoutGridChar", "layoutGridLine", "layoutGridMode", "layoutGridType", "lineBreak", "msBlockProgression", "msInterpolationMode", "removeAttribute", "scrollbar3dLightColor", "scrollbarArrowColor", "scrollbarBaseColor", "scrollbarDarkShadowColor", "scrollbarFaceColor", "scrollbarHighlightColor", "scrollbarShadowColor", "scrollbarTrackColor", "setAttribute", "styleFloat", "textAutospace", "textJustifyTrim", "textKashida", "textKashidaSpace", "writingMode", "zoom"]],
                    ["MSStyleCSSProperties", "MSCSSProperties", ["pixelBottom", "pixelHeight", "pixelLeft", "pixelRight", "pixelTop", "pixelWidth", "posBottom", "posHeight", "posLeft", "posRight", "posTop", "posWidth", "textDecorationBlink", "textDecorationLineThrough", "textDecorationNone", "textDecorationOverline", "textDecorationUnderline"]],
                    ["MSCurrentStyleCSSProperties", "MSCSSProperties", ["blockDirection", "clipBottom", "clipLeft", "clipRight", "clipTop", "hasLayout"]]];
                const ieForwardMembers = (name, parentName, members, sample) => {
                    const ctor = ownClass(name);
                    const proto = typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object" ? ctor.prototype : null;
                    if (!proto)
                        return;
                    const parent = parentName && Object.prototype.hasOwnProperty.call(g, parentName) && typeof g[parentName] === "function" ? g[parentName].prototype : null;
                    if (parent && Object.getPrototypeOf(proto) === Object.prototype && !Object.prototype.isPrototypeOf.call(proto, parent))
                        Object.setPrototypeOf(proto, parent);
                    const foreign = self => self !== null && (typeof self === "object" || typeof self === "function") && !Object.prototype.isPrototypeOf.call(proto, self) && self !== proto;
                    for (const m of members) {
                        if (typeof m !== "string" && (mode < m[1] || (m.length > 2 && mode > m[2])))
                            continue;
                        const key = typeof m === "string" ? m : m[0];
                        if (Object.prototype.hasOwnProperty.call(proto, key))
                            continue;
                        if (sample && typeof pick(() => sample[key]) === "function")
                            Object.defineProperty(proto, key, { configurable: true, writable: true, enumerable: true, value: { [key](...args) {
                                if (!foreign(this))
                                    throw new g.TypeError("Invalid calling object");
                                return Reflect.get(this, key).apply(this, args);
                            } }[key] });
                        else
                            Object.defineProperty(proto, key, { configurable: true, enumerable: true,
                                get: Object.getOwnPropertyDescriptor({ get [key]() {
                                    if (!foreign(this))
                                        throw new g.TypeError("Invalid calling object");
                                    return Reflect.get(this, key);
                                } }, key).get,
                                set: Object.getOwnPropertyDescriptor({ set [key](v) {
                                    if (!foreign(this))
                                        throw new g.TypeError("Invalid calling object");
                                    Reflect.set(this, key, v);
                                } }, key).set });
                    }
                };
                const styleSample = pick(() => document.createElement("div").style);
                for (const [name, parentName, members] of IE_STYLE_PROTOS)
                    ieForwardMembers(name, parentName, members, styleSample);
                const IE_EVENT_PROTOS = [
                    ["Event", ["AT_TARGET", "BUBBLING_PHASE", "CAPTURING_PHASE", "bubbles", "cancelBubble", "cancelable", "currentTarget", "defaultPrevented", "eventPhase", "initEvent", "isTrusted", "preventDefault", "srcElement", "stopImmediatePropagation", "stopPropagation", "target", "timeStamp", "type"]],
                    ["UIEvent", ["detail", "initUIEvent", "view"]],
                    ["MouseEvent", ["altKey", "button", "buttons", "clientX", "clientY", "ctrlKey", "fromElement", "getModifierState", "initMouseEvent", "layerX", "layerY", "metaKey", "offsetX", "offsetY", "pageX", "pageY", "relatedTarget", "screenX", "screenY", "shiftKey", "toElement", "which", "x", "y"]],
                    ["KeyboardEvent", ["DOM_KEY_LOCATION_JOYSTICK", "DOM_KEY_LOCATION_LEFT", "DOM_KEY_LOCATION_MOBILE", "DOM_KEY_LOCATION_NUMPAD", "DOM_KEY_LOCATION_RIGHT", "DOM_KEY_LOCATION_STANDARD", "altKey", "char", "charCode", "ctrlKey", "getModifierState", "initKeyboardEvent", "key", "keyCode", "locale", "location", "metaKey", "repeat", "shiftKey", "which"]],
                    ["CustomEvent", ["detail", "initCustomEvent"]],
                    ["MessageEvent", ["data", "initMessageEvent", "origin", ["ports", 10], "source"]],
                    ["StorageEvent", ["initStorageEvent", "key", "newValue", "oldValue", "storageArea", "url"]],
                    ["ProgressEvent", ["initProgressEvent", "lengthComputable", "loaded", "total"]],
                    ["PageTransitionEvent", ["persisted"]]];
                const ieWrapTargets = new WeakMap(), ieWrappers = new WeakMap(), ieWrapKinds = new Map();
                const ieUnwrap = v => v !== null && typeof v === "object" && ieWrapTargets.has(v) ? ieWrapTargets.get(v) : v;
                const ieWrapProto = name => {
                    const ctor = ownClass(name);
                    return typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object" ? ctor.prototype : null;
                };
                const ieWrap = (v, kind) => {
                    if (v === null || typeof v !== "object" || ieWrapTargets.has(v))
                        return v;
                    const raw = Object.getPrototypeOf(v);
                    kind = kind || ieWrapKinds.get(raw);
                    if (!kind)
                        return v;
                    if (ieWrappers.has(v))
                        return ieWrappers.get(v);
                    let wrapper = null;
                    if (kind === "sheet" || kind === "rule") {
                        const proto = ieWrapProto(kind === "sheet" ? "CSSStyleSheet" : "selectorText" in v ? "CSSStyleRule" : "CSSRule");
                        if (!proto)
                            return v;
                        wrapper = Object.create(proto);
                    } else if (kind === "list" || kind === "sheetlist") {
                        const proto = ieWrapProto(kind === "list" ? "MSCSSRuleList" : "StyleSheetList");
                        if (!proto)
                            return v;
                        const index = k => typeof k === "string" && /^(0|[1-9][0-9]*)$/.test(k) && +k < v.length;
                        const item = i => {
                            const raw = v[i];
                            if (!raw || kind === "list" || !pageSheetOf)
                                return ieWrap(raw, kind === "list" ? "rule" : "sheet");
                            const node = raw.nodeType === 1 ? raw : sheetOwner(ieWrapTargets.get(raw) || raw);
                            return node && node.nodeType === 1 ? pageSheetOf(node) : ieWrap(raw, "sheet");
                        };
                        const methods = { item(i) {
                            const found = item(Math.trunc(+i) || 0) ?? null;
                            if (found === null && kind === "list")
                                reflectFail(0x80070057);
                            return found;
                        } };
                        const own = (t, k) => Object.prototype.hasOwnProperty.call(t, k);
                        wrapper = new Proxy({}, {
                            get: (t, k, receiver) => own(t, k) ? Reflect.get(t, k, receiver) : k === "length" ? v.length : index(k) ? item(+k) : k === "item" ? methods.item
                                : k === Symbol.iterator ? function* () { for (let i = 0; i < v.length; i++) yield item(i); } : Reflect.get(proto, k, receiver),
                            has: (t, k) => own(t, k) || k === "length" || k === "item" || index(k) || k in proto,
                            ownKeys: t => [...new Set([...Array.from({ length: v.length }, (_, i) => String(i)), ...Reflect.ownKeys(t), "length"])],
                            getOwnPropertyDescriptor: (t, k) => own(t, k) ? Reflect.getOwnPropertyDescriptor(t, k)
                                : index(k) ? { configurable: true, enumerable: true, writable: true, value: item(+k) }
                                : k === "length" ? { configurable: true, enumerable: false, writable: false, value: v.length } : undefined,
                            defineProperty: (t, k, d) => Reflect.defineProperty(t, k, d),
                            deleteProperty: (t, k) => Reflect.deleteProperty(t, k),
                            getPrototypeOf: () => proto,
                            set: (t, k, value, receiver) => own(t, k) ? Reflect.set(t, k, value) : true,
                        });
                    }
                    if (!wrapper)
                        return v;
                    if (kind !== "sheetlist")
                        ieWrapKinds.set(raw, kind);
                    ieWrapTargets.set(wrapper, v);
                    ieWrappers.set(v, wrapper);
                    return wrapper;
                };
                /* One object for the sheet, the styleSheet and the item of document.styleSheets, as IE has one */
                const rawSheetGetters = {}, rawSheets = { list: null };
                const IE_SHADOW_OPTS = {
                    methods: /^(init[A-Za-z]*Event|getModifierState|preventDefault|stopPropagation|stopImmediatePropagation|addImport|addPageRule|addRule|deleteRule|insertRule|removeImport|removeRule|serializeToString)$/,
                    target: self => ieWrapTargets.get(self),
                    wrap: (name, value) => ieWrap(value, name === "rules" || name === "cssRules" ? "list" : null),
                    unwrap: ieUnwrap,
                };
                const ieShadowMembers = (name, members) => {
                    const ctor = ownClass(name);
                    if (typeof ctor === "function")
                        ieCopyMissing(ctor.prototype, members, mode, [], IE_SHADOW_OPTS);
                };
                for (const [name, members] of IE_EVENT_PROTOS)
                    ieShadowMembers(name, members);
                {
                    let owner = document;
                    while (owner && !Object.prototype.hasOwnProperty.call(owner, "styleSheets"))
                        owner = Object.getPrototypeOf(owner);
                    const d = owner && Object.getOwnPropertyDescriptor(owner, "styleSheets");
                    if (d && d.get && d.configurable && !d.get.__lntIeSheets) {
                        const sheetsGet = d.get;
                        rawSheets.list = sheetsGet;
                        const wrapped = Object.getOwnPropertyDescriptor({ get styleSheets() { return ieWrap(sheetsGet.call(this), "sheetlist"); } }, "styleSheets").get;
                        Object.defineProperty(wrapped, "__lntIeSheets", { value: true });
                        Object.defineProperty(owner, "styleSheets", { configurable: true, enumerable: d.enumerable, get: wrapped, set: d.set });
                    }
                }
                for (const tag of ["style", "link"]) {
                    let owner = pick(() => document.createElement(tag));
                    while (owner && !Object.prototype.hasOwnProperty.call(owner, "sheet"))
                        owner = Object.getPrototypeOf(owner);
                    const d = owner && Object.getOwnPropertyDescriptor(owner, "sheet");
                    /* A link that is a style sheet has a sheet also without a file (measured on Windows 11 on 2026-12-13) */
                    if (!owner)
                        owner = tag === "link" ? pick(() => Object.getPrototypeOf(document.createElement("link"))) : null;
                    if (!owner || (d && (!d.get || !d.configurable || d.get.__lntIeSheet)))
                        continue;
                    const sheetGet = d && d.get;
                    if (sheetGet)
                        rawSheetGetters[tag] = sheetGet;
                    const wrapped = Object.getOwnPropertyDescriptor({ get sheet() {
                        const linked = sheetGet ? sheetGet.call(this) : (this.rel !== undefined && /stylesheet/i.test(this.rel));
                        return linked ? pageSheetOf(this) : null;
                    } }, "sheet").get;
                    Object.defineProperty(wrapped, "__lntIeSheet", { value: true });
                    Object.defineProperty(owner, "sheet", { configurable: true, enumerable: d ? d.enumerable : true, get: wrapped, set: d ? d.set : undefined });
                }
                if (typeof engineClass("Event") === "function" && engineClass("Event").prototype && Object.prototype.hasOwnProperty.call(engineClass("Event").prototype, "composedPath"))
                    delete g.Event.prototype.composedPath;
                for (const [name, parentName] of [["CSSStyleSheet", "StyleSheet"], ["CSSStyleRule", "CSSRule"]]) {
                    const ctor = ownClass(name), parent = ownClass(parentName);
                    if (typeof ctor === "function" && typeof parent === "function" && ctor.prototype && parent.prototype &&
                        Object.getPrototypeOf(ctor.prototype) === Object.prototype && Object.getPrototypeOf(parent.prototype) === Object.prototype)
                        Object.setPrototypeOf(ctor.prototype, parent.prototype);
                }
                for (const [name, members] of [["StyleSheet", ["disabled", "href", "media", "ownerNode", "parentStyleSheet", "title", "type"]], ["CSSStyleSheet", ["addImport", "addPageRule", "addRule", "cssRules", "cssText", "deleteRule", "href", "id", "imports", "insertRule", "isAlternate", "isPrefAlternate", "ownerRule", "owningElement", "pages", "readOnly", "removeImport", "removeRule", "rules"]], ["CSSStyleRule", ["readOnly", "selectorText", "style"]], ["XMLSerializer", ["serializeToString"]]])
                    ieShadowMembers(name, members);
                /* linkedom has no sheet for a detached element or a link outside the document: the bridge's sheet stands in */
                rawSheetOf = el => {
                    let raw = null;
                    try {
                        if (el && el.nodeType === 1) {
                            if (el.isConnected && rawSheets.list) {
                                const list = rawSheets.list.call(el.ownerDocument || g.document);
                                for (let i = 0; list && i < list.length; i++)
                                    if (list[i] && list[i].ownerNode === el) {
                                        raw = list[i];
                                        break;
                                    }
                            }
                            if (!raw && rawSheetGetters[el.localName])
                                raw = rawSheetGetters[el.localName].call(el);
                        }
                    } catch (e) {}
                    return raw;
                };
                pageSheetOf = el => {
                    const raw = rawSheetOf(el);
                    if (raw) {
                        pageSheetOwners.set(raw, el);
                        watchSheet(raw);
                    }
                    return ieWrap(raw || sheetOf(el), "sheet");
                };
                /* Members of IE that the sheet of linkedom lacks come from the bridge's sheet of the element */
                {
                    const sheetProto = ieWrapProto("CSSStyleSheet");
                    const bridgeOf = self => {
                        const raw = ieWrapTargets.get(self);
                        const el = pageSheetOwners.get(raw) || sheetOwner(raw) || (raw && raw.ownerNode && raw.ownerNode.nodeType === 1 ? raw.ownerNode : null);
                        return el ? sheetOf(el) : null;
                    };
                    const insert = (self, text, at) => {
                        const raw = ieWrapTargets.get(self);
                        if (!raw)
                            throw new g.TypeError("Invalid calling object");
                        if (!(at >= 0 && at <= raw.cssRules.length))
                            throw newDomException(1);
                        return raw.insertRule(text, at);
                    };
                    Object.defineProperties(sheetProto, {
                        insertRule: { configurable: true, enumerable: true, writable: true, value: { insertRule(rule, index = 0) {
                            return insert(this, String(rule), Math.trunc(+index) || 0);
                        } }.insertRule },
                        addRule: { configurable: true, enumerable: true, writable: true, value: { addRule(selector, style, index = -1) {
                            const count = (ieWrapTargets.get(this) || { cssRules: [] }).cssRules.length, at = Math.trunc(+index) || 0;
                            if (selector === undefined || selector === null || String(selector) === "" || style === undefined || style === null || String(style) === "")
                                reflectFail(0x80070057);
                            return insert(this, selector + " { " + style + " }", at < 0 || at > count ? count : at);
                        } }.addRule },
                    });
                    for (const name of ["owningElement", "imports", "id", "cssText", "readOnly"])
                        try { Object.defineProperty(sheetProto, name, { configurable: true, enumerable: true,
                            get() { const bridge = bridgeOf(this); return bridge ? bridge[name] : undefined; },
                            set(v) { const bridge = bridgeOf(this); if (bridge) bridge[name] = v; } }); } catch (e) {}
                }
                const evProto = name => {
                    const ctor = ownClass(name);
                    return typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object" ? ctor.prototype : null;
                };
                const baseEvent = evProto("Event");
                const reparent = (name, base) => {
                    const proto = evProto(name);
                    if (proto && base && proto !== base && Object.getPrototypeOf(proto) !== base && !Object.prototype.isPrototypeOf.call(proto, base) &&
                        (Object.getPrototypeOf(proto) === Object.prototype || Object.getPrototypeOf(proto) === baseEvent))
                        Object.setPrototypeOf(proto, base);
                };
                reparent("UIEvent", baseEvent);
                if (baseEvent && evProto("UIEvent") && Object.prototype.isPrototypeOf.call(baseEvent, evProto("UIEvent")))
                    for (const name of ["MouseEvent", "KeyboardEvent"])
                        reparent(name, evProto("UIEvent"));
                const createdEvent = document.createEvent;
                if (baseEvent && typeof createdEvent === "function")
                    Object.defineProperty(document, "createEvent", { configurable: true, writable: true, value: function (name) {
                        const event = createdEvent.call(this, name);
                        const kind = { event: "Event", events: "Event", htmlevents: "Event", uievent: "UIEvent", uievents: "UIEvent",
                                       mouseevent: "MouseEvent", mouseevents: "MouseEvent", keyboardevent: "KeyboardEvent",
                                       storageevent: "StorageEvent", progressevent: "ProgressEvent", customevent: "CustomEvent",
                                       pagetransitionevent: "PageTransitionEvent" }[String(name).toLowerCase()];
                        const proto = kind ? evProto(kind) : null;
                        if (proto && event && typeof event === "object" && Object.getPrototypeOf(event) !== proto &&
                            Object.prototype.isPrototypeOf.call(baseEvent, event) && (proto === baseEvent || Object.prototype.isPrototypeOf.call(baseEvent, proto)))
                            Object.setPrototypeOf(event, proto);
                        return event;
                    } });
                ieShapeInterfaces(mode);
            }
            delete g["__core-js_shared__"];
            if (!Object.prototype.hasOwnProperty.call(g, "closed"))
                Object.defineProperty(g, "closed", { configurable: true, enumerable: true, get: () => false });
            if (mode >= 9 && typeof engineClass("Window") === "function" && engineClass("Window").prototype && Object.getPrototypeOf(g) !== engineClass("Window").prototype) {
                const windowProto = g.Window.prototype;
                for (const name of Object.getOwnPropertyNames(g))
                    if (WINDOW_PROTO_MEMBERS.includes(name) || /^on[a-z]+$/.test(name)) {
                        Object.defineProperty(windowProto, name, Object.getOwnPropertyDescriptor(g, name));
                        delete g[name];
                    }
                let current;
                Object.defineProperty(windowProto, "event", { configurable: true, enumerable: true, get: () => current, set: event => { current = event; } });
                Object.setPrototypeOf(windowProto, Object.getPrototypeOf(g));
                Object.setPrototypeOf(g, windowProto);
            }
            if (mode >= 9) {
                let owner = document;
                while (owner && !Object.prototype.hasOwnProperty.call(owner, "createElement"))
                    owner = Object.getPrototypeOf(owner);
                const createDesc = owner && Object.getOwnPropertyDescriptor(owner, "createElement");
                if (createDesc && typeof createDesc.value === "function" && createDesc.configurable && !thisCheckedCreates.has(createDesc.value)) {
                    const plainCreate = createDesc.value;
                    const checked = function createElement(tag, ...rest) {
                        if (new.target || !this || this.nodeType !== 9)
                            reflectFail(0x8000ffff);
                        if (arguments.length === 0) {
                            const error = new g.Error("Argument not optional");
                            errorNumbers.set(error, 0x8000ffff | 0);
                            throw error;
                        }
                        return plainCreate.call(this, tag, ...rest);
                    };
                    for (const key of Reflect.ownKeys(checked))
                        if (!Object.prototype.hasOwnProperty.call(plainCreate, key))
                            delete checked[key];
                    for (const key of Reflect.ownKeys(plainCreate))
                        Object.defineProperty(checked, key, Object.getOwnPropertyDescriptor(plainCreate, key));
                    Object.setPrototypeOf(checked, Object.getPrototypeOf(plainCreate));
                    thisCheckedCreates.add(checked);
                    Object.defineProperty(owner, "createElement", { configurable: true, enumerable: createDesc.enumerable, writable: createDesc.writable, value: checked });
                }
                const objectFormProtos = new Set(), elementProto = g.Element && g.Element.prototype, objectForm = Object.prototype.toString;
                const samples = [document.createTextNode(""), document.createComment(""), document.createAttribute("x"), document.doctype, document,
                                 ...["script", "style", "textarea", "title"].map(tag => document.createElement(tag))];
                for (const type of ["text/xml", "image/svg+xml", "application/xhtml+xml"])
                    try { samples.push(new g.DOMParser().parseFromString("<a/>", type)); } catch (e) {}
                for (const sample of samples)
                    for (let p = sample ? Object.getPrototypeOf(sample) : null; p && p !== Object.prototype && p !== Array.prototype; p = Object.getPrototypeOf(p))
                        if (Object.prototype.hasOwnProperty.call(p, "toString") && !objectFormProtos.has(p) && p !== elementProto && !(g.Node && p === g.Node.prototype))
                            objectFormProtos.add(p);
                for (const p of objectFormProtos) {
                    const desc = Object.getOwnPropertyDescriptor(p, "toString"), orig = desc.value;
                    if (typeof orig !== "function" || !desc.configurable)
                        continue;
                    Object.defineProperty(p, "toString", { configurable: true, enumerable: desc.enumerable, writable: desc.writable, value: { toString(...args) {
                        if (elementProto && Object.prototype.hasOwnProperty.call(elementProto, "toString"))
                            return orig.apply(this, args);
                        return objectForm.call(this);
                    } }.toString });
                }
                if (g.NodeList && g.NodeList.prototype && !Object.prototype.hasOwnProperty.call(g.NodeList.prototype, "toString"))
                    Object.defineProperty(g.NodeList.prototype, "toString", { configurable: true, enumerable: false, writable: true,
                        value: { toString() { return objectForm.call(this); } }.toString });
                Object.defineProperty(g, Symbol.toStringTag, { configurable: true, enumerable: false, writable: false, value: "Window" });
                if (typeof engineClass("Window") === "function" && engineClass("Window").prototype && !Object.prototype.hasOwnProperty.call(engineClass("Window").prototype, "toString"))
                    Object.defineProperty(g.Window.prototype, "toString", { configurable: true, enumerable: false, writable: true,
                        value: { toString() { return "[object Window]"; } }.toString });
            }
            try { Object.defineProperty(document, "compatMode", { configurable: true, get: () => mode > 5 ? "CSS1Compat" : "BackCompat" }); } catch (e) {}
            if (mode < 9) {
                const deleteHook = (o, key) => {
                    if (o === g || mode < 8)
                        throw scriptError(g.TypeError, 0x1bd);
                    if (!(key in o))
                        throw scriptError(g.TypeError, 0x1b6);
                };
                N.deleteHook(g, deleteHook);
                if (g.Element)
                    N.deleteHook(g.Element.prototype, deleteHook);
            }
            N.state("started");
            parsing = true;
            g.__lntPlugins(document);
            if (mode >= 9 && g.Element && ieHiddenLayers.has(g.Element.prototype))
                ieHideExtras(g.HTMLElement && g.HTMLElement.prototype, ieMembers("HTMLElement", mode), mode, ieHiddenLayers.get(g.Element.prototype));
            if (mode >= 9) {
                ieCopyAll(mode);
                ieCompatMembers(mode);
                ieLiftExtras(mode);
                ieLeafExtras(mode);
                ieNamespaceMethods();
                ieMissingMembers(mode);
                // the exposure of the window members above brings the crypto of the engine back: no crypto on the window
                delete g.crypto;
                if (g.crypto !== undefined)
                    Object.defineProperty(engineClass("Window").prototype, "crypto", { configurable: true, enumerable: false, writable: true, value: undefined });
                ieLinkConstructors(mode);
                ieAdoptHosts();
                installPageDom(mode, g.Element && ieHiddenLayers.get(g.Element.prototype));
                installPageEvents();
            }
            installHasFeature();
            if (mode >= 11 && g.Screen && g.Screen.prototype && g.screen)
                /* the members of the screen are accessors of Screen.prototype there (Wine's es5 screen) */
                for (const name of ["width", "height", "availWidth", "availHeight", "colorDepth", "pixelDepth"]) {
                    const value = g.screen[name];
                    Object.defineProperty(g.Screen.prototype, name, { configurable: true, enumerable: true, get: () => value });
                    delete g.screen[name];
                }
            if (mode < 9)
                installHostMethods();
            else {
                fragmentClone();
                interfaceObjects();
            }
        };
        g.__lntRunScripts = () => {
            if (browserPage) {
                installBrowserObjects();
                N.state("started");
                parsing = true;
            } else
                installDocumentMode();
            N.limitScripts();
            const parserList = [...document.querySelectorAll("script")], afterParse = [];
            for (const script of parserList)
                parserScripts.add(script);
            if (browserPage)
                fetchAhead(parserList);
            for (const script of parserList) {
                if (ranScripts.has(script) || !script.isConnected)
                    continue;
                const hidden = [];
                for (let node = script; node.parentNode && node.parentNode.nodeType === 1; node = node.parentNode) {
                    const rest = [];
                    for (let next = node.nextSibling; next; next = next.nextSibling)
                        rest.push(next);
                    for (const next of rest)
                        node.parentNode.removeChild(next);
                    hidden.push([node.parentNode, rest]);
                }
                try { runScript(script, afterParse); }
                finally {
                    for (const [parent, rest] of hidden)
                        for (const next of rest)
                            parent.appendChild(next);
                }
                while (deferredScripts.length) {
                    const pending = deferredScripts.shift();
                    try { runScript(pending); }
                    catch (e) { N.report("script: " + e); }
                }
            }
            current = null;
            parsing = false;
            scriptsStarted = true;
            for (const { script, code, name } of afterParse) {
                scriptStates.set(script, "interactive");
                try { executeText(script, code, name); }
                finally { completeScript(script, false); }
            }
            bindScripts();
        };
        return true;
    };

    const pairs = (form, submitter) => {
        const result = [];
        for (const el of form.querySelectorAll("input,select,textarea,button")) {
            const name = el.getAttribute("name");
            if (!name || el.disabled || el.hasAttribute("disabled"))
                continue;
            const tag = el.localName, type = (el.getAttribute("type") || (tag === "button" ? "submit" : "text")).toLowerCase();
            if (tag === "button" || type === "submit" || type === "button" || type === "reset" || type === "image") {
                if (el === submitter && (type === "submit" || type === "image")) {
                    if (type === "image") { result.push([name + ".x", "0"], [name + ".y", "0"]); }
                    else result.push([name, el.getAttribute("value") || ""]);
                }
                continue;
            }
            if (type === "checkbox" || type === "radio") { if (el.checked) result.push([name, el.getAttribute("value") ?? "on"]); continue; }
            if (type === "file") continue;
            if (tag === "select") {
                const options = [...el.querySelectorAll("option")];
                const chosen = options.filter(o => o.selected || o.hasAttribute("selected"));
                for (const o of (chosen.length ? chosen : options.slice(0, 1))) result.push([name, o.getAttribute("value") ?? o.textContent]);
                continue;
            }
            result.push([name, tag === "textarea" ? el.value ?? el.textContent : (el.value ?? el.getAttribute("value") ?? "")]);
        }
        return result;
    };

    const send = (form, submitter) => {
        const method = ((submitter && submitter.getAttribute("formmethod")) || form.getAttribute("method") || "get").toLowerCase();
        const action = resolve((submitter && submitter.getAttribute("formaction")) || form.getAttribute("action") || pageUrl.href);
        const body = new URLSearchParams(pairs(form, submitter)).toString();
        if (!action)
            return;
        if (method === "post")
            go(action, "POST", body, "application/x-www-form-urlencoded");
        else
            go(action.replace(/[?#].*$/, "") + "?" + body);
    };

    const submitForm = (form, submitter) => {
        const novalidate = form.hasAttribute("novalidate") || (submitter && submitter.hasAttribute("formnovalidate"));
        if (!novalidate && !form.checkValidity())
            return;
        const event = ieEvent("submit", {});
        try { Object.defineProperty(event, "submitter", { value: submitter }); } catch (e) {}
        if (dispatchIE(form, event))
            send(form, submitter);
    };

    const fire = (el, type) => dispatchIE(el, ieEvent(type, {}));

    const rawAttribute = (el, name) => (attributeGet || el.getAttribute).call(el, name);
    const rawSetAttribute = (el, name, v) => {
        (attributeSet || el.setAttribute).call(el, name, v);
        if (attributeSet)
            attributeLoads(el, name);
    };
    /* what a source set on an element loads, whichever way it was set */
    const attributeLoads = (el, name) => {
        if (String(name).toLowerCase() === "src" && imageElement(el))
            loadImage(el);
        else if (el.localName === "link" && String(name).toLowerCase() === "href")
            loadStylesheet(el);
    };
    const controlDefaults = new WeakMap();
    const controlDefault = el => controlDefaults.has(el) ? controlDefaults.get(el)
        : el.localName === "textarea" ? el.textContent : el.hasAttribute(el.localName === "option" ? "selected" : "checked");
    const keepDefaults = el => {
        for (const control of el.localName === "select" ? el.querySelectorAll("option") : [el])
            controlDefaults.set(control, controlDefault(control));
    };
    const keepDefaultsOn = (tag, name, owner) => {
        const proto = Object.getPrototypeOf(document.createElement(tag)), d = proto && Object.getOwnPropertyDescriptor(proto, name);
        if (d && d.set)
            Object.defineProperty(proto, name, { ...d, set(v) { keepDefaults(owner(this) || this); d.set.call(this, v); } });
    };
    const resetForm = form => {
        if (!fire(form, "reset"))
            return;
        for (const el of form.querySelectorAll("input,select,textarea")) {
            if (el.localName === "textarea")
                el.value = controlDefault(el);
            else if (el.localName === "select") {
                const options = [...el.querySelectorAll("option")], chosen = options.filter(controlDefault);
                if (!chosen.length && !el.hasAttribute("multiple") && options.length)
                    chosen.push(options[0]);
                for (const option of options)
                    option.selected = false;
                for (const option of chosen)
                    option.selected = true;
            } else {
                const type = (rawAttribute(el, "type") || "text").toLowerCase();
                if (browserPage) {
                    fieldTexts.delete(el);
                    fieldTicks.delete(el);
                } else if (type === "checkbox" || type === "radio")
                    el.checked = controlDefault(el);
                else if (!/^(button|file|hidden|image|reset|submit)$/.test(type))
                    el.value = rawAttribute(el, "value") ?? "";
            }
        }
    };

    const disabledControl = el => !!el && /^(button|input|select|textarea)$/.test(el.localName) &&
                                   (el.disabled === true || el.hasAttribute("disabled"));
    const activate = (target, fields) => {
        if (disabledControl(target.closest("button,input,select,textarea")))
            return;
        const act = target.closest("a[href],button,input,label,select,textarea,summary");
        const type = act && act.localName === "input" ? (act.getAttribute("type") || "text").toLowerCase() : "";
        let previous;
        if (act && (type === "checkbox" || type === "radio")) {
            if (act.disabled) return;
            previous = act.checked;
            act.checked = type === "checkbox" ? !previous : true;
        }
        const click = ieEvent("click", fields || {});
        if (!dispatchIE(target, click)) {
            if (previous !== undefined) act.checked = previous;
            return;
        }
        if (!act) return;
        if (type === "checkbox" || type === "radio") {
            if (type === "radio" && act.checked && act.name) {
                const scope = act.form || act.closest("form") || document;
                for (const other of scope.querySelectorAll('input[type="radio"]'))
                    if (other !== act && other.getAttribute("name") === act.getAttribute("name")) other.checked = false;
            }
            fire(act, "input");
            fire(act, "change");
            return;
        }
        if (browserPage && act.localName === "summary") {
            const details = act.parentNode;
            if (details && details.localName === "details" && details.querySelector("summary") === act)
                details.open = !details.open;
            return;
        }
        if (act.localName === "label") {
            const id = act.getAttribute("for");
            const control = id ? document.getElementById(id) : act.querySelector("input,select,textarea,button");
            if (control && !control.contains(target) && control !== target) activate(control);
            return;
        }
        if (act.localName === "a") {
            const href = act.getAttribute("href") || "";
            if (/^javascript:/i.test(href)) { try { (0, eval)(decodeURIComponent(href.slice(11))); } catch (e) { N.report("javascript: " + e); } }
            else if (href) {
                const file = act.hasAttribute("download") ? webTarget(href) : "";
                if (file && new URL(file).origin === pageUrl.origin)
                    N.save(file, rawAttribute(act, "download") || "");
                else
                    goIn(rawAttribute(act, "target") || "", href);
            }
            return;
        }
        const form = act.form || act.closest("form");
        const kind = act.localName === "button" ? (act.getAttribute("type") || "submit").toLowerCase() : type;
        if (form && !act.disabled && (kind === "submit" || kind === "image"))
            submitForm(form, act);
        else if (form && !act.disabled && kind === "reset")
            resetForm(form);
    };

    const lntIds = new WeakMap();
    /* the position that the last scroll event of a box reported */
    const boxScrolls = new WeakMap();
    let rendered = new Map();
    const find = id => rendered.get(String(id)) || null;
    const sync = fields => {
        for (const f of fields || []) {
            const el = find(f.id);
            if (!el) continue;
            if ("value" in f && el.value !== f.value) el.value = f.value;
            if ("index" in f && el.localName === "select") {
                keepDefaults(el);
                [...el.querySelectorAll("option")].forEach((o, i) => { o.selected = i === f.index; if (i === f.index) o.setAttribute("selected", ""); else o.removeAttribute("selected"); });
            }
        }
    };
    const keysOf = info => ({ shiftKey: !!(info.keys & 1), ctrlKey: !!(info.keys & 2), altKey: !!(info.keys & 4) });
    const mouseFields = (type, info, el, related) => {
        const legacy = quirks();
        const button = type === "click" || type === "dblclick" ? 0 : legacy ? info.button : ({ 1: 0, 2: 2, 4: 1 })[info.button] || 0;
        const out = /out$/.test(type);
        return Object.assign(keysOf(info), {
            clientX: info.x, clientY: info.y, x: info.x, y: info.y, offsetX: info.x, offsetY: info.y,
            screenX: info.screenX, screenY: info.screenY, pageX: info.x, pageY: info.y + info.top,
            button, relatedTarget: related, fromElement: out ? el : related, toElement: out ? related : el,
        });
    };
    const keyTarget = () => {
        const d = g.document;
        return d ? d.activeElement || d.body || d.documentElement || d : null;
    };
    g.__lntClick = (id, fields, change, info) => {
        sync(fields);
        const el = find(id);
        if (el) activate(el, info ? mouseFields("click", info, el, null) : {});
    };
    g.__lntMouse = (id, fields, change, info) => {
        const el = id ? find(id) : keyTarget();
        if (!el)
            return;
        if (info.type === "dragstart") {
            const source = pageFunction(el.closest) ? el.closest("a[href],img") : null;
            if (source)
                dispatchIE(source, ieEvent("dragstart", mouseFields("dragstart", info, source, null)));
            return;
        }
        const related = info.related ? find(info.related) : null;
        const done = dispatchIE(el, ieEvent(info.type, mouseFields(info.type, info, el, related)));
        if (info.type === "mousedown" && info.button === 1 && done && pageFunction(el.closest) &&
            !el.closest("input,select,textarea,button"))
            dispatchIE(el, ieEvent("selectstart", {}));
        if (info.type === "contextmenu" && done && pageFunction(el.closest)) {
            const anchor = el.closest("a[href]"), image = el.closest("img[src]");
            const link = anchor ? webTarget(rawAttribute(anchor, "href")) : "";
            const picture = image ? webTarget(rawAttribute(image, "src")) : "";
            if (link || picture)
                N.menu(link, picture);
        }
    };
    g.__lntKey = (id, fields, change, info) => {
        const el = (id && find(id)) || keyTarget();
        const done = !el || dispatchIE(el, ieEvent(info.type, Object.assign(keysOf(info), { keyCode: info.code, which: info.code, charCode: info.type === "keypress" ? info.code : 0 })));
        if (info.type === "keydown" && !id && done && info.code >= 32 && info.code <= 40)
            N.scrollKey(info.code, info.keys);
        if (!el)
            return;
        if (info.type === "keydown" && info.code === 112)
            dispatchIE(el, ieEvent("help", keysOf(info)));
    };
    let fieldFocus = null;
    g.__lntWindowEvent = (id, fields, change, info) => {
        if (!g.document)
            return;
        if (id && (info.type === "focus" || info.type === "blur")) {
            const el = find(id);
            if (el)
                fieldFocus(el, info.type === "focus", !!info.x);
            return;
        }
        if (info.type === "visibilitychange") {
            pageHidden = !!info.x;
            if (documentMode(g.document) >= 10)
            {
                const event = ieEvent("visibilitychange", {});
                try { Object.defineProperty(event, Symbol.toStringTag, { configurable: true, value: "Event" }); } catch (e) {}
                dispatchIE(g.document, event);
            }
            return;
        }
        if (info.type === "resize") {
            g.innerWidth = g.outerWidth = info.x;
            g.innerHeight = g.outerHeight = info.y;
        }
        if (info.type === "scroll" && id) {
            const el = find(id), box = el && boxOf(el), at = box && box[17] + "," + box[18];
            if (!box || boxScrolls.get(el) === at)
                return;
            boxScrolls.set(el, at);
            const event = new (engineClass("Event"))("scroll", { bubbles: false, cancelable: false });
            eventState(event).trusted = true;
            dispatchIE(el, event);
            return;
        }
        fireWindow(info.type, {});
        if (info.type === "resize" && mediaResize)
            mediaResize();
    };
    let unloaded = false;
    g.__lntBeforeUnload = () => {
        if (!g.document || unloaded)
            return null;
        const event = fireWindow("beforeunload", {});
        return typeof event.returnValue === "string" ? event.returnValue : event.defaultPrevented || eventState(event).refused ? "" : null;
    };
    g.__lntUnload = () => {
        if (!g.document || unloaded)
            return;
        unloaded = true;
        firePageTransition("pagehide");
        fireWindow("unload", {});
    };
    g.__lntStop = () => fireDocument("stop");
    const accessKeyOf = el => String(el.getAttribute("accesskey") || "").charAt(0).toUpperCase();
    const accessKeyed = () => g.document && g.document.documentElement ? [...g.document.querySelectorAll("[accesskey]")] : [];
    g.__lntAccessKeys = () => [...new Set(accessKeyed().map(accessKeyOf).filter(k => k))].join("");
    g.__lntAccess = key => {
        const el = accessKeyed().find(e => accessKeyOf(e) === String(key).toUpperCase());
        if (!el)
            return false;
        if (pageFunction(el.focus))
            el.focus();
        activate(el);
        return true;
    };
    g.__lntInput = (id, fields, final) => {
        sync(fields);
        const el = find(id);
        if (el) { fire(el, "input"); if (final) fire(el, "change"); }
    };
    g.__lntImplicitSubmit = (id, fields) => {
        sync(fields);
        const el = find(id);
        const form = el && (el.form || el.closest("form"));
        if (!form) return;
        const submitter = [...form.querySelectorAll('button,input[type="submit"],input[type="image"]')]
            .find(b => b.localName !== "button" || (b.getAttribute("type") || "submit").toLowerCase() === "submit");
        if (submitter) activate(submitter); else submitForm(form, null);
    };
    g.__lntReady = () => {
        if (blankPage)
            return;
        noteTitle();
        setReadyState("interactive");
        fire(document, "DOMContentLoaded");
        const base = document.querySelector("base[href]");
        for (const link of [...document.querySelectorAll("link[href]")]) {
            if (/(^|\s)stylesheet(\s|$)/i.test(link.getAttribute("rel") || ""))
                N.stylesheet(link.getAttribute("href"), base ? base.getAttribute("href") : "");
        }
        g.__lntLoadFrames(() => (g.__lntWhenScriptsLoaded || (fn => fn()))(() => {
            setReadyState("complete");
            try { fireWindow("load"); firePageTransition("pageshow"); } catch (e) { N.report("load: " + e); }
        }));
    };

    const MISSING = "lntweb-missing";
    const missing = () => { throw new Error(MISSING); };
    const failWith = status => { throw new Error("lntweb-hresult:" + (status >>> 0)); };
    const ELEMENT = ["IHTMLElement", "IHTMLElement2", "IHTMLElement3", "IHTMLElement4", "IHTMLElement5", "IHTMLElement6",
                     "IHTMLElement7", "IHTMLUniqueName", "IHTMLDOMNode", "IHTMLDOMNode2", "IHTMLDOMNode3",
                     "IElementSelector", "IElementTraversal", "IEventTarget"];
    const bindingProtos = new Map(), bindingCreateOwners = new WeakSet();
    const bindingFixup = root => {
        if (!bindingProtos.size || !root || root.nodeType !== 1 && root.nodeType !== 9 && root.nodeType !== 11)
            return;
        const owner = root.nodeType === 9 ? root : root.ownerDocument;
        if (!owner || documentMode(owner) >= 11)
            return;
        for (const el of [...(root.nodeType === 1 ? [root] : []), ...root.querySelectorAll("*")]) {
            const sub = bindingProtos.get(String(el.localName).toLowerCase());
            if (sub && Object.getPrototypeOf(el) === Object.getPrototypeOf(sub))
                Object.setPrototypeOf(el, sub);
        }
    };
    const DATABINDING = new Set(["a", "applet", "button", "div", "frame", "iframe", "img", "input", "label", "legend", "marquee",
                                 "object", "optgroup", "select", "span", "table", "textarea"]);
    const NODE = ["IHTMLDOMNode", "IHTMLDOMNode2", "IHTMLDOMNode3", "IEventTarget"];
    const TAGS = {
        a: ["IHTMLAnchorElement", "IHTMLAnchorElement2", "IHTMLAnchorElement3"],
        area: ["IHTMLAreaElement", "IHTMLAreaElement2"],
        body: ["IHTMLBodyElement", "IHTMLBodyElement2", "IHTMLTextContainer"],
        br: ["IHTMLBRElement"],
        button: ["IHTMLButtonElement", "IHTMLButtonElement2"],
        dd: ["IHTMLDDElement"], dl: ["IHTMLDListElement", "IHTMLListElement2"], dt: ["IHTMLDTElement"],
        div: ["IHTMLDivElement", "IHTMLTextContainer"],
        embed: ["IHTMLEmbedElement", "IHTMLEmbedElement2"],
        fieldset: ["IHTMLFieldSetElement", "IHTMLFieldSetElement2"],
        font: ["IHTMLFontElement"],
        form: ["IHTMLFormElement", "IHTMLFormElement2", "IHTMLFormElement3"],
        frame: ["IHTMLFrameBase", "IHTMLFrameBase2", "IHTMLFrameBase3", "IHTMLFrameElement", "IHTMLFrameElement2", "IHTMLFrameElement3"],
        frameset: ["IHTMLFrameSetElement", "IHTMLFrameSetElement2", "IHTMLFrameSetElement3"],
        h1: ["IHTMLHeaderElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        h2: ["IHTMLHeaderElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        h3: ["IHTMLHeaderElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        h4: ["IHTMLHeaderElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        h5: ["IHTMLHeaderElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        h6: ["IHTMLHeaderElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        head: ["IHTMLHeadElement", "IHTMLHeadElement2"],
        hr: ["IHTMLHRElement"],
        html: ["IHTMLHtmlElement"],
        iframe: ["IHTMLFrameBase", "IHTMLFrameBase2", "IHTMLFrameBase3", "IHTMLIFrameElement", "IHTMLIFrameElement2", "IHTMLIFrameElement3", "IHTMLFrameElement3"],
        img: ["IHTMLImgElement", "IHTMLImgElement2", "IHTMLImgElement3", "IHTMLImgElement4"],
        input: ["IHTMLInputElement", "IHTMLInputElement2", "IHTMLInputElement3", "IHTMLInputTextElement", "IHTMLInputTextElement2", "IHTMLOptionButtonElement", "IHTMLInputButtonElement", "IHTMLInputFileElement", "IHTMLInputHiddenElement", "IHTMLInputImage"],
        label: ["IHTMLLabelElement", "IHTMLLabelElement2"],
        legend: ["IHTMLLegendElement", "IHTMLLegendElement2"],
        li: ["IHTMLLIElement"],
        link: ["IHTMLLinkElement", "IHTMLLinkElement2", "IHTMLLinkElement3", "IHTMLLinkElement4", "IHTMLLinkElement5"],
        map: ["IHTMLMapElement"],
        meta: ["IHTMLMetaElement", "IHTMLMetaElement2", "IHTMLMetaElement3"],
        object: ["IHTMLObjectElement", "IHTMLObjectElement2", "IHTMLObjectElement3", "IHTMLObjectElement4", "IHTMLObjectElement5"],
        ol: ["IHTMLOListElement", "IHTMLListElement2"], ul: ["IHTMLUListElement", "IHTMLListElement2"],
        dir: ["IHTMLUListElement", "IHTMLListElement2"], menu: ["IHTMLUListElement", "IHTMLListElement2"],
        option: ["IHTMLOptionElement", "IHTMLOptionElement3", "IHTMLOptionElement4"],
        p: ["IHTMLParaElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        param: ["IHTMLParamElement", "IHTMLParamElement2"],
        pre: ["IHTMLPreElement", "IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        blockquote: ["IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"],
        script: ["IHTMLScriptElement", "IHTMLScriptElement2", "IHTMLScriptElement3", "IHTMLScriptElement4"],
        select: ["IHTMLSelectElement", "IHTMLSelectElement2", "IHTMLSelectElement4", "IHTMLSelectElement5", "IHTMLSelectElement6"],
        span: ["IHTMLSpanElement", "IHTMLPhraseElement", "IHTMLPhraseElement2"],
        style: ["IHTMLStyleElement", "IHTMLStyleElement2"],
        table: ["IHTMLTable", "IHTMLTable2", "IHTMLTable3", "IHTMLTable4"],
        caption: ["IHTMLTableCaption"],
        col: ["IHTMLTableCol", "IHTMLTableCol2", "IHTMLTableCol3"], colgroup: ["IHTMLTableCol", "IHTMLTableCol2", "IHTMLTableCol3"],
        tbody: ["IHTMLTableSection", "IHTMLTableSection2", "IHTMLTableSection3", "IHTMLTableSection4"],
        thead: ["IHTMLTableSection", "IHTMLTableSection2", "IHTMLTableSection3", "IHTMLTableSection4"],
        tfoot: ["IHTMLTableSection", "IHTMLTableSection2", "IHTMLTableSection3", "IHTMLTableSection4"],
        tr: ["IHTMLTableRow", "IHTMLTableRow2", "IHTMLTableRow3", "IHTMLTableRow4"],
        td: ["IHTMLTableCell", "IHTMLTableCell2", "IHTMLTableCell3"], th: ["IHTMLTableCell", "IHTMLTableCell2", "IHTMLTableCell3"],
        textarea: ["IHTMLTextAreaElement", "IHTMLTextAreaElement2", "IHTMLTextContainer"],
        title: ["IHTMLTitleElement"],
        base: ["IHTMLBaseElement", "IHTMLBaseElement2"], basefont: ["IHTMLBaseFontElement"],
    };
    for (const tag of "b i code q abbr acronym bdo big blink cite del dfn em ins kbd nobr rp rt ruby s samp small strike strong sub sup tt u var".split(" "))
        TAGS[tag] = ["IHTMLPhraseElement", "IHTMLPhraseElement2", "IHTMLPhraseElement3"];
    for (const tag of ["address", "center", "listing", "plaintext", "xmp"])
        TAGS[tag] = ["IHTMLBlockElement", "IHTMLBlockElement2", "IHTMLBlockElement3"];
    TAGS.svg = ["ISVGElement", "ISVGSVGElement"];
    TAGS.circle = ["ISVGElement", "ISVGCircleElement"];
    TAGS.tspan = ["ISVGElement", "ISVGTextContentElement", "ISVGTSpanElement"];
    const kindOf = new WeakMap();
    const tagged = (value, kind) => { if (value !== null && typeof value === "object") kindOf.set(value, kind); return value; };
    const liveIndexes = new WeakMap();
    const liveIndexed = (target, items) => {
        if (target === null || (typeof target !== "object" && typeof target !== "function"))
            return target;
        const cached = liveIndexes.get(target);
        if (cached)
            return cached;
        const index = k => typeof k === "string" && /^(0|[1-9][0-9]*)$/.test(k);
        const own = (t, k) => Reflect.getOwnPropertyDescriptor(t, k);
        const inRange = k => index(k) && +k < items().length;
        const proxy = new Proxy(target, {
            get: (t, k) => own(t, k) || !inRange(k) ? Reflect.get(t, k) : items()[+k],
            has: (t, k) => k in t || inRange(k),
            getOwnPropertyDescriptor: (t, k) => own(t, k) ?? (inRange(k) ? { value: items()[+k], writable: true, enumerable: true, configurable: true } : undefined),
            ownKeys: t => [...new Set([...items().map((_, i) => String(i)), ...Reflect.ownKeys(t)])],
        });
        if (kindOf.has(target))
            kindOf.set(proxy, kindOf.get(target));
        liveIndexes.set(target, proxy);
        liveIndexes.set(proxy, proxy);
        return proxy;
    };
    const liveArray = list => Array.isArray(list) ? (snapshot => liveIndexed(list, () => snapshot))(Array.prototype.slice.call(list)) : list;
    const makeTextRanges = ({ tagged, failWith, select: onSelect = null }) => {
        const E_INVALIDARG = 0x80070057;
        const BLOCKS = new Set(["address", "article", "aside", "blockquote", "center", "dd", "dir", "div", "dl", "dt",
                                "fieldset", "figcaption", "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6",
                                "header", "li", "listing", "main", "menu", "nav", "ol", "p", "plaintext", "pre", "section",
                                "table", "tbody", "thead", "tfoot", "tr", "td", "th", "caption", "ul", "xmp"]);
        const SKIPPED = new Set(["script", "style", "head", "title", "noscript", "template", "noframes", "noembed"]);
        const isSpace = c => c === " " || c === "\t" || c === "\n" || c === "\r" || c === "\f";
        const nameOf = node => String(node.localName ?? node.nodeName ?? "").toLowerCase();

        const rootOf = document => document.body ?? document.documentElement;

        const buildModel = document => {
            const root = rootOf(document);
            const units = [];
            const spans = new Map();
            let lineStart = true, pending = null, needBreak = null;
            const lineBreak = (node, text, isVirtual) => {
                units.push({ text, kind: "b", node, virtual: isVirtual });
                lineStart = true;
                pending = null;
                needBreak = null;
            };
            const settleBlock = () => {
                if (needBreak && !lineStart)
                    lineBreak(needBreak, "\r\n", true);
                needBreak = null;
            };
            const visitText = node => {
                const data = String(node.data ?? "");
                for (let i = 0; i < data.length; i++) {
                    const c = data[i];
                    if (isSpace(c)) {
                        if (lineStart || needBreak)
                            continue;
                        if (!pending)
                            pending = { node, start: i, end: i + 1 };
                        else if (pending.node === node && pending.end === i)
                            pending.end = i + 1;
                        continue;
                    }
                    settleBlock();
                    if (pending) {
                        units.push({ text: " ", kind: "s", node: pending.node, start: pending.start, end: pending.end });
                        pending = null;
                    }
                    units.push({ text: c, kind: "w", node, start: i, end: i + 1 });
                    lineStart = false;
                }
            };
            const visit = node => {
                const span = { start: units.length, end: units.length };
                spans.set(node, span);
                if (node.nodeType === 3) {
                    visitText(node);
                } else if (node.nodeType === 1 || node.nodeType === 11 || node.nodeType === 9) {
                    const name = nameOf(node);
                    if (SKIPPED.has(name)) {
                        span.end = units.length;
                        return;
                    }
                    if (name === "br") {
                        settleBlock();
                        if (pending)
                            units.push({ text: " ", kind: "s", node: pending.node, start: pending.start, end: pending.end });
                        span.start = units.length;
                        lineBreak(node, "\r\n", false);
                    } else if (name === "hr") {
                        span.start = units.length;
                        lineBreak(node, "\r\n\r\n", false);
                    } else {
                        const block = node !== root && BLOCKS.has(name);
                        if (block) {
                            pending = null;
                            if (!lineStart && units.length)
                                lineBreak(node, "\r\n", true);
                            needBreak = null;
                            span.start = units.length;
                        }
                        for (let child = node.firstChild; child; child = child.nextSibling)
                            visit(child);
                        if (block) {
                            pending = null;
                            span.end = units.length;
                            needBreak = node;
                            return;
                        }
                    }
                }
                span.end = units.length;
            };
            if (root)
                visit(root);
            return { root, units, spans };
        };

        const kindAt = (model, i) => model.units[i].kind;
        const isWordStart = (model, i) => {
            const kind = kindAt(model, i);
            return kind === "b" || (kind === "w" && (i === 0 || kindAt(model, i - 1) !== "w"));
        };
        const nextWordStart = (model, p) => {
            for (let i = p + 1; i < model.units.length; i++)
                if (isWordStart(model, i))
                    return i;
            return model.units.length;
        };
        const prevWordStart = (model, p) => {
            for (let i = Math.min(p, model.units.length) - 1; i > 0; i--)
                if (isWordStart(model, i))
                    return i;
            return 0;
        };
        const wordStartAtOrBefore = (model, p) => p < model.units.length && isWordStart(model, p) ? p : prevWordStart(model, p);
        const wordStartAtOrAfter = (model, p) => p >= model.units.length || isWordStart(model, p) ? Math.min(p, model.units.length) : nextWordStart(model, p);

        const unitName = unit => {
            const name = unit === undefined || unit === null || unit === "" ? "character" : String(unit).toLowerCase();
            if (name !== "character" && name !== "word" && name !== "textedit")
                failWith(E_INVALIDARG);
            return name;
        };
        const countOf = count => {
            const n = count === undefined || count === null ? 1 : Math.trunc(Number(count));
            return Number.isFinite(n) ? n : 0;
        };

        const step = (model, p, unit, count) => {
            const len = model.units.length;
            let moved = 0;
            if (unit === "character") {
                const target = Math.max(0, Math.min(len, p + count));
                return { pos: target, moved: target - p };
            }
            if (unit === "textedit") {
                if (count > 0 && p < len)
                    return { pos: len, moved: 1 };
                if (count < 0 && p > 0)
                    return { pos: 0, moved: -1 };
                return { pos: p, moved: 0 };
            }
            while (count > 0 && p < len) {
                p = nextWordStart(model, p);
                count--;
                moved++;
            }
            while (count < 0 && p > 0) {
                p = prevWordStart(model, p);
                count++;
                moved--;
            }
            return { pos: p, moved };
        };

        const childIndex = node => {
            let index = 0;
            for (let sibling = node.parentNode.firstChild; sibling && sibling !== node; sibling = sibling.nextSibling)
                index++;
            return index;
        };

        const pointToIndex = (model, node, offset) => {
            const len = model.units.length;
            const span = model.spans.get(node);
            if (!span) {
                if (node && model.root && isInclusiveAncestor(node, model.root))
                    return offset <= 0 ? 0 : len;
                return 0;
            }
            if (node.nodeType === 3) {
                for (let i = span.start; i < span.end; i++)
                    if (model.units[i].node === node && model.units[i].start >= offset)
                        return i;
                return span.end;
            }
            let child = node.firstChild;
            for (let i = 0; child && i < offset; i++)
                child = child.nextSibling;
            for (; child; child = child.nextSibling) {
                const childSpan = model.spans.get(child);
                if (childSpan)
                    return childSpan.start;
            }
            return span.end;
        };

        const isInclusiveAncestor = (ancestor, node) => {
            for (let walk = node; walk; walk = walk.parentNode)
                if (walk === ancestor)
                    return true;
            return false;
        };

        const live = new WeakMap();
        const state = new WeakMap();
        const register = range => {
            const st = state.get(range);
            let set = live.get(st.document);
            if (!set) {
                set = new Set();
                live.set(st.document, set);
            }
            set.add(typeof WeakRef === "function" ? new WeakRef(range) : { deref: () => range });
        };
        const shiftOthers = (document, self, s, e, delta) => {
            const set = live.get(document);
            if (!set)
                return;
            const shift = p => p <= s ? p : p >= e ? p + delta : s;
            for (const ref of set) {
                const range = ref.deref();
                if (!range) {
                    set.delete(ref);
                    continue;
                }
                if (range === self)
                    continue;
                const st = state.get(range);
                st.start = Math.max(0, shift(st.start));
                st.end = Math.max(st.start, shift(st.end));
            }
        };

        const current = range => {
            const st = state.get(range);
            const model = buildModel(st.document);
            const len = model.units.length;
            st.start = Math.max(0, Math.min(len, st.start));
            st.end = Math.max(st.start, Math.min(len, st.end));
            return { st, model };
        };

        const textOf = (model, s, e) => {
            let text = "";
            for (let i = s; i < e; i++)
                text += model.units[i].text;
            text = text.replace(/(\r\n)+$/, "");
            return text === "" ? null : text;
        };

        const escapeHtml = text => text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");

        const replaceUnits = (range, build) => {
            const { st, model } = current(range);
            const document = st.document;
            const s = st.start, e = st.end;
            const oldLength = model.units.length;
            const marker = document.createComment("");
            const first = model.units[s];
            let textPoint = null;
            if (!first) {
                model.root.appendChild(marker);
            } else if (first.kind === "b") {
                first.node.parentNode.insertBefore(marker, first.node);
            } else {
                textPoint = { node: first.node, offset: first.start };
            }
            const cuts = new Map();
            for (let i = s; i < e; i++) {
                const unit = model.units[i];
                if (unit.kind === "b") {
                    /* TODO: deleting a block boundary should merge the adjacent blocks */
                    if (!unit.virtual && unit.node.parentNode)
                        unit.node.parentNode.removeChild(unit.node);
                    continue;
                }
                const cut = cuts.get(unit.node);
                if (!cut)
                    cuts.set(unit.node, { start: unit.start, end: unit.end });
                else {
                    cut.start = Math.min(cut.start, unit.start);
                    cut.end = Math.max(cut.end, unit.end);
                }
            }
            for (const [node, cut] of cuts) {
                const data = String(node.data);
                node.data = data.slice(0, cut.start) + data.slice(cut.end);
            }
            if (textPoint) {
                const { node, offset } = textPoint;
                const data = String(node.data);
                if (offset <= 0) {
                    node.parentNode.insertBefore(marker, node);
                } else if (offset >= data.length) {
                    node.parentNode.insertBefore(marker, node.nextSibling);
                } else {
                    const tail = document.createTextNode(data.slice(offset));
                    node.data = data.slice(0, offset);
                    node.parentNode.insertBefore(tail, node.nextSibling);
                    node.parentNode.insertBefore(marker, tail);
                }
            }
            for (const node of build(document))
                marker.parentNode.insertBefore(node, marker);
            const after = buildModel(document);
            const position = pointToIndex(after, marker.parentNode, childIndex(marker));
            marker.parentNode.removeChild(marker);
            st.start = st.end = position;
            shiftOthers(document, range, s, e, after.units.length - oldLength);
        };

        const endPoints = how => {
            const name = String(how ?? "").toLowerCase();
            const table = { starttostart: ["start", "start"], starttoend: ["start", "end"],
                            endtostart: ["end", "start"], endtoend: ["end", "end"] };
            if (!Object.prototype.hasOwnProperty.call(table, name))
                failWith(E_INVALIDARG);
            return table[name];
        };

        const otherState = other => {
            const st = other ? state.get(other) : null;
            if (!st)
                failWith(E_INVALIDARG);
            current(other);
            return st;
        };

        class TextRange {
            get text() {
                const { st, model } = current(this);
                return textOf(model, st.start, st.end);
            }
            set text(value) {
                const text = value === undefined || value === null ? "" : String(value);
                replaceUnits(this, document => text === "" ? [] : [document.createTextNode(text)]);
            }
            get htmlText() {
                const { st, model } = current(this);
                /* TODO: serialize the markup the range covers instead of its rendered text */
                let html = "";
                for (let i = st.start; i < st.end; i++)
                    html += model.units[i].kind === "b" ? "<BR>" : escapeHtml(model.units[i].text);
                return html;
            }
            duplicate() {
                const st = state.get(this);
                return newRange(st.document, st.start, st.end);
            }
            parentElement() {
                const { st, model } = current(this);
                const root = model.root;
                const owner = unit => unit.kind === "b" && unit.virtual ? unit.node : unit.node.parentNode;
                let ancestor;
                if (st.start === st.end) {
                    const unit = model.units[st.start] ?? model.units[st.start - 1];
                    ancestor = unit ? owner(unit) : root;
                } else {
                    ancestor = owner(model.units[st.start]);
                    for (let i = st.start + 1; i < st.end && ancestor; i++) {
                        const node = owner(model.units[i]);
                        while (ancestor && !isInclusiveAncestor(ancestor, node))
                            ancestor = ancestor.parentNode;
                    }
                }
                while (ancestor && ancestor.nodeType !== 1)
                    ancestor = ancestor.parentNode;
                return ancestor && isInclusiveAncestor(root, ancestor) ? ancestor : root;
            }
            moveToElementText(element) {
                const { st, model } = current(this);
                const span = element ? model.spans.get(element) : null;
                if (span) {
                    st.start = span.start;
                    st.end = span.end;
                } else if (element && model.root && isInclusiveAncestor(element, model.root)) {
                    st.start = 0;
                    st.end = model.units.length;
                } else {
                    failWith(E_INVALIDARG);
                }
            }
            collapse(start) {
                const { st } = current(this);
                if (start === undefined || start)
                    st.end = st.start;
                else
                    st.start = st.end;
            }
            expand(unit) {
                const name = unitName(unit);
                const { st, model } = current(this);
                const len = model.units.length;
                let start = st.start, end = st.end;
                if (name === "character") {
                    if (start === end && end < len)
                        end++;
                } else if (name === "word") {
                    if (len === 0)
                        return false;
                    start = wordStartAtOrBefore(model, Math.min(start, len - 1));
                    end = end > st.start ? wordStartAtOrAfter(model, end) : nextWordStart(model, start);
                } else {
                    st.start = 0;
                    st.end = len;
                    return true;
                }
                const changed = start !== st.start || end !== st.end;
                st.start = start;
                st.end = end;
                return changed;
            }
            move(unit, count) {
                const name = unitName(unit);
                const { st, model } = current(this);
                const result = step(model, st.start, name, countOf(count));
                st.start = st.end = result.pos;
                return result.moved;
            }
            moveStart(unit, count) {
                const name = unitName(unit);
                const { st, model } = current(this);
                const result = step(model, st.start, name, countOf(count));
                st.start = result.pos;
                if (st.end < st.start)
                    st.end = st.start;
                return result.moved;
            }
            moveEnd(unit, count) {
                const name = unitName(unit);
                const { st, model } = current(this);
                const result = step(model, st.end, name, countOf(count));
                st.end = result.pos;
                if (st.start > st.end)
                    st.start = st.end;
                return result.moved;
            }
            select() {
                current(this);
                if (onSelect)
                    onSelect(this);
            }
            pasteHTML(html) {
                const markup = html === undefined || html === null ? "" : String(html);
                replaceUnits(this, document => {
                    const holder = document.createElement("div");
                    holder.innerHTML = markup;
                    return Array.from(holder.childNodes);
                });
            }
            isEqual(other) {
                const { st } = current(this);
                const ot = otherState(other);
                return st.document === ot.document && st.start === ot.start && st.end === ot.end;
            }
            inRange(other) {
                const { st } = current(this);
                const ot = otherState(other);
                return st.document === ot.document && st.start <= ot.start && ot.end <= st.end;
            }
            setEndPoint(how, other) {
                const [mine, theirs] = endPoints(how);
                const { st } = current(this);
                const ot = otherState(other);
                st[mine] = ot[theirs];
                if (st.start > st.end)
                    [st.start, st.end] = [st.end, st.start];
            }
            compareEndPoints(how, other) {
                const [mine, theirs] = endPoints(how);
                const { st } = current(this);
                const ot = otherState(other);
                return Math.sign(st[mine] - ot[theirs]);
            }
            findText(text, count, flags) {
                const needle = String(text ?? "");
                const { st, model } = current(this);
                if (needle === "")
                    return false;
                const backward = countOf(count ?? 1073741823) < 0;
                const offsets = [];
                let haystack = "";
                const from = backward || st.start === st.end ? 0 : st.start;
                const to = backward || st.start === st.end ? model.units.length : st.end;
                for (let i = from; i < to; i++) {
                    offsets.push(haystack.length);
                    haystack += model.units[i].text;
                }
                offsets.push(haystack.length);
                const matchCase = (Number(flags) & 4) !== 0;
                const hay = matchCase ? haystack : haystack.toLowerCase();
                const want = matchCase ? needle : needle.toLowerCase();
                const begin = st.start === st.end ? offsets[st.start - from] ?? 0 : 0;
                /* TODO: honour whole-word matching (flags & 2) */
                const at = backward ? hay.lastIndexOf(want, Math.max(0, (offsets[st.start - from] ?? hay.length) - want.length)) : hay.indexOf(want, begin);
                if (at < 0)
                    return false;
                const startUnit = offsets.findIndex(offset => offset >= at);
                let endUnit = offsets.findIndex(offset => offset >= at + want.length);
                if (startUnit < 0 || endUnit < 0 || offsets[startUnit] !== at)
                    return false;
                st.start = from + startUnit;
                st.end = from + endUnit;
                return true;
            }
            getBookmark() {
                const { st } = current(this);
                return "\u0001LNT:" + st.start + ":" + st.end;
            }
            moveToBookmark(bookmark) {
                const match = /^\u0001LNT:(\d+):(\d+)$/.exec(String(bookmark ?? ""));
                if (!match)
                    return false;
                const st = state.get(this);
                st.start = +match[1];
                st.end = +match[2];
                current(this);
                return true;
            }
            scrollIntoView() {
            }
            queryCommandSupported() {
                return false;
            }
            queryCommandEnabled() {
                return false;
            }
            queryCommandState() {
                return false;
            }
            queryCommandIndeterm() {
                return false;
            }
            queryCommandText() {
                return "";
            }
            queryCommandValue() {
                return null;
            }
            execCommand() {
                /* TODO: editing commands on a text range */
                return false;
            }
            execCommandShowHelp() {
                return false;
            }
        }

        const adoptedRangeProtos = new WeakSet();
        const ieRangeProto = range => {
            const ctor = ownClass("TextRange");
            const target = typeof ctor === "function" && ctor !== TextRange && ctor.prototype && typeof ctor.prototype === "object" ? ctor.prototype : null;
            if (!target)
                return range;
            if (!adoptedRangeProtos.has(target)) {
                if (Object.getPrototypeOf(target) !== Object.prototype)
                    return range;
                for (const key of Reflect.ownKeys(TextRange.prototype))
                    if (key !== "constructor" && !Object.prototype.hasOwnProperty.call(target, key))
                        Object.defineProperty(target, key, Object.getOwnPropertyDescriptor(TextRange.prototype, key));
                adoptedRangeProtos.add(target);
            }
            Object.setPrototypeOf(range, target);
            return range;
        };
        const newRange = (document, start, end) => {
            const range = ieRangeProto(new TextRange());
            state.set(range, { document, start, end });
            register(range);
            current(range);
            return tagged(range, "IHTMLTxtRange");
        };

        const create = (document, root) => {
            const range = newRange(document, 0, 0);
            const model = buildModel(document);
            const st = state.get(range);
            const span = root ? model.spans.get(root) : null;
            st.start = span ? span.start : 0;
            st.end = span ? span.end : model.units.length;
            return range;
        };

        const fromSelection = (document, selection) => {
            let dom = null;
            if (selection && pageFunction(selection.getRangeAt) && selection.rangeCount > 0)
                dom = selection.getRangeAt(0);
            else if (selection && selection.startContainer)
                dom = selection;
            if (!dom)
                return newRange(document, 0, 0);
            const model = buildModel(document);
            const start = pointToIndex(model, dom.startContainer, dom.startOffset);
            const end = pointToIndex(model, dom.endContainer, dom.endOffset);
            return newRange(document, Math.min(start, end), Math.max(start, end));
        };

        const rangeOf = (range, document) => {
            const st = state.get(range);
            if (!st || st.document !== document)
                return null;
            const { model } = current(range);
            const toPoint = index => {
                const unit = model.units[index];
                if (!unit)
                    return { node: model.root, offset: model.root ? model.root.childNodes.length : 0 };
                if (unit.kind !== "b")
                    return { node: unit.node, offset: unit.start };
                if (unit.virtual)
                    return { node: unit.node, offset: 0 };
                return { node: unit.node.parentNode, offset: childIndex(unit.node) };
            };
            return { start: toPoint(st.start), end: toPoint(st.end), collapsed: st.start === st.end };
        };

        return { create, fromSelection, rangeOf, isTextRange: value => state.has(value) };
    };
    const isCollection = o => o !== null && typeof o === "object" && typeof o.length === "number" && pageFunction(o.item);
    g.__lntInterfaces = o => {
        if (o === g || windowTargets.has(o))
            return "#window";
        if (o === g.document)
            return "#document";
        if (o === null || typeof o !== "object")
            return "";
        if (createdEventIfaces.has(o))
            return createdEventIfaces.get(o);
        const kind = kindOf.get(o);
        if (kind)
            return kind;
        if (o === g.location)
            return "IHTMLLocation";
        if (o === g.navigator)
            return "IOmNavigator";
        if (o === g.history)
            return "IOmHistory";
        if (o === g.screen)
            return "IHTMLScreen,IHTMLScreen2,IHTMLScreen3,IHTMLScreen4";
        if (o === g.localStorage || o === g.sessionStorage)
            return "IHTMLStorage,IHTMLStorage2";
        if (o === g.performance)
            return "IHTMLPerformance";
        if (g.performance && o === g.performance.timing)
            return "IHTMLPerformanceTiming";
        if (g.performance && o === g.performance.navigation)
            return "IHTMLPerformanceNavigation";
        switch (o.nodeType) {
            case 1: {
                const tag = String(o.localName || "").toLowerCase();
                return ELEMENT.concat(TAGS[tag] || ["IHTMLGenericElement"], DATABINDING.has(tag) ? ["IHTMLDatabinding"]
                                     : tag === "option" ? ["IHTMLDatabinding", "!IHTMLDatabinding"] : []).join(",");
            }
            case 2:
                return "IHTMLDOMAttribute,IHTMLDOMAttribute2,IHTMLDOMAttribute3";
            case 3:
            case 4:
                return "IHTMLDOMTextNode,IHTMLDOMTextNode2,IHTMLDOMTextNode3," + NODE.join(",");
            case 7:
                return "IDOMProcessingInstruction," + NODE.join(",");
            case 8:
                return ["IHTMLCommentElement", "IHTMLCommentElement2", "IHTMLCommentElement3"].concat(ELEMENT).join(",");
            case 9:
            case 11:
                return "IHTMLDocument,IHTMLDocument2,IHTMLDocument3,IHTMLDocument4,IHTMLDocument5,IHTMLDocument6,IHTMLDocument7,IDocumentSelector," + NODE.join(",");
            case 10:
                if (documentMode(o.ownerDocument || g.document) < 9)
                    return ["IHTMLCommentElement", "IHTMLCommentElement2", "IHTMLCommentElement3"].concat(ELEMENT).join(",");
                return "IDOMDocumentType," + NODE.join(",");
        }
        if (g.__lntDomErrors && g.__lntDomErrors.has(o))
            return "IDOMException";
        if (g.XMLHttpRequest && o instanceof g.XMLHttpRequest)
            return "IHTMLXMLHttpRequest,IHTMLXMLHttpRequest2";
        if (g.XDomainRequest && o instanceof g.XDomainRequest)
            return "IHTMLXDomainRequest";
        if (g.Event && o instanceof g.Event)
            return g.MessageEvent && o instanceof g.MessageEvent ? "IDOMEvent,IDOMMessageEvent"
                 : g.StorageEvent && o instanceof g.StorageEvent ? "IDOMEvent,IDOMStorageEvent"
                 : "IDOMEvent,IDOMUIEvent,IDOMMouseEvent,IDOMKeyboardEvent,IDOMCustomEvent";
        if (pageFunction(o.getPropertyValue) || pageFunction(o.setProperty))
            return "IHTMLStyle,IHTMLStyle2,IHTMLStyle3,IHTMLStyle4,IHTMLStyle5,IHTMLStyle6,IHTMLCSSStyleDeclaration,IHTMLCSSStyleDeclaration2";
        if (g.Range && o instanceof g.Range)
            return "IHTMLDOMRange";
        if (pageFunction(o.getNamedItem))
            return "IHTMLAttributeCollection,IHTMLAttributeCollection2,IHTMLAttributeCollection3,IHTMLAttributeCollection4";
        if (isCollection(o))
            return (g.NodeList && o instanceof g.NodeList) ? "IHTMLDOMChildrenCollection,IHTMLDOMChildrenCollection2"
                                                           : "IHTMLElementCollection,IHTMLElementCollection2,IHTMLElementCollection3,IHTMLElementCollection4";
        if ("top" in o && "left" in o && "right" in o && "bottom" in o)
            return "IHTMLRect,IHTMLRect2";
        return "";
    };

    const createdElements = new WeakSet();
    const DISP_TAGS = {
        a: "AnchorElement", area: "AreaElement", br: "BRElement", base: "BaseElement", basefont: "BaseFontElement", body: "Body",
        button: "ButtonElement", dd: "DDElement", dl: "DListElement", div: "DivElement", dt: "DTElement", embed: "Embed",
        fieldset: "FieldSetElement", font: "FontElement", form: "FormElement", frame: "FrameElement", frameset: "FrameSetSite",
        hr: "HRElement", head: "HeadElement", h1: "HeaderElement", h2: "HeaderElement", h3: "HeaderElement",
        h4: "HeaderElement", h5: "HeaderElement", h6: "HeaderElement", html: "HtmlElement", iframe: "IFrame", img: "Img",
        input: "InputElement", li: "LIElement", label: "LabelElement", legend: "LegendElement", link: "LinkElement",
        meta: "MetaElement", ol: "OListElement", object: "ObjectElement", option: "OptionElement", p: "ParaElement",
        param: "ParamElement", script: "ScriptElement", select: "SelectElement", span: "SpanElement", style: "StyleElement",
        table: "Table", caption: "TableCaption", td: "TableCell", th: "TableCell", col: "TableCol", colgroup: "TableCol",
        tr: "TableRow", thead: "TableSection", tbody: "TableSection", tfoot: "TableSection", textarea: "TextAreaElement",
        title: "TitleElement", ul: "UListElement", blockquote: "BlockElement", pre: "BlockElement", address: "BlockElement",
        b: "PhraseElement", i: "PhraseElement", em: "PhraseElement", strong: "PhraseElement", u: "PhraseElement",
        center: "BlockElement", listing: "BlockElement", plaintext: "BlockElement", xmp: "BlockElement",
        dir: "UListElement", menu: "UListElement",
    };
    const DISP_IFACES = {
        IHTMLEventObj: "DispCEventObj", IHTMLStyle: "DispHTMLStyle", IHTMLCurrentStyle: "DispHTMLCurrentStyle",
        IHTMLXMLHttpRequest: "DispHTMLXMLHttpRequest", IHTMLXDomainRequest: "DispXDomainRequest", IHTMLLocation: "DispHTMLLocation",
        IOmNavigator: "DispHTMLNavigator", IOmHistory: "DispHTMLHistory", IHTMLScreen: "DispHTMLScreen",
        IHTMLDOMAttribute: "DispHTMLDOMAttribute", IHTMLDOMTextNode: "DispHTMLDOMTextNode", IHTMLCommentElement: "DispHTMLCommentElement",
        IDOMDocumentType: "DispDOMDocumentType", IHTMLDOMRange: "DispHTMLDOMRange", IHTMLElementCollection: "DispHTMLElementCollection", IHTMLW3CComputedStyle: "DispHTMLW3CComputedStyle",
        IHTMLDOMImplementation: "DispHTMLDOMImplementation",
        IHTMLDOMChildrenCollection: "DispDOMChildrenCollection", IHTMLAttributeCollection: "DispHTMLAttributeCollection",
        IHTMLNamespaceCollection: "DispHTMLNamespaceCollection", IHTMLStyleSheet: "DispHTMLStyleSheet",
        IHTMLStyleSheetsCollection: "DispHTMLStyleSheetsCollection", IHTMLStyleSheetRulesCollection: "DispHTMLStyleSheetRulesCollection",
        IHTMLStyleSheetRule: "DispHTMLStyleSheetRule", IHTMLDOMImplementation: "DispHTMLDOMImplementation",
        IHTMLPluginsCollection: "DispCPlugins", IHTMLDocument: "DispHTMLDocument",
    };
    const BLOCK2_HIDDEN = ["cite", "width"];
    const HIDDEN_NAMES = { frameset: ["onhashchange", "onmessage", "onoffline", "ononline", "onstorage"], p: BLOCK2_HIDDEN,
                           h1: BLOCK2_HIDDEN, h2: BLOCK2_HIDDEN, h3: BLOCK2_HIDDEN, h4: BLOCK2_HIDDEN, h5: BLOCK2_HIDDEN, h6: BLOCK2_HIDDEN };
    g.__lntHiddenName = (o, name) => o !== null && typeof o === "object" && o.nodeType === 1 && !kindOf.has(o) &&
        (HIDDEN_NAMES[String(o.localName || "").toLowerCase()] || []).includes(String(name).toLowerCase());
    g.__lntDispName = o => {
        if (o !== null && typeof o === "object" && o.nodeType === 1 && !kindOf.has(o)) {
            const tag = String(o.localName || "").toLowerCase();
            return "DispHTML" + (DISP_TAGS[tag] || (createdElements.has(o) ? "GenericElement" : "UnknownElement"));
        }
        if (g.Event && o instanceof g.Event && !kindOf.has(o))
            return g.MessageEvent && o instanceof g.MessageEvent ? "DispDOMMessageEvent"
                 : g.StorageEvent && o instanceof g.StorageEvent ? "DispDOMStorageEvent"
                 : g.KeyboardEvent && o instanceof g.KeyboardEvent ? "DispDOMKeyboardEvent"
                 : g.MouseEvent && o instanceof g.MouseEvent ? "DispDOMMouseEvent"
                 : g.CustomEvent && o instanceof g.CustomEvent ? "DispDOMCustomEvent"
                 : g.UIEvent && o instanceof g.UIEvent ? "DispDOMUIEvent" : "DispDOMEvent";
        const first = String(g.__lntInterfaces(o) || "").split(",")[0];
        return DISP_IFACES[first] || "";
    };

    const expandos = new WeakMap();
    let compatIndex = null;
    const propertyOf = (el, name, exact) => {
        if (!compatIndex) {
            compatIndex = new Map();
            for (const key of Object.keys(compat)) {
                const dot = key.indexOf(".");
                const lower = key.slice(dot + 1).toLowerCase();
                if (!compatIndex.has(lower))
                    compatIndex.set(lower, []);
                compatIndex.get(lower).push(key);
            }
        }
        const ifaces = String(g.__lntInterfaces(el) || "").split(",");
        if (g.__lntHiddenName(el, name))
            return null;
        for (const key of compatIndex.get(name.toLowerCase()) || []) {
            const dot = key.indexOf(".");
            if ((!exact || key.slice(dot + 1) === name) && ifaces.includes(key.slice(0, dot)))
                return key;
        }
        return null;
    };
    /* what a host stored holds until the page changes the attribute */
    const storedExpando = (el, name, exact) => {
        const store = expandos.get(el);
        if (!store)
            return undefined;
        for (const [key, entry] of store) {
            if (exact ? key !== name : key.toLowerCase() !== name.toLowerCase())
                continue;
            if (Object.is(el.getAttribute(key), entry.seen))
                return entry;
            store.delete(key);
        }
        return undefined;
    };
    const legacyAttribute = (el, name, exact) => {
        const stored = storedExpando(el, name, exact);
        if (stored)
            return stored.value;
        const key = propertyOf(el, name, exact);
        if (key) {
            try {
                const v = compat[key].call(el, 1, []);
                if (typeof v !== "function" && typeof v !== "object")
                    return v;
            } catch (e) {}
        }
        if (name in el && !el.hasAttribute(name)) {
            const v = el[name];
            if (typeof v === "number" || typeof v === "boolean")
                return v;
        }
        return undefined;
    };
    const setLegacyAttribute = (el, name, v, exact) => {
        const key = propertyOf(el, name, exact);
        if (key) {
            try { compat[key].call(el, 2, [v]); return true; } catch (e) {}
        }
        let store = expandos.get(el);
        if (!store)
            expandos.set(el, store = new Map());
        const existing = [...store.keys()].find(k => exact ? k === name : k.toLowerCase() === name.toLowerCase());
        if (v === null || v === undefined)
            el.setAttribute(name, "null");
        else
            el.setAttribute(name, documentMode(doc()) < 8 ? v : String(v));
        const stored = existing === undefined ? name : existing;
        store.set(stored, { value: v, seen: el.getAttribute(stored) });
        return true;
    };
    const ATTR_PROPS = new Map([
        "accessKey", "contentEditable", "dir", "disabled", "hideFocus", "id", "lang", "language", "onactivate", "onafterupdate", "onbeforeactivate",
        "onbeforecopy", "onbeforecut", "onbeforedeactivate", "onbeforeeditfocus", "onbeforepaste", "onbeforeupdate", "onblur", "oncellchange", "onclick",
        "oncontextmenu", "oncontrolselect", "oncopy", "oncut", "ondataavailable", "ondatasetchanged", "ondatasetcomplete", "ondblclick", "ondeactivate",
        "ondrag", "ondragend", "ondragenter", "ondragleave", "ondragover", "ondragstart", "ondrop", "onerrorupdate", "onfilterchange", "onfocus",
        "onfocusin", "onfocusout", "onhelp", "onkeydown", "onkeypress", "onkeyup", "onlayoutcomplete", "onlosecapture", "onmousedown", "onmouseleave",
        "onmousemove", "onmouseout", "onmouseover", "onmouseup", "onmousewheel", "onmove", "onmoveend", "onmovestart", "onpage", "onpaste",
        "onpropertychange", "onreadystatechange", "onresize", "onresizeend", "onresizestart", "onrowenter", "onrowexit", "onrowsdelete",
        "onrowsinserted", "onscroll", "onselectstart", "style", "tabIndex", "title"
    ].map(n => [n.toLowerCase(), n]));
    const attrState = new WeakMap(), virtualAttrs = new WeakMap(), rawValues = new WeakMap(), attrOwners = new WeakMap();
    /* the value a host gave and the text it became, which a later change of the attribute replaces */
    const typedValues = new WeakMap();
    const ATTR_ONLY = ["aria-atomic", "aria-autocomplete", "aria-dropeffect", "aria-grabbed", "aria-label", "aria-multiline",
                       "aria-orientation", "aria-sort", "aria-valuetext", "implementation", "x-ms-aria-flowfrom"];
    const PARA_ATTR_ONLY = ["cite", "width"], FORM_ATTR_ONLY = ["formaction", "formenctype", "formmethod", "formnovalidate", "formtarget"];
    const TAG_ATTR_ONLY = {
        p: PARA_ATTR_ONLY, h1: PARA_ATTR_ONLY, h2: PARA_ATTR_ONLY, h3: PARA_ATTR_ONLY, h4: PARA_ATTR_ONLY, h5: PARA_ATTR_ONLY, h6: PARA_ATTR_ONLY,
        col: ["bgColor"], colgroup: ["bgColor"], div: ["nofocusrect"], embed: ["align", "codeBase", "type"], button: FORM_ATTR_ONLY,
        input: ["cache"].concat(FORM_ATTR_ONLY), select: ["align"], span: ["cite", "dateTime", "nofocusrect"],
    };
    g.__lntAttrOnlyName = (el, name) => !!el && el.nodeType === 1 &&
        ATTR_ONLY.concat(TAG_ATTR_ONLY[String(el.localName).toLowerCase()] || []).some(n => n.toLowerCase() === String(name).toLowerCase());
    const attrOnlyNames = el => ATTR_ONLY.concat(documentMode(el.ownerDocument) < 11 ? ["dataFld", "dataFormatAs", "dataSrc"] : [],
                                                 TAG_ATTR_ONLY[String(el.localName).toLowerCase()] || []);
    const attrOnlyNode = (el, name) => {
        const canonical = attrOnlyNames(el).find(n => n.toLowerCase() === name.toLowerCase());
        if (canonical === undefined)
            return null;
        let byName = virtualAttrs.get(el);
        if (!byName)
            virtualAttrs.set(el, byName = new Map());
        let a = byName.get("#" + canonical);
        if (!a) {
            byName.set("#" + canonical, a = el.ownerDocument.createAttribute(canonical));
            attrState.set(a, { el, name: canonical, only: true });
        }
        return a;
    };
    const ALIAS_ATTRS = { form: [["accept-charset", "acceptCharset"], ["encType", "encoding"]], label: [["for", "htmlFor"]],
                          meta: [["http-equiv", "httpEquiv"]], script: [["for", "htmlFor"]] };
    const aliasNames = el => documentMode(el.ownerDocument) < 8 ? ALIAS_ATTRS[String(el.localName).toLowerCase()] || [] : [];
    const aliasNode = (el, name) => {
        const pair = aliasNames(el).find(p => p[0].toLowerCase() === String(name).toLowerCase());
        if (!pair)
            return null;
        let byName = virtualAttrs.get(el);
        if (!byName)
            virtualAttrs.set(el, byName = new Map());
        let a = byName.get("=" + pair[0]);
        if (!a) {
            byName.set("=" + pair[0], a = el.ownerDocument.createAttribute(pair[0]));
            attrState.set(a, { el, name: pair[1], alias: pair[0] });
        }
        return a;
    };
    const aliasProp = info => compat[propertyOf(info.el, info.name, true)];
    const GENERIC_BUILTINS = ["accessKey", "aria-activedescendant", "aria-atomic", "aria-autocomplete", "aria-busy", "aria-checked", "aria-controls", "aria-describedby", "aria-disabled", "aria-dropeffect", "aria-expanded", "aria-flowto", "aria-grabbed", "aria-haspopup", "aria-hidden", "aria-invalid", "aria-label", "aria-labelledby", "aria-level", "aria-live", "aria-multiline", "aria-multiselectable", "aria-orientation", "aria-owns", "aria-posinset", "aria-pressed", "aria-readonly", "aria-relevant", "aria-required", "aria-secret", "aria-selected", "aria-setsize", "aria-sort", "aria-valuemax", "aria-valuemin", "aria-valuenow", "aria-valuetext", "class", "contentEditable", "dataFld", "dataFormatAs", "dataSrc", "dir", "disabled", "hideFocus", "id", "implementation", "lang", "language", "onactivate", "onafterupdate", "onbeforeactivate", "onbeforecopy", "onbeforecut", "onbeforedeactivate", "onbeforeeditfocus", "onbeforepaste", "onbeforeupdate", "onblur", "oncellchange", "onclick", "oncontextmenu", "oncontrolselect", "oncopy", "oncuechange", "oncut", "ondataavailable", "ondatasetchanged", "ondatasetcomplete", "ondblclick", "ondeactivate", "ondrag", "ondragend", "ondragenter", "ondragleave", "ondragover", "ondragstart", "ondrop", "onerrorupdate", "onfilterchange", "onfocus", "onfocusin", "onfocusout", "onhelp", "oninvalid", "onkeydown", "onkeypress", "onkeyup", "onlayoutcomplete", "onlosecapture", "onmousedown", "onmouseenter", "onmouseleave", "onmousemove", "onmouseout", "onmouseover", "onmouseup", "onmousewheel", "onmove", "onmoveend", "onmovestart", "onmsanimationend", "onmsanimationiteration", "onmsanimationstart", "onmsmanipulationstatechanged", "onmstransitionend", "onmstransitionstart", "onpage", "onpaste", "onpropertychange", "onreadystatechange", "onresize", "onresizeend", "onresizestart", "onrowenter", "onrowexit", "onrowsdelete", "onrowsinserted", "onscroll", "onselectstart", "role", "spellcheck", "style", "tabIndex", "title", "x-ms-acceleratorkey", "x-ms-aria-flowfrom"];
    const TAG_BUILTINS = {"audio": [], "b": ["cite", "dateTime"], "base": ["href", "target"], "basefont": ["color", "face", "size"], "body": ["aLink", "background", "bgColor", "bgProperties", "bottomMargin", "leftMargin", "link", "noWrap", "onafterprint", "onbeforeprint", "onbeforeunload", "onhashchange", "onload", "onoffline", "ononline", "onselect", "onunload", "rightMargin", "scroll", "text", "topMargin", "vLink"], "br": ["clear"], "button": ["formaction", "formenctype", "formmethod", "formnovalidate", "formtarget", "name", "type"], "caption": ["align", "vAlign"], "center": ["cite", "clear", "width"], "code": ["cite", "dateTime"], "col": ["align", "bgColor", "ch", "chOff", "span", "vAlign", "width"], "dd": ["noWrap"], "dir": ["compact", "type"], "div": ["align", "nofocusrect", "noWrap"], "dl": ["compact"], "dt": ["noWrap"], "embed": ["align", "codeBase", "height", "hidden", "name", "palette", "pluginspage", "src", "type", "units", "width"], "fieldset": ["align"], "font": ["color", "face", "size"], "form": ["accept-charset", "action", "encType", "method", "name", "onreset", "onsubmit", "target"], "frame": ["allowTransparency", "border", "borderColor", "frameBorder", "frameSpacing", "longDesc", "marginHeight", "marginWidth", "name", "noResize", "onload", "scrolling", "src"], "frameset": ["border", "borderColor", "cols", "frameBorder", "frameSpacing", "name", "onafterprint", "onbeforeprint", "onbeforeunload", "onload", "onunload", "rows"], "h1": ["align", "cite", "clear", "width"], "head": ["profile"], "hr": ["align", "color", "noShade", "SIZE", "width"], "html": ["version"], "i": ["cite", "dateTime"], "iframe": ["align", "allowTransparency", "border", "frameBorder", "frameSpacing", "height", "hspace", "longDesc", "marginHeight", "marginWidth", "name", "noResize", "onload", "scrolling", "src", "vspace", "width"], "img": ["align", "alt", "border", "dynsrc", "height", "hspace", "isMap", "longDesc", "loop", "lowsrc", "name", "onabort", "onerror", "onload", "src", "start", "useMap", "vrml", "vspace", "width"], "input": ["accept", "align", "alt", "border", "cache", "checked", "dynsrc", "formaction", "formenctype", "formmethod", "formnovalidate", "formtarget", "height", "hspace", "indeterminate", "loop", "lowsrc", "maxLength", "name", "onabort", "onchange", "onerror", "onload", "onselect", "readOnly", "size", "src", "start", "type", "useMap", "value", "vrml", "vspace", "width"], "label": ["for"], "legend": ["align"], "li": ["type", "value"], "link": ["charset", "href", "hreflang", "media", "onerror", "onload", "rel", "rev", "target", "type"], "map": ["name"], "meta": ["charset", "content", "http-equiv", "name", "scheme", "url"], "noscript": [], "object": ["align", "alt", "archive", "border", "classid", "code", "codeBase", "codeType", "data", "declare", "height", "hspace", "name", "object", "onerror", "standby", "type", "useMap", "vspace", "width"], "ol": ["compact", "start", "type"], "option": ["label", "selected", "value"], "p": ["align", "cite", "clear", "width"], "param": ["name", "type", "value", "valueType"], "pre": ["cite", "clear", "width"], "q": ["cite", "dateTime"], "script": ["charset", "defer", "event", "for", "onerror", "src", "type"], "select": ["align", "multiple", "name", "onchange", "size"], "span": ["cite", "dateTime", "nofocusrect"], "style": ["media", "onerror", "onload", "type"], "table": ["align", "background", "bgColor", "border", "borderColor", "borderColorDark", "borderColorLight", "cellPadding", "cellSpacing", "cols", "dataPageSize", "frame", "height", "rules", "summary", "width"], "tbody": ["align", "bgColor", "ch", "chOff", "vAlign"], "td": ["abbr", "align", "axis", "background", "bgColor", "borderColor", "borderColorDark", "borderColorLight", "ch", "chOff", "colSpan", "headers", "height", "noWrap", "rowSpan", "scope", "vAlign", "width"], "textarea": ["cols", "name", "onchange", "onselect", "readOnly", "rows", "wrap"], "tr": ["align", "bgColor", "borderColor", "borderColorDark", "borderColorLight", "ch", "chOff", "height", "vAlign"], "ul": ["compact", "type"], "video": [], "winetest": []};
    const builtinNames = el => GENERIC_BUILTINS.concat(TAG_BUILTINS[String(el.localName).toLowerCase()] || []);
    const builtinNode = (el, name) => {
        const canonical = builtinNames(el).find(n => n.toLowerCase() === String(name).toLowerCase());
        if (canonical === undefined)
            return null;
        const special = attrOnlyNode(el, canonical) || aliasNode(el, canonical);
        if (special)
            return special;
        const real = [...realAttributes(el)].find(a => a.name.toLowerCase() === canonical.toLowerCase());
        if (real)
            return real;
        let byName = virtualAttrs.get(el);
        if (!byName)
            virtualAttrs.set(el, byName = new Map());
        let a = byName.get(canonical);
        if (!a) {
            byName.set(canonical, a = el.ownerDocument.createAttribute(canonical));
            attrState.set(a, { el, name: canonical });
        }
        return a;
    };
    const attrListCache = new WeakMap();
    const attrList = coll => {
        const el = attrOwners.get(coll);
        if (!el)
            return [...coll];
        if (documentMode(el.ownerDocument) === 8)
            return buildAttrList(el);
        const real = [...realAttributes(el)];
        const cached = attrListCache.get(el);
        if (cached && cached.real.length === real.length && cached.real.every((a, i) => a === real[i]))
            return cached.list;
        const list = buildAttrList(el);
        attrListCache.set(el, { real, list });
        return list;
    };
    const buildAttrList = el => {
        if (documentMode(el.ownerDocument) === 8) {
            const real = [...realAttributes(el)], lower = new Set(real.map(a => a.name.toLowerCase()));
            return ie8Defaults(el).filter(d => !lower.has(d[0].toLowerCase())).map(d => ie8Node(el, d[0])).concat(real,
                Object.keys(el).filter(k => ie8Expando(el, k) && !lower.has(k.toLowerCase())).map(k => ie8Node(el, k)));
        }
        if (documentMode(el.ownerDocument) < 9) {
            const names = builtinNames(el), lower = new Set(names.map(n => n.toLowerCase()));
            return names.map(n => builtinNode(el, n)).concat([...realAttributes(el)].filter(a => !lower.has(a.name.toLowerCase()) && !aliasNode(el, a.name)));
        }
        return attrOnlyNames(el).map(n => attrOnlyNode(el, n)).concat(aliasNames(el).map(p => aliasNode(el, p[0])),
            [...realAttributes(el)].filter(a => !attrOnlyNode(el, a.name) && !aliasNode(el, a.name)));
    };
    const attrCollections = new WeakMap(), attrSlots = new WeakMap();
    g.__lntDelete = (o, name) => Reflect.deleteProperty(Object(o), String(name));
    g.__lntDynamicName = (o, name) => {
        if (!((name in Object(o)) || g.__lntNamedItem(o, name)))
            return false;
        const el = attrOwners.get(o);
        if (!el || documentMode(el.ownerDocument) >= 9)
            return true;
        const node = o[name];
        if (!node || typeof node !== "object" || node.nodeType !== 2)
            return true;
        let slots = attrSlots.get(o);
        if (!slots)
            attrSlots.set(o, slots = []);
        let i = slots.indexOf(node);
        if (i < 0)
            slots.push(node), i = slots.length - 1;
        return "#attr" + i;
    };
    const attrCollection = el => {
        let c = attrCollections.get(el);
        if (c)
            return c;
        const target = {
            getNamedItem: name => namedAttr(c, String(name)),
            item: i => typeof i === "string" && !/^\d+$/.test(i) && documentMode(el.ownerDocument) < 9 ? namedAttr(c, i) : attrList(c)[i] ?? null,
        };
        const index = k => typeof k === "string" && /^\d+$/.test(k);
        const slot = k => {
            const n = typeof k === "string" && /^#attr\d+$/.test(k) ? (attrSlots.get(c) || [])[+k.slice(5)] : undefined;
            return n && attrList(c).includes(n) ? n : undefined;
        };
        c = new Proxy(target, {
            has: (t, k) => k in t || k === "length" || !!slot(k) || (index(k) ? +k < attrList(c).length : typeof k === "string" && !!(documentMode(el.ownerDocument) === 8 ? namedAttr(c, k) : realAttrNode(el, k))),
            get: (t, k) => k in t ? t[k] : k === "length" ? attrList(c).length : slot(k) ? slot(k) : index(k) ? attrList(c)[+k] : typeof k === "string" ? (documentMode(el.ownerDocument) === 8 ? namedAttr(c, k) : realAttrNode(el, k)) ?? undefined : undefined,
            ownKeys: () => attrList(c).map((a, i) => String(i)),
            getOwnPropertyDescriptor: (t, k) => index(k) && +k < attrList(c).length ? { configurable: true, enumerable: true, value: attrList(c)[+k] } : undefined,
        });
        attrOwners.set(c, el);
        attrCollections.set(el, c);
        return c;
    };
    const IE8_COLLECTION_DEFAULTS = {
        td: [["rowSpan", "1"], ["colSpan", "1"]], input: [["type", "text"]], area: [["shape", "rect"]],
        form: [["encType", "application/x-www-form-urlencoded"], ["method", "get"]], button: [["type", "submit", true]],
        iframe: [["frameBorder", "1"], ["scrolling", "auto"]], frame: [["frameBorder", "1"], ["scrolling", "auto"]], col: [["span", "1"]],
    };
    const ie8Defaults = el => IE8_COLLECTION_DEFAULTS[String(el.localName).toLowerCase()] || [];
    const ie8Expando = (el, k) => expandoProp(el, k) && !pageFunction(el[k]);
    const ie8Seen = new WeakMap(), ie8Tracked = new WeakSet(), ie8Names = new WeakMap();
    const ie8Removed = a => ie8Tracked.has(a) && !a.ownerElement && !attrState.has(a);
    const ie8Virtual = (el, name, kind, d) => {
        let byName = virtualAttrs.get(el);
        if (!byName)
            virtualAttrs.set(el, byName = new Map());
        const key = "8" + kind + name.toLowerCase();
        let a = byName.get(key);
        if (!a) {
            byName.set(key, a = el.ownerDocument.createAttribute(name));
            attrState.set(a, { el, name: kind === "default" ? d[0] : name, ie8: kind, value: d ? d[1] : undefined, specified: !!(d && d[2]) });
        }
        return a;
    };
    const byKind = (el, kind, lower) => !!virtualAttrs.get(el) && virtualAttrs.get(el).has("8" + kind + lower);
    const ie8Node = (el, name) => {
        const lower = name.toLowerCase();
        let seen = ie8Seen.get(el);
        if (!seen)
            ie8Seen.set(el, seen = new Map());
        let node = realAttrNode(el, name) || [...realAttributes(el)].find(a => a.name.toLowerCase() === lower) || null;
        if (node) {
            ie8Tracked.add(node);
            if (!ie8Names.has(node))
                ie8Names.set(node, name);
        }
        const d = node ? null : ie8Defaults(el).find(p => p[0].toLowerCase() === lower);
        if (d)
            node = ie8Virtual(el, name, "default", d);
        const key = node ? undefined : Object.keys(el).find(k => k.toLowerCase() === lower && ie8Expando(el, k));
        if (key !== undefined)
            node = ie8Virtual(el, key, "expando");
        if (!node && /^on[a-z]+$/.test(lower) && lower in el && (typeof el[lower] === "string" || byKind(el, "handler", lower)))
            node = ie8Virtual(el, lower, "handler");
        if (!node && seen.has(lower) && ie8Removed(seen.get(lower)))
            node = seen.get(lower);
        if (node && !attrState.has(node))
            seen.set(lower, node);
        return node;
    };
    const namedAttr = (coll, name) => {
        const el = attrOwners.get(coll);
        if (!el)
            return coll.getNamedItem(name);
        if (documentMode(el.ownerDocument) === 8)
            return ie8Node(el, name);
        const only = attrOnlyNode(el, name) || aliasNode(el, name);
        if (only)
            return only;
        const found = realAttrNode(el, name) || [...realAttributes(el)].find(a => a.name.toLowerCase() === name.toLowerCase());
        if (found || documentMode(el.ownerDocument) >= 8)
            return found || null;
        return virtualAttr(el, name) || builtinNode(el, name);
    };
    let ownTemplate = null;
    const expandoProp = (el, name) => {
        if (!Object.prototype.hasOwnProperty.call(el, name) || name.startsWith("__lnt"))
            return false;
        if (!ownTemplate)
            ownTemplate = doc().createElement("div");
        return !Object.prototype.hasOwnProperty.call(ownTemplate, name);
    };
    const ownExpando = (el, name) => {
        const lower = name.toLowerCase();
        return Object.keys(el).find(k => k.toLowerCase() === lower && expandoProp(el, k));
    };
    const virtualAttr = (el, name) => {
        const lower = name.toLowerCase();
        const key = ownExpando(el, name);
        const canonical = key !== undefined ? key : lower === "class" ? "class" : ATTR_PROPS.get(lower);
        if (canonical === undefined)
            return null;
        let byName = virtualAttrs.get(el);
        if (!byName)
            virtualAttrs.set(el, byName = new Map());
        let a = byName.get(canonical);
        if (!a) {
            byName.set(canonical, a = el.ownerDocument.createAttribute(canonical));
            attrState.set(a, { el, name: canonical });
        }
        return a;
    };
    const foreignNodes = new WeakMap();
    const attrRaw = a => {
        /* an attribute node of another document that this node lives from */
        const foreign = foreignNodes.get(a);
        if (foreign)
            return plain(foreign.value) ?? "";
        const info = attrState.get(a);
        if (info && info.only)
            return null;
        if (info && info.ie8 === "default")
            return info.value;
        if (info && info.ie8 === "expando")
            return String(info.el[info.name]);
        if (info && info.ie8 === "handler")
            return typeof info.el[info.name] === "string" ? info.el[info.name] : null;
        if (ie8Removed(a))
            return null;
        if (info && info.alias) {
            const v = aliasProp(info).call(info.el, 1, []);
            return v === null || v === undefined ? "" : v;
        }
        if (info && info.name === "class")
            return info.el.getAttribute("class") ?? "";
        if (info) {
            if (expandoProp(info.el, info.name))
                return info.el[info.name];
            const v = legacyAttribute(info.el, info.name, false);
            return v === undefined ? "" : v;
        }
        if (rawValues.has(a))
            return rawValues.get(a);
        const stored = a.ownerElement && storedExpando(a.ownerElement, a.name, false);
        if (stored)
            return stored.value;
        const typed = typedValues.get(a);
        return typed && typed.text === a.value ? typed.value : a.value;
    };
    const attrText = a => {
        const v = attrRaw(a);
        return v === undefined || v === null ? "" : String(v);
    };
    const setAttrRaw = (a, v) => {
        if (foreignNodes.has(a)) {
            foreignNodes.get(a).value = v === undefined || v === null ? "" : String(v);
            return;
        }
        const info = attrState.get(a);
        if (info && info.only)
            failWith(0x80020003);
        if (info && info.alias) {
            aliasProp(info).call(info.el, 2, [v]);
            return;
        }
        if (info) {
            if (expandoProp(info.el, info.name))
                info.el[info.name] = v;
            else
                setLegacyAttribute(info.el, info.name, v, false);
            return;
        }
        if (rawValues.has(a))
            rawValues.set(a, v);
        const el = documentMode(doc()) < 8 ? a.ownerElement : null, own = el ? ownExpando(el, a.name) : undefined;
        const store = own !== undefined && expandos.get(el);
        if (own !== undefined)
            el[own] = v;
        a.value = v === undefined || v === null ? "" : String(v);
        for (const key of store ? store.keys() : [])
            if (key.toLowerCase() === own.toLowerCase())
                store.set(key, { value: v, seen: el.getAttribute(key) });
    };
    const attrChildren = name => value(function () { return documentMode(this.ownerDocument || doc()) >= 9 ? this[name] : null; });
    const attrExpando = a => {
        const info = attrState.get(a);
        if (info)
            return expandoProp(info.el, info.name);
        const el = a.ownerElement;
        if (el && ownExpando(el, a.name) !== undefined)
            return true;
        return !!el && !ATTR_PROPS.has(a.name.toLowerCase()) && !propertyOf(el, a.name, false) && !(a.name in el);
    };
    const factoryValues = new WeakMap();
    g.__lntFactory = name => {
        if (replacedMembers.has(name))
            return g[name];
        const f = compat["IHTMLWindow2." + name].call(g, 1, []);
        factoryValues.set(f, name === "Option" ? "[object HTMLOptionElement]" : "[object HTMLImageElement]");
        return f;
    };
    g.__lntValue = o => {
        if (factoryValues.has(o))
            return factoryValues.get(o);
        if (o !== null && typeof o === "object" && o.nodeType === 1 && (o.localName === "a" || o.localName === "area"))
            return linkHref(o);
        if (o === g.location)
            return g.location.href;
        return "[object]";
    };

    const handlers = new WeakMap();
    const hostFunction = (value, withThis) => {
        const id = hostIds.get(plain(value));
        if (id === undefined)
            return value;
        const cache = withThis === "attached" ? attachedHandlers : withThis ? thisHandlers : hostHandlers;
        let fn = cache.get(id);
        if (!fn) {
            fn = withThis === "attached" ? function (...args) { return N.external(OP.callEx, id, "", ...args.map(a => ieViewSet.has(a) ? ieCopy(a) : a).map(plain)); }
               : withThis ? function (...args) { return N.external(OP.callThis, id, "", this, ...(documentMode(doc()) >= 9 ? args : []).map(plain)); }
                          : function (...args) { return N.external(OP.call, id, "", ...args.map(plain)); };
            cache.set(id, fn);
            handlers.set(fn, value);
        }
        return fn;
    };
    const hostHandlers = new Map(), thisHandlers = new Map(), attachedHandlers = new Map();
    const fromHost = value => (typeof value === "function" && handlers.has(value)) ? handlers.get(value) : value;
    const elements = list => tagged(list, "IHTMLElementCollection,IHTMLElementCollection2,IHTMLElementCollection3,IHTMLElementCollection4");
    const children = list => tagged(list, "IHTMLDOMChildrenCollection,IHTMLDOMChildrenCollection2");
    const doc = () => g.document;
    const byTag = (root, name) => {
        if (String(name) !== "!")
            return elements(root.querySelectorAll(String(name) === "*" ? "*" : String(name)));
        /* "!" is the tag of a comment node and of the document type, as the host exposes them */
        const found = [];
        const walk = node => {
            for (let child = node.firstChild; child; child = child.nextSibling) {
                if (child.nodeType === 8 || child.nodeType === 10)
                    found.push(child);
                else if (child.nodeType === 1)
                    walk(child);
            }
        };
        walk(root);
        return elements(found);
    };
    const value = (getter, setter) => {
        const member = function (kind, args) {
            if (kind === 1)
                return getter.call(this);
            if ((kind === 2 || kind === 3) && setter) {
                setter.call(this, args[0]);
                return undefined;
            }
            return missing();
        };

        member.__lntReadOnly = !setter;
        return member;
    };
    const method = fn => function (kind, args) { return kind === 0 ? fn.apply(this, args) : missing(); };
    const constant = c => value(() => c, () => {});
    const typed = (vt, v) => ({ __lntVt: vt, v });
    function staticNodeList(list) {
        if (!list || typeof list !== "object")
            return list;
        return new Proxy(list, { deleteProperty: (t, k) => typeof k === "string" && /^(0|[1-9]\d*)$/.test(k) && +k < t.length ? false : Reflect.deleteProperty(t, k) });
    }
    const defaultPorts = { "http:": "80", "https:": "443", "ftp:": "21" };
    const locationPort = u => u.hostname ? (u.port || defaultPorts[u.protocol] || null) : null;
    const locationPart = (name, get) => value(get, v => { g.location[name] = v; });
    let parentMode = 0;
    let browserPage = false;
    const uaCompatible = content => {
        const p = String(content || ""), space = c => c !== undefined && /\s/.test(c);
        const delimiter = c => c === undefined || c === ";" || c === "," || space(c);
        let i = 3, mode = 0, emulate = false;
        if (p.slice(0, 3).toLowerCase() !== "ie=")
            return null;
        do {
            let isEmulate = false;
            while (space(p[i])) i++;
            if (p.substr(i, 4).toLowerCase() === "edge") {
                if (delimiter(p[i + 4]))
                    mode = 11;
                break;
            }
            if (p.substr(i, 9).toLowerCase() === "emulateie") {
                i += 9;
                isEmulate = true;
            }
            const start = i;
            let version = 0;
            while (p[i] >= "0" && p[i] <= "9")
                version = version * 10 + (p.charCodeAt(i++) - 48);
            if (i === start || !delimiter(p[i]))
                break;
            const parsed = version < 7 ? 5 : Math.min(version, 11);
            if (mode < parsed) {
                mode = parsed;
                emulate = isEmulate;
            }
            while (space(p[i])) i++;
        } while (p[i++] === ",");
        return mode ? { mode, emulate } : null;
    };
    const hiddenDoctypes = new WeakMap();
    const standardsDoctype = d => {
        for (const node of d.childNodes || []) {
            if (node.nodeType !== 3)
                return node.nodeType === 10;
        }
        return false;
    };
    let shieldOff = 0;
    const shielded = new WeakSet();
    const reachable = (o, name) => {
        shieldOff++;
        try { return name in Object(o); } finally { shieldOff--; }
    };
    const shieldModeProps = (proto, since, hideValue = []) => {
        if (!proto || shielded.has(proto))
            return;
        shielded.add(proto);
        const base = Object.create(Object.getPrototypeOf(proto));
        for (const name of Object.keys(since)) {
            const d = Object.getOwnPropertyDescriptor(proto, name);
            if (d && d.configurable) {
                Object.defineProperty(base, name, d);
                delete proto[name];
            }
        }
        const hiddenNow = k => typeof k === "string" && !shieldOff && !!g.document &&
            Object.prototype.hasOwnProperty.call(since, k) && documentMode(g.document) < since[k];
        Object.setPrototypeOf(proto, new Proxy(base, {
            has: (t, k) => !hiddenNow(k) && k in t,
            get: (t, k, r) => hideValue.includes(k) && hiddenNow(k) ? undefined : Reflect.get(t, k, r),
            getPrototypeOf: t => t,
        }));
    };
    let documentModes = null, documentModeBusy = 0;
    /* The mode changes only by a mutation of the doctype or a meta element: an observer of these clears the cache */
    let modeObserver = null, modeStamp = 0, documentModesAt = 0, modeReading = null, modeProvisional = 7;
    const modeLast = new WeakMap();
    const modeChanged = count => {
        modeStamp += count;
        if (count && documentModes && documentModesAt < modeStamp)
            documentModes = null;
    };
    const documentMode = d => {
        if (!documentModes) {
            const observed = d === g.document && renderObserverClass;
            if (observed) {
                if (!modeObserver)
                    modeObserver = new renderObserverClass(modeChanged);
                /* a mutation before this read is seen by the read itself */
                modeStamp += modeObserver.takeRecords().length;
                documentModesAt = modeStamp;
            } else
                Promise.resolve().then(() => { documentModes = null; });
            documentModes = new Map();
            if (observed)
                try { modeObserver.observe(d, { attributes: true, attributeFilter: ["http-equiv", "content"], childList: true, subtree: true }); } catch (e) {}
        }
        let mode = documentModes.get(d);
        if (mode === undefined) {
            /* Page methods are host objects below mode 9; while the mode is read they stay functions */
            /* A read of the mode while it is being read answers the old mode: it would never end otherwise */
            if (modeReading === d)
                return modeProvisional;
            modeReading = d;
            modeProvisional = modeLast.has(d) ? modeLast.get(d) : 7;
            documentModeBusy++;
            try { mode = documentModeNow(d); } finally { documentModeBusy--; modeReading = null; }
            modeLast.set(d, mode);
            if (documentModes)
                documentModes.set(d, mode);
            if (d === g.document)
                scriptLegacyFlag = mode < 9;
        }
        return mode;
    };
    /* modesAgain has no caller in the tree: the JS gate calls it before each entry point */
    const modesAgain = () => { if (modeObserver) modeChanged(modeObserver.takeRecords().length); else documentModes = null; };
    const documentModeNow = d => {
        if (browserPage)
            return 11;
        if (parentMode >= 9 && d === g.document)
            return parentMode;
        const standards = !!(hiddenDoctypes.has(d) ? hiddenDoctypes.get(d) : d.doctype) && standardsDoctype(d);
        for (const meta of d.querySelectorAll ? d.querySelectorAll("meta[http-equiv]") : []) {
            if (String(meta.getAttribute("http-equiv")).toLowerCase() !== "x-ua-compatible")
                continue;
            const parsed = uaCompatible(meta.getAttribute("content"));
            if (parsed)
                return parsed.emulate && parsed.mode < 10 && !standards ? 5 : parsed.mode;
        }
        return standards ? 7 : 5;
    };
    g.__lntDocumentMode = () => g.document ? documentMode(g.document) : 11;
    const conditionalTrue = (expr, version) => {
        const m = /^\s*(!?)\s*(lte|lt|gte|gt)?\s*IE\s*(\d+(?:\.\d+)?)?\s*$/i.exec(expr);
        if (!m)
            return false;
        const n = m[3] === undefined ? null : parseFloat(m[3]);
        const op = (m[2] || "").toLowerCase();
        const r = n === null ? true : op === "lt" ? version < n : op === "lte" ? version <= n :
                  op === "gt" ? version > n : op === "gte" ? version >= n : version === Math.floor(n);
        return m[1] ? !r : r;
    };
    const conditionalComments = d => {
        if (browserPage)
            return;
        const found = [];
        const walk = node => {
            for (let c = node.firstChild; c; c = c.nextSibling) {
                if (c.nodeType === 8 && /^\[if\s[^\]]*\]>[\s\S]*<!\[endif\]$/i.test(c.data))
                    found.push(c);
                else if (c.nodeType === 1)
                    walk(c);
            }
        };
        walk(d);
        for (const c of found) {
            const source = "<!--" + c.data + "-->", html = conditionalMarkup(d, source);
            if (html === source)
                continue;
            const t = d.createElement("template");
            t.innerHTML = html;
            for (const n of [...(t.content || t).childNodes])
                c.parentNode.insertBefore(n, c);
            c.parentNode.removeChild(c);
        }
    };
    const conditionalMarkup = (d, v) => {
        if (typeof v !== "string" || !v.includes("<!--[if"))
            return v;
        const mode = documentMode(d);
        if (mode >= 10)
            return v;
        const uaMeta = [...(d.querySelectorAll ? d.querySelectorAll("meta[http-equiv]") : [])]
            .some(meta => String(meta.getAttribute("http-equiv")).toLowerCase() === "x-ua-compatible");
        const version = mode === 5 && !uaMeta ? 7 : mode;
        return v.replace(/<!--\[if\s+([^\]]*)\]>([\s\S]*?)<!\[endif\]-->/gi, (all, expr, body) => conditionalTrue(expr, version) ? body : "");
    };
    const insertAt = (node, where, item) => {
        switch (String(where).toLowerCase()) {
            case "beforebegin": node.parentNode && node.parentNode.insertBefore(item, node); break;
            case "afterbegin": node.insertBefore(item, node.firstChild); break;
            case "beforeend": node.appendChild(item); break;
            case "afterend": node.parentNode && node.parentNode.insertBefore(item, node.nextSibling); break;
            default: throw new Error("invalid position");
        }
        return item;
    };
    const fireIE = function (type, event) {
        const fired = ieEvent(eventName(type), {});
        ieFired.add(fired);
        if (!createdEvents.has(event))
            return dispatchIE(this, fired);
        event.type = eventName(type);
        event.srcElement = this.nodeType === 1 ? this : null;
        return dispatchIE(this, fired, event);
    };
    const storedProp = name => value(function () { return fromHost(this[name] === undefined ? null : this[name]); },
                                     function (v) { this[name] = hostFunction(v, true); });
    const handlerProp = name => function (kind, args) {
        if (!isEventNode(this))
            return storedProp(name).call(this, kind, args);
        const type = name.slice(2);
        if (this !== g && this.nodeType === 1 && bodyForwards(type) && /^(body|frameset)$/.test(this.localName) && !this.isConnected)
            return kind === 0 ? missing() : undefined;
        if (kind === 1)
            return fromHost(getHandler(this, type));
        if (kind === 2 || kind === 3) {
            if (!args.length && quirks())
                return missing();
            setHandler(this, type, args.length ? hostFunction(args[0], true) : null);
            return undefined;
        }
        return missing();
    };
    const propertyChanged = (el, name) => {
        try { dispatchIE(el, ieEvent("propertychange", { propertyName: name })); }
        catch (e) { N.report("propertychange: " + e); }
    };
    const shownText = node => [...node.childNodes].map(n => n.nodeType === 3 ? n.data
        : n.nodeType === 1 && !/^(script|style)$/i.test(n.localName) ? shownText(n) : "").join("");
    g.__lntText = () => g.document && g.document.body ? shownText(g.document.body) : "";
    let loadInfo = {};
    let windowState = { opener: null, status: "", defaultStatus: "" };
    const goPart = (part, v) => {
        const next = new URL(pageUrl.href);
        next[part] = String(v);
        go(next.href);
    };
    const cookieText = () => {
        const text = N.cookie(pageUrl.href);
        return text === null || text === undefined ? "" : String(text);
    };
    const setCookie = v => { N.cookie(pageUrl.href, String(v)); };
    const docStates = new WeakMap();
    const docState = d => {
        if (!docStates.has(d))
            docStates.set(d, { designMode: loadInfo.designMode && d === doc() ? "On" : "Inherit", expando: true, charset: "utf-8",
                               defaultCharset: "windows-1252", domain: null, enableDownload: true, baseUrl: "",
                               inheritStyleSheets: true, selection: null, selectionObject: null, typing: {} });
        return docStates.get(d);
    };
    g.__lntExpando = () => !g.document || docState(g.document).expando;
    const putDomain = function (v) {
        const host = String(g.location.hostname).toLowerCase(), want = String(v).toLowerCase();
        if (!want.includes(".") || want.startsWith(".") || !(host === want || host.endsWith("." + want)))
            failWith(0x80070057);
        docState(this).domain = String(v);
    };
    const markupContainers = new WeakSet();
    const markupContainer = () => {
        const container = doc().createDocumentFragment();
        markupContainers.add(container);
        return tagged(container, "IHTMLDocument,IHTMLDocument2,IHTMLDocument3,IHTMLDocument4,IHTMLDocument5,IHTMLDocument6," +
                                 "IHTMLDocument7,IDocumentSelector");
    };
    const parseMarkup = html => {
        const container = markupContainer(), root = doc().createElement("html");
        root.innerHTML = "<head><title></title></head><body></body>";
        container.appendChild(root);
        root.querySelector("body").innerHTML = String(html);
        return container;
    };
    const memberOf = (o, name) => {
        if (!reachable(o, name))
            missing();
        return o[name];
    };
    const pad2 = n => String(n).padStart(2, "0");
    const stamp = (date, utc, withTime) => {
        const parts = (utc ? ["getUTCFullYear", "getUTCMonth", "getUTCDate", "getUTCHours", "getUTCMinutes", "getUTCSeconds"]
                           : ["getFullYear", "getMonth", "getDate", "getHours", "getMinutes", "getSeconds"]).map(name => date[name]());
        return pad2(parts[1] + 1) + "/" + pad2(parts[2]) + "/" + parts[0] +
               (withTime ? " " + pad2(parts[3]) + ":" + pad2(parts[4]) + ":" + pad2(parts[5]) : "");
    };
    const fileInfo = () => /^file:/i.test(pageUrl.href) ? N.fileInfo(pageUrl.href) : null;
    const headerModified = () => {
        const time = loadInfo.lastModified ? Date.parse(loadInfo.lastModified) : NaN;
        return time === time ? new Date(time) : null;
    };
    let loadTime = Date.now();
    const lastModified = () => {
        const file = fileInfo(), header = headerModified();
        return file ? stamp(new Date(file[2]), true, true) : stamp(header || new Date(loadTime), false, true);
    };
    const fileModifiedDate = () => {
        const file = fileInfo(), header = headerModified();
        return file ? stamp(new Date(file[2]), true, false) : header ? stamp(header, false, false) : "";
    };
    const fileCreatedDate = () => {
        const file = fileInfo();
        return file ? stamp(new Date(file[1]), true, false) : "";
    };
    const fileUpdatedDate = () => {
        const time = N.cacheDate(pageUrl.href);
        return time === null ? "" : stamp(new Date(time), true, false);
    };
    const fileSize = () => {
        const file = fileInfo();
        return file ? String(file[0]) : loadInfo.fileSize >= 0 ? String(loadInfo.fileSize) : "";
    };

    const boxOf = el => {
        const id = el && el.nodeType === 1 ? lntIds.get(el) : undefined;
        return id === undefined ? null : N.box(id);
    };
    const offsetParentOf = (el, box) => {
        if (!box || box[7] || /^(body|html)$/.test(el.localName))
            return null;
        for (let parent = el.parentElement; parent; parent = parent.parentElement) {
            if (parent.localName === "body")
                return parent;
            const parentBox = boxOf(parent);
            if ((parentBox && parentBox[6]) || (!box[6] && /^(td|th|table)$/.test(parent.localName)))
                return parent;
        }
        return null;
    };
    const layoutOf = el => {
        N.measure();
        const box = boxOf(el);
        if (!box)
            return { parent: null, left: 0, top: 0, width: 0, height: 0 };
        const parent = offsetParentOf(el, box), parentBox = parent && boxOf(parent);
        let left = box[0], top = box[1];
        for (let inner = box, outer = el; !inner || !inner[7]; ) {
            outer = outer.parentElement;
            if (!outer)
                break;
            inner = boxOf(outer);
            if (inner) {
                left += inner[17];
                top += inner[18];
            }
            if (outer === parent)
                break;
        }
        if (parentBox && !(parent.localName === "body" && !parentBox[6])) {
            left -= parentBox[0] + parentBox[4];
            top -= parentBox[1] + parentBox[5];
        }
        /* in quirks mode the body is at least as high as the window */
        const least = el.localName === "body" && el === doc().body && documentMode(doc()) === 5 ? g.innerHeight : 0;
        return { parent, left: Math.round(left), top: Math.round(top), width: Math.round(box[2]), height: Math.max(Math.round(box[3]), least) };
    };
    /* how far a view from start with the given length moves to show an element (CSSOM View, scroll an element into view) */
    const scrollDistance = (align, start, length, at, size) => {
        const before = at - start, after = at + size - (start + length);
        if (align === "nearest") {
            if ((before >= 0 && after <= 0) || (before <= 0 && after >= 0))
                return 0;
            align = (before < 0) === (size <= length) ? "start" : "end";
        }
        return align === "end" ? after : align === "center" ? (before + after) / 2 : before;
    };
    const scrollToElement = (el, how) => {
        const options = how !== null && typeof how === "object" ? how : {};
        const block = how === false ? "end" : options.block || "start", inline = options.inline || "nearest";
        const scroll = N.measure();
        let box = boxOf(el);
        if (!box)
            return;
        for (let outer = el.parentElement; outer; outer = outer.parentElement) {
            const port = boxOf(outer);
            if (!port || (port[15] <= port[13] && port[16] <= port[14]))
                continue;
            const right = scrollDistance(inline, port[0] + port[4], port[13], box[0], box[2]);
            const down = scrollDistance(block, port[1] + port[5], port[14], box[1], box[3]);
            if (Math.round(right) || Math.round(down)) {
                N.scroll(Math.round(port[17] + right), Math.round(port[18] + down), lntIds.get(outer));
                N.measure();
                box = boxOf(el);
                if (!box)
                    return;
            }
        }
        N.scroll(scroll[0], Math.max(0, Math.round(scroll[1] + scrollDistance(block, scroll[1], g.innerHeight, box[1], box[3]))));
    };
    const paintOrder = rows => {
        const boxed = new Map(), order = [];
        let seq = 0;
        for (const row of rows) {
            const el = find(row[0]);
            if (el)
                boxed.set(el, row);
        }
        const flow = () => ({ blocks: [], floats: [], inlines: [] });
        const collect = (el, into, context) => {
            for (const child of el.children) {
                const row = boxed.get(child);
                if (row && row[6]) {
                    if (row[7] === null) {
                        const unit = flow();
                        context.zero.push({ el: child, unit });
                        collect(child, unit, context);
                    } else {
                        const list = row[7] < 0 ? context.negative : row[7] > 0 ? context.positive : context.zero;
                        list.push({ el: child, z: row[7], at: seq++ });
                    }
                } else if (row && (row[8] === 1 || row[8] === 3)) {
                    const unit = flow();
                    (row[8] === 1 ? into.floats : into.inlines).push({ el: child, unit });
                    collect(child, unit, context);
                } else {
                    if (row)
                        (row[8] === 2 ? into.inlines : into.blocks).push({ el: child });
                    collect(child, into, context);
                }
            }
        };
        const paintFlow = unit => {
            for (const item of [...unit.blocks, ...unit.floats, ...unit.inlines]) {
                order.push(item.el);
                if (item.unit)
                    paintFlow(item.unit);
            }
        };
        const byZ = (a, b) => a.z - b.z || a.at - b.at;
        const paintContext = el => {
            const context = Object.assign(flow(), { negative: [], zero: [], positive: [] });
            collect(el, context, context);
            if (boxed.has(el))
                order.push(el);
            for (const item of context.negative.sort(byZ))
                paintContext(item.el);
            paintFlow(context);
            for (const item of context.zero) {
                if (item.unit) {
                    order.push(item.el);
                    paintFlow(item.unit);
                } else {
                    paintContext(item.el);
                }
            }
            for (const item of context.positive.sort(byZ))
                paintContext(item.el);
        };
        if (doc() && doc().documentElement)
            paintContext(doc().documentElement);
        return order.map(el => [el, boxed.get(el)]);
    };
    const elementAt = (x, y) => {
        const scroll = N.measure();
        let hit = null;
        for (const [el, [, left, top, width, height, fixed]] of paintOrder(N.boxes())) {
            const px = fixed ? x : x + scroll[0], py = fixed ? y : y + scroll[1];
            if (px >= left && py >= top && px < left + width && py < top + height)
                hit = el;
        }
        return hit;
    };
    const isTextEdit = el => /^(body|button|textarea)$/.test(el.localName) || (el.localName === "input" &&
        /^(button|hidden|password|reset|submit|text)$/.test(String(el.getAttribute("type") || "text").toLowerCase()));
    const parentTextEdit = el => {
        for (let parent = el.parentElement; parent; parent = parent.parentElement)
            if (isTextEdit(parent))
                return parent;
        return null;
    };

    const plugins = new WeakMap();
    const pluginSeparator = String.fromCharCode(31), pluginPair = String.fromCharCode(30);
    const pluginClass = el => {
        const match = /^\s*clsid:\s*\{?([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})\}?\s*$/i.exec(el.getAttribute("classid") || "");
        return match ? "{" + match[1] + "}" : null;
    };
    const pluginPixels = v => { const n = parseInt(v, 10); return isNaN(n) ? 0 : n; };
    const pluginConnected = el => !!(g.document && g.document.documentElement && g.document.documentElement.contains(el));
    const activatePlugin = el => {
        if (!plugins.has(el) || !pluginConnected(el))
            return;
        /* FIXME: the control is placed at the view origin instead of the element's layout box */
        N.external(OP.pluginActivate, g.__lntRef(el), "", 0, 0, pluginPixels(el.getAttribute("width")), pluginPixels(el.getAttribute("height")));
    };
    const activatePlugins = node => {
        if (node && node.nodeType === 1) {
            if (node.localName === "object")
                activatePlugin(node);
            for (const el of node.querySelectorAll("object"))
                activatePlugin(el);
        }
    };
    let pluginInsertion = false;
    const watchPluginInsertion = el => {
        if (pluginInsertion)
            return;
        pluginInsertion = true;
        let proto = el;
        while (proto && !Object.prototype.hasOwnProperty.call(proto, "appendChild"))
            proto = Object.getPrototypeOf(proto);
        if (!proto)
            return;
        const append = proto.appendChild, insert = proto.insertBefore;
        proto.appendChild = function (node) { const r = append.call(this, node); activatePlugins(node); return r; };
        proto.insertBefore = function (node, ref) { const r = insert.call(this, node, ref); activatePlugins(node); return r; };
    };
    const pluginProxy = (el, host) => {
        const proto = Object.getPrototypeOf(el);
        Object.setPrototypeOf(el, new Proxy(proto, {
            get: (t, k, r) => typeof k !== "string" || reachable(t, k) || /^(_|lnt)/.test(k) ? Reflect.get(t, k, r) :
                hostKinds.has(host) && k !== "then" ? member(hostIds.get(host), hostKinds.get(host), k, N.methodRead(true)) : host[k],
            has: (t, k) => k in t,
        }));
    };
    const createPlugin = (el, parsed) => {
        const clsid = pluginClass(el);
        if (plugins.has(el) || !clsid)
            return;
        const params = [...el.children].filter(c => c.localName === "param")
            .map(c => (c.getAttribute("name") || "") + pluginPair + (c.getAttribute("value") || "")).join(pluginSeparator);
        const attached = pluginConnected(el);
        const host = N.external(OP.plugin, 0, clsid, el, params, (parsed ? 1 : 0) | (attached ? 2 : 0),
                                pluginPixels(el.getAttribute("width")), pluginPixels(el.getAttribute("height")));
        if (host === null || host === undefined)
            return;
        plugins.set(el, host === true ? null : host);
        if (host !== true)
            pluginProxy(el, host);
        watchPluginInsertion(el);
        activatePlugin(el);
    };
    const eventScript = script => script.hasAttribute("for") && script.hasAttribute("event");
    const bindPluginEvents = document => {
        const scripts = [...document.querySelectorAll("script")].filter(eventScript);
        for (const el of document.querySelectorAll("object")) {
            if (!plugins.has(el) || !el.id)
                continue;
            const args = [];
            for (const script of scripts) {
                if (script.getAttribute("for").trim() !== el.id)
                    continue;
                const match = /^\s*([\w$]+)\s*(?:\(([^)]*)\))?\s*$/.exec(script.getAttribute("event"));
                if (!match)
                    continue;
                const names = match[2] ? match[2].split(",").map(n => n.trim()).filter(Boolean) : [];
                try { args.push(match[1], new Function(...names, script.textContent)); }
                catch (e) { N.report("event script: " + e); }
            }
            if (args.length)
                N.external(OP.pluginEvents, g.__lntRef(el), "", ...args);
        }
    };
    const pluginElementSetup = document => {
        const proto = Object.getPrototypeOf(document.createElement("object"));
        if (!proto || Object.prototype.hasOwnProperty.call(proto, "classid"))
            return;
        Object.defineProperty(proto, "classid", { configurable: true, enumerable: true,
            get() { return this.getAttribute("classid") ?? ""; },
            set(v) { this.setAttribute("classid", String(v)); if (this.localName === "object") createPlugin(this, false); } });
    };
    const namedElement = name => {
        const d = g.document;
        if (!d || !pageFunction(d.getElementById) || name === "")
            return null;
        return d.getElementById(name);
    };
    const NAMED_TAGS = new Set(["applet", "embed", "form", "iframe", "img", "object"]);
    const namedNodes = d => allNodes(d).filter(e => NAMED_TAGS.has(e.localName));
    const documentNamed = (d, name) => namedNodes(d)
        .find(e => e.getAttribute("name") === name || (e.getAttribute("id") === name && (e.localName === "object" || e.localName === "applet" || e.hasAttribute("name")))) ?? null;
    const documentNames = d => [...new Set(namedNodes(d).filter(e => e.hasAttribute("name")).map(e => e.getAttribute("name")))];
    g.__lntNamedItem = (o, name) => {
        if (!o || o.nodeType !== 9 || !pageFunction(o.querySelectorAll) || !documentNamed(o, name))
            return false;
        Object.defineProperty(o, name, { configurable: true, enumerable: false, get: () => documentNamed(o, name) ?? undefined });
        return true;
    };
    const noteNames = (names, node, deep) => {
        for (const el of deep ? [node, ...allNodes(node)] : [node]) {
            if (el.nodeType !== 1)
                continue;
            names.add(el.getAttribute("id"));
            names.add(el.getAttribute("name"));
        }
    };
    const mayBeNamed = (d, name) => {
        const watch = renderWatch(d);
        if (!watch.observer)
            return true;
        noteRecords(watch, watch.observer.takeRecords());
        if (!watch.names)
            noteNames(watch.names = new Set(), d, true);
        return watch.names.has(name);
    };
    const pageNamed = name => {
        const d = g.document;
        if (typeof name !== "string" || name === "" || name.startsWith("__lnt") || !d || !mayBeNamed(d, name))
            return null;
        /* TODO: elements that share a name are an HTMLCollection in browsers */
        const el = d.getElementById(name) ?? namedNodes(d).find(e => e.localName !== "applet" && e.getAttribute("name") === name);
        return (el && el.localName === "iframe" && el.id !== name ? el.contentWindow : el) ?? null;
    };
    const installNamedElements = () => {
        let name = g.name === undefined ? "" : String(g.name);
        Object.defineProperty(g, "name", { configurable: true, enumerable: true, get: () => name, set: v => { name = String(v); } });
        Object.setPrototypeOf(g, new Proxy(Object.create(Object.getPrototypeOf(g)), {
            get: (t, k, r) => k in t ? Reflect.get(t, k, r) : pageNamed(k) ?? undefined,
            has: (t, k) => k in t || pageNamed(k) !== null,
        }));
    };
    const namedGlobals = new Set();
    g.__lntNameElements = document => {
        if (browserPage)
            return;
        for (const el of document.querySelectorAll("[id]")) {
            const id = el.id;
            if (!id || /^(_|lnt)/.test(id) || (id in g && !namedGlobals.has(id)))
                continue;
            namedGlobals.add(id);
            /* FIXME: elements are exposed as globals only when a script element runs, not as they are added */
            Object.defineProperty(g, id, { configurable: true, enumerable: false,
                get: () => namedElement(id) ?? undefined,
                set: v => { namedGlobals.delete(id); Object.defineProperty(g, id, { configurable: true, enumerable: true, writable: true, value: v }); } });
        }
    };
    const resourceLoads = url => {
        try {
            if (/^https?:/i.test(url)) {
                const result = N.request("GET", url, "", null);
                return !!result && result.status >= 200 && result.status < 300;
            }
            if (/^(file|res):/i.test(url))
                return N.fetch(url) != null;
        } catch (e) {}
        return false;
    };
    const loadStylesheet = el => {
        if (!/(^|\s)stylesheet(\s|$)/i.test(el.getAttribute("rel") || ""))
            return;
        const href = el.getAttribute("href");
        const url = href ? absoluteUrl(href) : "";
        unloadedSheets.add(el);
        addTimer(() => {
            if (el.getAttribute("href") !== href)
                return;
            const finish = ok => {
                if (ok) {
                    N.stylesheet(href, "");
                    unloadedSheets.delete(el);
                    linkedTexts.delete(url);
                }
                const event = ieEvent(ok ? "load" : "error", {});
                if (!el.isConnected)
                    sources.set(event, null);
                dispatchIE(el, event);
            };
            if (!browserPage || !/^https?:/i.test(url) ||
                !inBackground(id => N.request("GET", url, "", null, id), result => finish(!!result && result.status >= 200 && result.status < 300)))
                finish(resourceLoads(url));
        }, 0, [], false);
    };
    const imageCache = new Set();
    const imageStates = new WeakMap();
    const scriptStates = new WeakMap();
    const createdEvents = new WeakSet();
    const createdEventIfaces = new WeakMap();
    const CREATED_EVENT_IFACES = {
        event: "IDOMEvent", uievent: "IDOMEvent,IDOMUIEvent", mouseevent: "IDOMEvent,IDOMUIEvent,IDOMMouseEvent",
        keyboardevent: "IDOMEvent,IDOMUIEvent,IDOMKeyboardEvent", customevent: "IDOMEvent,IDOMCustomEvent",
    };
    const eventViews = new WeakMap();
    let imagesPending = 0, imagesActive = 0, imagesStarted = false, inBackground = null;
    const imageQueue = [];
    const nextImages = () => {
        while (imagesActive < 6 && imageQueue.length) {
            const [url, done] = imageQueue.shift();
            imagesActive++;
            const finish = result => {
                imagesActive--;
                nextImages();
                done(result);
            };
            if (!inBackground(id => N.loadImage(url, id), finish))
                addTimer(finish, 0, [null], false);
        }
    };
    const loadImage = (el, done) => {
        const src = el.getAttribute("src");
        const url = src ? absoluteUrl(src) : "";
        const state = { complete: false };
        imageStates.set(el, state);
        const finish = (ok, size) => {
            if (imageStates.get(el) !== state) {
                if (size !== undefined && done)
                    done();
                return;
            }
            state.complete = true;
            if (ok) {
                imageCache.add(url);
                state.size = size || N.imageSize(url);
            }
            try {
                const event = ieEvent(ok ? "load" : "error", {});
                if (!el.isConnected)
                    sources.set(event, null);
                dispatchIE(el, event);
            }
            finally { if (done) done(); }
        };
        if (url && imageCache.has(url) && documentMode(el.ownerDocument || g.document) < 9) {
            finish(true);
            return;
        }
        addTimer(() => {
            if (imageStates.get(el) !== state) {
                if (done)
                    done();
                return;
            }
            if (browserPage && /^(https?|data):/i.test(url)) {
                imageQueue.push([url, result => finish(!!result, result ? [result.width, result.height] : null)]);
                nextImages();
            } else
                finish(resourceLoads(url));
        }, 0, [], false);
    };
    const imageElement = el => el.localName === "img" ||
        (el.localName === "input" && String(el.getAttribute("type") || "").toLowerCase() === "image");
    g.__lntImageComplete = el => { const state = imageStates.get(el); return state ? state.complete : false; };
    /* an attribute gives the size, the other one follows the proportions of the picture */
    const imageLength = (el, axis) => {
        const given = ["width", "height"].map(name => parseInt(rawAttribute(el, name), 10));
        if (given[axis] >= 0)
            return given[axis];
        const size = (imageStates.get(el) || {}).size || [0, 0];
        return given[1 - axis] >= 0 && size[1 - axis] > 0 ? Math.round(size[axis] * given[1 - axis] / size[1 - axis]) : size[axis];
    };
    const LEGACY_TAGS = new Set(("a abbr acronym address applet area b base basefont bdo bgsound big blockquote body br button caption " +
        "center cite code col colgroup comment custom dd del dfn dir div dl dt em embed fieldset font form frame frameset h1 h2 h3 h4 h5 h6 " +
        "head hr html i iframe img input ins isindex kbd label legend li link listing map marquee menu meta nextid nobr noembed noframes " +
        "noscript object ol optgroup option p param plaintext pre q rt ruby s samp script select small span strike strong style sub sup " +
        "table tbody td textarea tfoot th thead title tr tt u ul var wbr xml xmp").split(" "));
    const legacyBlank = node => node.nodeType === 3 && /^[ \t\r\n\f]*$/.test(node.data);
    const legacyMarkup = (root, legacy) => {
        const all = [root, ...root.querySelectorAll("*")];
        for (const table of all.filter(e => e.localName === "table")) {
            let body = null;
            for (const child of [...table.childNodes]) {
                if (child.nodeType === 1 && child.localName === "tr") {
                    if (!body)
                        body = table.insertBefore(table.ownerDocument.createElement("tbody"), child);
                    body.appendChild(child);
                } else if (child.nodeType === 1 || !legacyBlank(child)) {
                    body = null;
                }
            }
        }
        if (!legacy)
            return;
        for (const el of all.slice(1))
            if (!LEGACY_TAGS.has(el.localName) && !el.localName.includes(":"))
                while (el.lastChild)
                    el.parentNode.insertBefore(el.lastChild, el.nextSibling);
        for (const el of [root, ...root.querySelectorAll("table,thead,tbody,tfoot,tr,td,th")]) {
            if (/^(table|thead|tbody|tfoot|tr)$/.test(el.localName)) {
                for (const child of [...el.childNodes])
                    if (legacyBlank(child))
                        el.removeChild(child);
            } else if (/^t[dh]$/.test(el.localName)) {
                while (el.firstChild && legacyBlank(el.firstChild))
                    el.removeChild(el.firstChild);
                while (el.lastChild && legacyBlank(el.lastChild))
                    el.removeChild(el.lastChild);
            }
        }
    };
    let legacyReading = 0, legacyModes = null, attributeSet = null, attributeRemove = null, attributeGet = null;
    const legacyModeOf = el => {
        const d = el.ownerDocument || g.document;
        if (!legacyModes) {
            legacyModes = new Map();
            Promise.resolve().then(() => { legacyModes = null; });
        }
        if (!legacyModes.has(d)) {
            legacyReading++;
            try { legacyModes.set(d, documentMode(d)); }
            finally { legacyReading--; }
        }
        return legacyModes.get(d);
    };
    const propertyOnly = new WeakSet();
    var plainAttributes = null, plainAttrNode = null, plainAttrDepth = 0;
    function realAttributes(el) { return plainAttributes && el && el.nodeType === 1 ? plainAttributes.call(el) : el.attributes; }
    function realAttrNode(el, name) { return (plainAttrNode || el.getAttributeNode).call(el, name); }
    const legacyNames = new WeakMap();
    const legacyDescriptor = (o, name) => {
        for (let p = o; p && p !== Object.prototype; p = Object.getPrototypeOf(p)) {
            const d = Object.getOwnPropertyDescriptor(p, name);
            if (d)
                return d;
        }
        return undefined;
    };
    const legacyProperty = (el, name, exact) => {
        if (exact)
            return legacyDescriptor(el, name) ? name : null;
        const lower = name.toLowerCase();
        for (let p = Object.getPrototypeOf(el); p && p !== Object.prototype; p = Object.getPrototypeOf(p)) {
            let names = legacyNames.get(p);
            if (!names) {
                names = new Map();
                for (const n of Object.getOwnPropertyNames(p))
                    if (!names.has(n.toLowerCase()))
                        names.set(n.toLowerCase(), n);
                legacyNames.set(p, names);
            }
            if (names.has(lower))
                return names.get(lower);
        }
        return Object.getOwnPropertyNames(el).find(n => n.toLowerCase() === lower) ?? null;
    };
    const nativeSource = (fn, name) => {
        if (!Object.prototype.hasOwnProperty.call(fn, "toString"))
            Object.defineProperty(fn, "toString", { configurable: true, writable: true, value: function () {
                return documentMode(g.document) < 9 ? "\nfunction " + name + "() {\n    [native code]\n}\n" : Function.prototype.toString.call(fn);
            } });
    };
    const legacyBound = new WeakMap();
    /* An HTMLCollection from mode 9 on (documentmode builtin_toString) */
    const collectionTag = (fn, name) => name !== "getElementsByTagName" || fn.__lntCollectionTag ? fn : Object.assign(function (...args) {
        const r = fn.apply(this, args);
        if (r && typeof r === "object" && documentMode(this.ownerDocument || g.document) >= 9 && Object.prototype.toString.call(r) === "[object NodeList]")
            try {
                Object.defineProperty(r, Symbol.toStringTag, { configurable: true, value: "HTMLCollection" });
                Object.defineProperty(r, "toString", { configurable: true, writable: true, value: () => "[object HTMLCollection]" });
            } catch (e) {}
        return r;
    }, { __lntCollectionTag: true });
    const ownerBound = (owner, name) => {
        const d = Object.getOwnPropertyDescriptor(owner, name);
        if (!d || typeof d.value !== "function")
            return;
        const fn = collectionTag(d.value, name);
        Object.defineProperty(owner, name, { configurable: true, enumerable: d.enumerable,
            get() {
                if (this === owner || documentMode(this.ownerDocument || g.document) >= 9)
                    return fn;
                let methods = legacyBound.get(this);
                if (!methods)
                    legacyBound.set(this, methods = new Map());
                if (!methods.has(name))
                    methods.set(name, hostMethod(fn.bind(this)));
                return methods.get(name);
            },
            set(v) { Object.defineProperty(this, name, { configurable: true, enumerable: true, writable: true, value: v }); } });
    };
    const legacyAttributeOwners = new WeakSet(), legacyRemoveOwners = new WeakSet(), imageLoadProtos = new WeakSet();
    const ie8DefaultAttributes = {
        td: { rowspan: "1", colspan: "1" }, input: { type: "text", disabled: "", checked: "" }, area: { shape: "rect" }, a: { shape: "" },
        form: { enctype: "application/x-www-form-urlencoded", method: "get" }, button: { type: "submit" },
        iframe: { frameborder: "1", scrolling: "auto" }, frame: { frameborder: "1", scrolling: "auto" }, col: { span: "1" },
    };
    const inputTypes = ["button", "checkbox", "color", "date", "datetime-local", "email", "file", "hidden", "image", "month",
                        "number", "password", "radio", "range", "reset", "search", "submit", "tel", "text", "time", "url", "week"];
    const attrNamespaceOwners = new WeakSet(), attrNamespaces = new WeakMap(), attrShadows = new WeakMap();
    const legacySetup = document => {
        let owner = document.createElement("div");
        while (owner && (!Object.prototype.hasOwnProperty.call(owner, "setAttribute") || colorProtoSet.has(owner) || reflectProtoSet.has(owner)))
            owner = Object.getPrototypeOf(owner);
        if (owner && !legacyAttributeOwners.has(owner)) {
            legacyAttributeOwners.add(owner);
            const set = owner.setAttribute, nodeGet = owner.getAttribute;
            const get = function (name, ...rest) {
                const key = String(name).toLowerCase(), defaults = Object.prototype.hasOwnProperty.call(ie8DefaultAttributes, this.localName) && legacyModeOf(this) === 8 && ie8DefaultAttributes[this.localName];
                if (defaults && Object.prototype.hasOwnProperty.call(defaults, key) && ![...realAttributes(this)].some(a => a.name.toLowerCase() === key))
                    return defaults[key];
                return String(name) === "class" && !this.hasAttribute("class") ? null : nodeGet.call(this, name, ...rest);
            };
            attributeSet = set;
            attributeGet = get;
            const hostCall = (fn, el, args) => {
                if (el === null || typeof el !== "object" || owner.isPrototypeOf(el))
                    return fn.apply(el, args);
                const tag = el.localName || Reflect.get(owner, "localName", el), doc = el.ownerDocument || Reflect.get(owner, "ownerDocument", el);
                if (!tag || !doc)
                    return fn.apply(el, args);
                const proto = Object.getPrototypeOf(el);
                Object.setPrototypeOf(el, Object.getPrototypeOf(doc.createElement(tag)));
                try { return fn.apply(el, args); }
                finally { Object.setPrototypeOf(el, proto); }
            };
            Object.defineProperty(owner, "setAttribute", { configurable: true, writable: true, value: function (name, v, flags) {
                if (legacyModeOf(this) === 8 && typeof v !== "object") {
                    const key = String(name).toLowerCase(), text = String(v), lower = text.toLowerCase();
                    const keywords = key === "dir" ? ["ltr", "rtl"] : key === "method" && this.localName === "form" ? ["get", "post"] :
                        key === "type" && this.localName === "input" ? inputTypes : null;
                    if (keywords && keywords.includes(lower))
                        return hostCall(set, this, [name, lower]);
                    if (key === "disabled" || key === "checked")
                        return hostCall(set, this, [name, key]);
                }
                if (legacyModeOf(this) === 8) {
                    const key = String(name), own = Object.getOwnPropertyDescriptor(this, key);
                    const aliased = key.toLowerCase() === "class" || (key.toLowerCase() === "for" && /^(label|script)$/.test(this.localName));
                    if (!aliased && (expandoProp(this, key) ? own.writable : legacyProperty(this, key, true) === null))
                        Object.defineProperty(this, key, { configurable: true, enumerable: true, writable: true, value: v });
                }
                if (legacyModeOf(this) >= 8) {
                    const result = hostCall(set, this, [name, legacyModeOf(this) < 10 && v !== null && typeof v === "object" ? "" + v : v]);
                    const handlerName = String(name).toLowerCase();
                    if (legacyModeOf(this) >= 9 && /^on[a-z]+$/.test(handlerName) && handlerName in this && typeof g.__lntInlineHandler === "function")
                        setHandler(this, handlerName.slice(2), g.__lntInlineHandler(String(v)), true);
                    return result;
                }
                const key = String(name);
                const prop = legacyProperty(this, key, flags === undefined || (flags & 1) !== 0);
                const text = v === null || v === undefined ? "null" : String(v);
                if (prop !== null && /^on[a-z]+$/.test(prop) && !expandoProp(this, prop)) {
                    this[prop] = v;
                    if (typeof v === "string")
                        set.call(this, prop, v);
                    return undefined;
                }
                if (prop !== null && /^on[a-z]+$/.test(prop)) {
                    if (v !== null && typeof v === "object") {
                        Object.defineProperty(this, prop, { configurable: true, enumerable: true, writable: true, value: v });
                        return undefined;
                    }
                    if (Object.prototype.hasOwnProperty.call(this, prop))
                        Reflect.deleteProperty(this, prop);
                    this[prop] = v;
                    if (typeof v === "string")
                        set.call(this, key, v);
                    return undefined;
                }
                const content = (name, value) => name.toLowerCase() === "class" ? undefined : set.call(this, name, value);
                if (prop === null) {
                    Object.defineProperty(this, key, { configurable: true, enumerable: true, writable: true, value: v });
                    return content(key, text);
                }
                if (expandoProp(this, prop)) {
                    const own = Object.getOwnPropertyDescriptor(this, prop);
                    if (own.writable)
                        this[prop] = v;
                    return content(prop, text);
                }
                if (prop === "style")
                    return undefined;
                let d = legacyDescriptor(this, prop);
                /* a method handed out as a host object is set as the function it wraps */
                if (d && d.get && d.get.__lntHostMethod)
                    d = { value: d.get.__lntHostMethod, writable: true };
                if (d.set && propertyOnly.has(d.set)) {
                    this[prop] = v;
                    return undefined;
                }
                if ((d.get && !d.set) || ("value" in d && (!d.writable || Object.prototype.hasOwnProperty.call(this, prop))))
                    throw new TypeError("'" + prop + "' is read-only");
                if ("value" in d) {
                    Object.defineProperty(this, prop, { configurable: true, enumerable: true, writable: true, value: v });
                    return undefined;
                }
                const contentName = { classname: "class", htmlfor: "for", httpequiv: "http-equiv", acceptcharset: "accept-charset" }[prop.toLowerCase()];
                return set.call(this, d.set && contentName ? contentName : key, v);
            } });
            let styleOwner = owner;
            while (styleOwner && !Object.prototype.hasOwnProperty.call(styleOwner, "style"))
                styleOwner = Object.getPrototypeOf(styleOwner);
            const styleDesc = styleOwner && Object.getOwnPropertyDescriptor(styleOwner, "style");
            if (styleDesc && styleDesc.get && styleDesc.configurable)
                Object.defineProperty(styleOwner, "style", { configurable: true, enumerable: styleDesc.enumerable, get: styleDesc.get, set(v) {
                    if (legacyModeOf(this) < 9)
                        throw new TypeError("'style' is read-only");
                    if (styleDesc.set)
                        styleDesc.set.call(this, v);
                } });
            /* A plain function from mode 9 on, so that ieLiftExtras can lift the element wrappers */
            const unboundSet = owner.setAttribute, boundSets = new WeakMap();
            if (legacyModeOf(document.createElement("div")) < 9)
                Object.defineProperty(owner, "setAttribute", { configurable: true, enumerable: true,
                    get() {
                        if (!Object.prototype.hasOwnProperty.call(this, "nodeType") || legacyModeOf(this) >= 9)
                            return unboundSet;
                        if (!boundSets.has(this))
                            boundSets.set(this, unboundSet.bind(this));
                        return boundSets.get(this);
                    },
                    set(v) { Object.defineProperty(this, "setAttribute", { configurable: true, enumerable: true, writable: true, value: v }); } });
            Object.defineProperty(owner, "getAttribute", { configurable: true, writable: true, value: function (name, flags) {
                const handlerName = String(name).toLowerCase();
                if (!legacyReading && legacyModeOf(this) < 9 && /^on[a-z]+$/.test(handlerName) && handlerName in this &&
                    !Object.prototype.hasOwnProperty.call(this, handlerName)) {
                    let v;
                    legacyReading++;
                    try { v = this[handlerName]; } finally { legacyReading--; }
                    if (typeof v === "string" || (legacyModeOf(this) < 8 && v !== null && v !== undefined))
                        return v;
                }
                if (!legacyReading && legacyModeOf(this) === 8 && expandoProp(this, String(name)))
                    return "" + this[String(name)];
                if (legacyReading || legacyModeOf(this) >= 8)
                    return hostCall(get, this, [name]);
                const key = String(name);
                const prop = legacyProperty(this, key, (flags & 1) !== 0);
                if (prop === null && key.toLowerCase() === "class")
                    return null;
                if (prop !== null) {
                    let v, read = false;
                    legacyReading++;
                    try { v = this[prop]; read = true; } catch (e) {} finally { legacyReading--; }
                    const object = typeof v === "function" || (typeof v === "object" && v !== null);
                    const proto = legacyDescriptor(Object.getPrototypeOf(this), prop);
                    if (read && (object || (expandoProp(this, prop) && (!proto || "value" in proto)) ||
                                 (/^on[a-z]+$/.test(prop) && typeof v === "string") || (v !== undefined && !this.hasAttribute(key))))
                        return flags & 2 ? (object ? "" : String(v)) : v;
                }
                return get.call(this, key);
            } });
            const input = Object.getPrototypeOf(document.createElement("input"));
            if (input && !("checked" in input)) {
                const checkedness = new WeakMap();
                const setChecked = function (v) { checkedness.set(this, !!v); };
                propertyOnly.add(setChecked);
                Object.defineProperty(input, "checked", { configurable: true, enumerable: true,
                    get() { return checkedness.has(this) ? checkedness.get(this) : this.hasAttribute("checked"); }, set: setChecked });
            }
            const html = g.HTMLElement && g.HTMLElement.prototype;
            if (html && !("language" in html))
                Object.defineProperty(html, "language", { configurable: true, enumerable: true,
                    get() { return get.call(this, "language") ?? ""; }, set(v) { set.call(this, "language", String(v)); } });
            if (html && !("rows" in html))
                Object.defineProperty(html, "rows", { configurable: true, enumerable: true, get() {
                    if (this.localName === "table")
                        return tableRows(this);
                    if (this.localName === "frameset")
                        return get.call(this, "rows") ?? "";
                    if (this.localName === "textarea")
                        return parseInt(get.call(this, "rows"), 10) || 2;
                    return /^t(head|body|foot)$/.test(this.localName) ? [...this.children].filter(c => c.localName === "tr") : undefined;
                }, set(v) {
                    if (this.localName === "frameset" || this.localName === "textarea")
                        set.call(this, "rows", String(v));
                } });
            if (html && !("cells" in html))
                Object.defineProperty(html, "cells", { configurable: true, enumerable: true,
                    get() { return this.localName === "tr" ? rowCells(this) : undefined; } });
            const script = Object.getPrototypeOf(document.createElement("script"));
            if (script && !("readyState" in script))
                Object.defineProperty(script, "readyState", { configurable: true, enumerable: true,
                    get() { return scriptStates.get(this) || "uninitialized"; } });
            for (const [name, defer] of [["text", false], ["src", true]]) {
                const d = script && legacyDescriptor(script, name);
                if (!d || !d.set)
                    continue;
                Object.defineProperty(script, name, { configurable: true, enumerable: true, get: d.get, set(v) {
                    d.set.call(this, v);
                    const owner = this.ownerDocument;
                    if (this.isConnected && owner && typeof owner.__lntRunScript === "function" && documentMode(owner) < 9)
                        owner.__lntRunScript(this, defer);
                    else if (defer && owner && typeof owner.__lntLoadScript === "function")
                        owner.__lntLoadScript(this);
                } });
            }
            const style = Object.getPrototypeOf(document.createElement("div").style);
            if (style && !Object.prototype.hasOwnProperty.call(style, Symbol.toPrimitive))
                Object.defineProperty(style, Symbol.toPrimitive, { configurable: true, writable: true, value: function () {
                    return documentMode(g.document) < 9 ? "[object]" : "[object CSSStyleDeclaration]";
                } });
            const text = Object.getPrototypeOf(document.createTextNode(""));
            if (text && !("splitText" in text))
                Object.defineProperty(text, "splitText", { configurable: true, writable: true, value: function (offset) {
                    const at = Number(offset) >>> 0, data = String(this.data);
                    if (at > data.length)
                        throw new RangeError("IndexSizeError");
                    const next = this.ownerDocument.createTextNode(data.slice(at));
                    this.data = data.slice(0, at);
                    if (this.parentNode)
                        this.parentNode.insertBefore(next, this.nextSibling);
                    return next;
                } });
            let events = document.createElement("div");
            while (events && !Object.prototype.hasOwnProperty.call(events, "attachEvent"))
                events = Object.getPrototypeOf(events);
            if (events && !("fireEvent" in events)) {
                const fireEvent = function (type, event) { return fireIE.call(this, type, event); };
                nativeSource(fireEvent, "fireEvent");
                Object.defineProperty(events, "fireEvent", { configurable: true, writable: true, value: fireEvent });
            }
            nativeSource(attachEvent, "attachEvent");
            nativeSource(detachEvent, "detachEvent");
            let markup = document.createElement("div");
            while (markup && !Object.prototype.hasOwnProperty.call(markup, "innerHTML"))
                markup = Object.getPrototypeOf(markup);
            const inner = markup && Object.getOwnPropertyDescriptor(markup, "innerHTML");
            if (inner && inner.set)
                Object.defineProperty(markup, "innerHTML", { configurable: true, enumerable: inner.enumerable, get: inner.get, set(v) {
                    inner.set.call(this, conditionalMarkup(this.ownerDocument || g.document, v));
                    legacyMarkup(this, documentMode(this.ownerDocument || g.document) < 9);
                    bindingFixup(this);
                    fixupTree(this);
                    if (documentMode(this.ownerDocument || g.document) < 9 && handlerMarkup(v))
                        installAttributeHandlers(this);
                } });
            const outer = markup && Object.getOwnPropertyDescriptor(markup, "outerHTML");
            if (documentMode(document) < 9 && outer && outer.set && outer.configurable)
                Object.defineProperty(markup, "outerHTML", { configurable: true, enumerable: outer.enumerable, get: outer.get, set(v) {
                    const parent = this.parentNode;
                    outer.set.call(this, v);
                    if (handlerMarkup(v))
                        installAttributeHandlers(parent);
                } });
            /* the place is named in any case, "beforeEnd" in most pages */
            for (const name of ["insertAdjacentHTML", "insertAdjacentText", "insertAdjacentElement"]) {
                let owner = null;
                for (let p = document.createElement("div"); p; p = Object.getPrototypeOf(p))
                    if (Object.prototype.hasOwnProperty.call(p, name))
                        owner = p;
                const place = owner && Object.getOwnPropertyDescriptor(owner, name);
                if (!place || !place.configurable || typeof place.value !== "function")
                    continue;
                const insert = { [name](where, what) {
                    const parent = this.parentNode, result = place.value.call(this, String(where).toLowerCase(), what);
                    if (name === "insertAdjacentHTML" && handlerMarkup(what))
                        installAttributeHandlers(parent || this);
                    return result;
                } }[name];
                nativeSource(insert, name);
                Object.defineProperty(owner, name, { configurable: true, enumerable: place.enumerable, writable: place.writable, value: insert });
            }
            let tags = document.createElement("div");
            while (tags && !Object.prototype.hasOwnProperty.call(tags, "getElementsByTagName"))
                tags = Object.getPrototypeOf(tags);
            if (tags)
                ownerBound(tags, "getElementsByTagName");
            const enumerated = new Set();
            for (const tag of ["div", ...Object.keys(DISP_TAGS)])
                for (let p = Object.getPrototypeOf(document.createElement(tag)); p && p !== Object.prototype; p = Object.getPrototypeOf(p)) {
                    if (enumerated.has(p))
                        continue;
                    enumerated.add(p);
                    for (const name of Object.getOwnPropertyNames(p)) {
                        const d = Object.getOwnPropertyDescriptor(p, name);
                        if (name !== "constructor" && !name.startsWith("__lnt") && d.configurable && !d.enumerable)
                            Object.defineProperty(p, name, { enumerable: true });
                    }
                }
        }
        if (!Object.prototype.hasOwnProperty.call(document, "__lntLegacyDocument")) {
            Object.defineProperty(document, "__lntLegacyDocument", { value: true });
            if (Object.prototype.hasOwnProperty.call(document, "getElementsByTagName"))
                ownerBound(document, "getElementsByTagName");
            if (!browserPage && !("documentMode" in document))
                Object.defineProperty(document, "documentMode", { configurable: true, get: () => documentMode(document) });
            if (!Object.prototype.hasOwnProperty.call(document, "createEventObject"))
                Object.defineProperty(document, "createEventObject", { configurable: true, writable: true, value: () => {
                    const event = ieEvent("", {}), proto = typeof engineClass("MSEventObj") === "function" ? engineClass("MSEventObj").prototype : null;
                    /* The event object is MSEventObj.prototype with the fields of the event in modes 9 and 10 (documentmode prototypes) */
                    const object = proto && typeof proto === "object" ? Object.create(proto) : event;
                    const internals = new Set(["bubbles", "cancelable", "eventPhase", "timeStamp", "defaultPrevented", "target", "originalTarget"]);
                    for (const key of Object.getOwnPropertyNames(event)) {
                        const d = key[0] !== "_" && !internals.has(key) ? Object.getOwnPropertyDescriptor(event, key) : null;
                        if (d && "value" in d)
                            try { Object.defineProperty(object, key, { configurable: true, enumerable: true, writable: true, value: d.value }); } catch (e) {}
                    }
                    Object.defineProperty(object, "type", { configurable: true, enumerable: true, writable: true, value: "" });
                    Object.defineProperty(object, "srcElement", { configurable: true, enumerable: true, writable: true, value: null });
                    createdEvents.add(object);
                    if (object !== event)
                        return object;
                    // an event object reads [object MSEventObj] (Wine's documentmode builtin_toString)
                    try { Object.defineProperty(event, Symbol.toStringTag, { configurable: true, value: "MSEventObj" }); } catch (e) {}
                    return event;
                } });
            if ("all" in document) {
                const items = () => document.querySelectorAll("*");
                const collection = new Proxy(() => {}, {
                    apply: (t, self, args) => collectionItem([...items()], args[0], args[1]),
                    get: (t, k) => { if (typeof k === "string" && /^(0|[1-9][0-9]*)$/.test(k) && Reflect.getOwnPropertyDescriptor(t, k)) return Reflect.get(t, k); const list = items(); const v = list[k]; return typeof v === "function" ? v.bind(list) : v; },
                    has: (t, k) => (typeof k === "string" && /^(0|[1-9][0-9]*)$/.test(k) && Reflect.getOwnPropertyDescriptor(t, k) !== undefined) || k in items(),
                    getOwnPropertyDescriptor: (t, k) => Reflect.getOwnPropertyDescriptor(t, k) ??
                        (typeof k === "string" && /^(0|[1-9][0-9]*)$/.test(k) && +k < items().length ? { value: items()[+k], writable: true, enumerable: true, configurable: true } : undefined),
                });
                Object.defineProperty(document, "all", { configurable: true, get: () => collection });
            }
        }
    };
    const selectionStore = new WeakMap();
    const textSelection = control => {
        let state = selectionStore.get(control);
        if (!state)
            selectionStore.set(control, state = { start: 0, end: 0 });
        return state;
    };
    const selectable = control => control.localName === "textarea" ||
        (control.localName === "input" && !/^(button|checkbox|file|hidden|image|radio|reset|submit)$/i.test(control.getAttribute("type") || ""));
    const selectionBound = (control, v) => Math.min(Math.max(Math.trunc(Number(v)) || 0, 0), String(control.value ?? "").length);
    const installTextSelection = document => {
        for (const tag of ["input", "textarea"]) {
            const proto = Object.getPrototypeOf(document.createElement(tag));
            if (!proto || Object.prototype.hasOwnProperty.call(proto, "selectionStart"))
                continue;
            Object.defineProperty(proto, "selectionStart", { configurable: true, enumerable: true,
                get() { return selectable(this) ? textSelection(this).start : null; },
                set(v) {
                    if (!selectable(this))
                        return;
                    const range = textSelection(this);
                    range.start = selectionBound(this, v);
                    if (range.end < range.start)
                        range.end = range.start;
                } });
            Object.defineProperty(proto, "selectionEnd", { configurable: true, enumerable: true,
                get() { return selectable(this) ? textSelection(this).end : null; },
                set(v) {
                    if (!selectable(this))
                        return;
                    const range = textSelection(this);
                    range.end = selectionBound(this, v);
                    if (range.start > range.end)
                        range.start = range.end;
                } });
            Object.defineProperty(proto, "setSelectionRange", { configurable: true, writable: true, enumerable: true,
                value: function setSelectionRange(start, end) {
                    if (!selectable(this))
                        return;
                    const range = textSelection(this);
                    range.start = selectionBound(this, start);
                    range.end = selectionBound(this, end);
                } });
        }
    };
    const legacyElementSetup = document => {
        legacySetup(document);
        installTextSelection(document);
        for (const tag of ["img", "input"]) {
            const image = Object.getPrototypeOf(document.createElement(tag));
            if (!image || imageLoadProtos.has(image))
                continue;
            imageLoadProtos.add(image);
            const set = image.setAttribute;
            Object.defineProperty(image, "setAttribute", { configurable: true, writable: true, value: function (name, v, ...rest) {
                const r = set.call(this, name, v, ...rest);
                attributeLoads(this, name);
                return r;
            } });
        }
        const link = Object.getPrototypeOf(document.createElement("link"));
        if (link && !imageLoadProtos.has(link)) {
            imageLoadProtos.add(link);
            const set = link.setAttribute;
            Object.defineProperty(link, "setAttribute", { configurable: true, writable: true, value: function (name, v) {
                const r = set.call(this, name, v);
                attributeLoads(this, name);
                return r;
            } });
        }
        let owner = document.createElement("div");
        while (owner && (!Object.prototype.hasOwnProperty.call(owner, "removeAttribute") || colorProtoSet.has(owner) || reflectProtoSet.has(owner)))
            owner = Object.getPrototypeOf(owner);
        if (owner && !legacyRemoveOwners.has(owner)) {
            const remove = owner.removeAttribute;
            attributeRemove = remove;
            legacyRemoveOwners.add(owner);
            owner.removeAttribute = function (name) {
                const key = String(name);
                const own = Object.prototype.hasOwnProperty.call(this, key);
                const handlerName = key.toLowerCase(), docMode = documentMode(this.ownerDocument || g.document);
                if (docMode < 9 && !own && /^on[a-z]+$/.test(handlerName) && handlerName in this) {
                    const text = typeof this[handlerName] === "string";
                    const had = docMode < 8 ? text : this.hasAttribute(key) || text;
                    if (had)
                        remove.call(this, key);
                    if (had || docMode === 8)
                        this[handlerName] = null;
                    return had;
                }
                const had = this.hasAttribute(key) || own || (key === "style" && documentMode(this.ownerDocument || g.document) < 9);
                if (documentMode(this.ownerDocument || g.document) < 8 && /^on[a-z]+$/.test(key) && key in this) {
                    const present = this.hasAttribute(key);
                    if (present) {
                        remove.call(this, key);
                        if (own)
                            Reflect.deleteProperty(this, key);
                        this[key] = null;
                    }
                    return present;
                }
                if (own && documentMode(this.ownerDocument || g.document) < 9)
                    Reflect.deleteProperty(this, key);
                const attributeHandler = this.hasAttribute(key) && /^on[a-z]+$/i.test(key) && key.toLowerCase() in this;
                remove.call(this, key);
                if (attributeHandler && documentMode(this.ownerDocument || g.document) >= 9) {
                    const type = key.toLowerCase().slice(2), back = displacedHandler(this, type);
                    setHandler(this, type, back === undefined ? null : back);
                }
                return documentMode(this.ownerDocument || g.document) < 9 ? had : undefined;
            };
        }
        const styleObject = document.createElement("div").style;
        const style = Object.getPrototypeOf((() => { try { return styleObject[Symbol.for("lnt.styleInner")]; } catch (e) { return undefined; } })() || styleObject);
        if (style && !Object.prototype.hasOwnProperty.call(style, "removeAttribute"))
            Object.defineProperty(style, "removeAttribute", { configurable: true, writable: true, value: function (name) {
                const key = String(name);
                const had = this.getPropertyValue(key) !== "";
                if (had)
                    this.removeProperty(key);
                return had;
            } });
        const option = Object.getPrototypeOf(document.createElement("option"));
        if (option && !("text" in option))
            Object.defineProperty(option, "text", { configurable: true, enumerable: false,
                get() { return optionText(this); }, set(v) { this.textContent = String(v ?? ""); } });
        if (!document.__lntNamedProto) {
            Object.defineProperty(document, "__lntNamedProto", { value: true });
            const byId = document.getElementById;
            Object.defineProperty(document, "getElementById", { configurable: true, writable: true, value: function (id) {
                const found = byId.call(this, id);
                if (found || documentMode(this) >= 8)
                    return found;
                const key = String(id);
                return [...this.querySelectorAll("[name]")].find(e => e.getAttribute("name") === key) ?? null;
            } });
            const named = k => typeof k === "string" && !/^(_|lnt)/.test(k);
            const docProto = Object.getPrototypeOf(document);
            Object.setPrototypeOf(document, new Proxy(docProto, {
                get: (t, k, r) => reachable(t, k) || !named(k) ? Reflect.get(t, k, r) : documentNamed(document, k) ?? undefined,
                has: (t, k) => k in t || (named(k) && !!documentNamed(document, k)),
                set: (t, k, v, r) => {
                    if (r === document && !(k in t) && named(k) && documentMode(document) < 9 && documentNamed(document, k))
                        reflectFail(0x800a01b6);
                    if (r === document && !(k in t) && named(k) && documentMode(document) < 9 && !Object.prototype.hasOwnProperty.call(document, k)) {
                        let stored = v;
                        return Reflect.defineProperty(document, k, { configurable: true, enumerable: true,
                            get: () => documentNamed(document, k) ?? stored, set: value => { stored = value; } });
                    }
                    return Reflect.set(t, k, v, r);
                },
                ownKeys: t => [...new Set([...Reflect.ownKeys(t), ...documentNames(document).filter(named)])],
                getOwnPropertyDescriptor: (t, k) => Reflect.getOwnPropertyDescriptor(t, k) ??
                    (named(k) && documentNames(document).includes(k) ? { configurable: true, enumerable: true, writable: true, value: documentNamed(document, k) } : undefined),
            }));
            const windowNamed = k => {
                const d = g.document;
                if (typeof k === "string" && /^(0|[1-9][0-9]*)$/.test(k)) {
                    const el = frameList()[+k];
                    return el ? frameWindow(el) ?? null : null;
                }
                if (!named(k) || !d || !pageFunction(d.querySelectorAll))
                    return null;
                const el = byId.call(d, k) ?? documentNamed(d, k);
                if (el && (el.localName === "iframe" || el.localName === "frame"))
                    return frameWindow(el) ?? el;
                return el;
            };
            const globalProto = Object.getPrototypeOf(g);
            if (globalProto && !globalProto.__lntNamedWindow)
                Object.setPrototypeOf(g, new Proxy(Object.create(globalProto, { __lntNamedWindow: { value: true } }), {
                    get: (t, k, r) => k in t ? Reflect.get(t, k, r) : windowNamed(k) ?? (foreignHas(k) ? foreignValue(k) : undefined),
                    has: (t, k) => k in t || !!windowNamed(k) || foreignHas(k),
                    set: (t, k, v, r) => {
                        if (!(k in t) && !windowNamed(k) && foreignHas(k)) {
                            N.external(OP.foreignGlobal, 2, k, plain(v));
                            return true;
                        }
                        return Reflect.set(t, k, v, r);
                    },
                }));
        }
        for (const tag of ["iframe", "frame"]) {
            const frameProto = Object.getPrototypeOf(document.createElement(tag));
            if (frameProto && !("contentWindow" in frameProto))
                Object.defineProperties(frameProto, Object.assign({
                    contentWindow: { configurable: true, enumerable: false, get() { return frameWindow(this); } },
                }, documentMode(document) < 8 ? {} : {
                    contentDocument: { configurable: true, enumerable: false, get() { const w = frameWindow(this); return w ? w.document : null; } },
                }));
            const src = frameProto && Object.getOwnPropertyDescriptor(frameProto, "src");
            if (frameProto && !(src && src.set && src.set.__lntFrameSrc)) {
                const set = function (v) { this.setAttribute("src", String(v)); reloadFrame(this); };
                Object.defineProperty(set, "__lntFrameSrc", { value: true });
                Object.defineProperty(frameProto, "src", { configurable: true, enumerable: true, set,
                    get() { return src && src.get ? src.get.call(this) : this.getAttribute("src") || ""; } });
            }
        }
        if (!elementFixups.includes(selectIndexes))
            elementFixups.push(selectIndexes);
        for (const el of [...document.querySelectorAll("select")])
            selectIndexes(el);
    };
    g.__lntPlugins = document => {
        pluginElementSetup(document);
        legacyElementSetup(document);
        for (const el of document.querySelectorAll("object[classid]"))
            createPlugin(el, true);
        bindPluginEvents(document);
    };
    const frameList = () => g.document ? [...g.document.querySelectorAll("iframe,frame")] : [];
    const frameWindows = new WeakMap();
    const frameElements = new Map();
    const frameStates = new WeakMap();
    const frameFired = new WeakMap();
    const framing = new WeakSet();
    /* frames whose address was set while the host made or moved them: they move once it is done */
    const frameMoves = new WeakSet();
    const followFrame = el => {
        if (frameMoves.delete(el))
            reloadFrame(el);
    };
    let framesLoaded = null;
    g.__lntFrameState = (id, state) => {
        const el = frameElements.get(id);
        if (!el)
            return;
        frameStates.set(el, state);
        if (state === "complete" && framesLoaded)
            addTimer(() => g.__lntFramesLoaded(), 0, [], false);
        if (framing.has(el) || frameFired.get(el) === state)
            return;
        frameFired.set(el, state);
        fire(el, "readystatechange");
        if (state === "complete")
            fire(el, "load");
    };
    const frameReadyState = el => frameStates.get(el) || "complete";
    g.__lntFramesLoaded = () => {
        if (!framesLoaded || imagesPending > 0 || frameList().some(el => frameWindows.has(el) && frameStates.has(el) && frameStates.get(el) !== "complete"))
            return;
        const done = framesLoaded;
        framesLoaded = null;
        done();
    };
    g.__lntLoadFrames = done => {
        for (const el of frameList())
            frameWindow(el);
        for (const img of [...document.querySelectorAll("img[src],input[src]")]) {
            if ((imageStates.has(img) && imageStates.get(img).complete) || !imageElement(img))
                continue;
            imagesPending++;
            loadImage(img, () => { imagesPending--; g.__lntFramesLoaded(); });
        }
        imagesStarted = true;
        framesLoaded = done;
        g.__lntFramesLoaded();
    };
    const reloadFrame = el => {
        if (framing.has(el)) {
            frameMoves.add(el);
            return;
        }
        if (!frameWindows.has(el))
            return;
        const src = el.getAttribute("src");
        frameStates.set(el, "loading");
        frameFired.delete(el);
        framing.add(el);
        N.frame(lntIds.get(el), (src && resolve(src)) || "about:blank", true);
        framing.delete(el);
        followFrame(el);
    };
    const frameHost = (handle, el) => {
        const child = g.__lntHost(handle);
        const wrapper = new Proxy(child, {
            get: (t, k) => k === "self" || k === "window" ? wrapper : k === "frameElement" ? el : k === "parent" ? g : k === "top" ? g.top : t[k],
            ownKeys: () => {
                const names = N.external(OP.call, handle, "__lntOwnNames");
                return typeof names === "string" && names ? names.split("\n") : [];
            },
            getPrototypeOf: () => Object.prototype,
        });
        hostProxies.set(handle, wrapper);
        hostIds.set(wrapper, handle);
        return wrapper;
    };
    const frameWindow = el => {
        if (unloaded && !frameWindows.has(el))
            return null;
        if (!frameWindows.has(el)) {
            if (!lntIds.has(el))
                lntIds.set(el, String(nextId++));
            const src = el.getAttribute("src");
            /* FIXME: a frame keeps its first document; later src changes and removal of the element are not followed */
            frameElements.set(lntIds.get(el), el);
            const nested = framing.has(el);
            framing.add(el);
            const handle = N.frame(lntIds.get(el), (src && resolve(src)) || "about:blank", false, el.getAttribute("name") || "");
            if (nested) {
                if (handle !== null && !frameWindows.has(el))
                    frameWindows.set(el, frameHost(handle, el));
                return frameWindows.get(el) ?? null;
            }
            framing.delete(el);
            /* FIXME: scripts inside the frame still see their own window as parent, top and frameElement */
            if (handle === null || !frameWindows.has(el))
                frameWindows.set(el, handle === null ? null : frameHost(handle, el));
            followFrame(el);
        }
        return frameWindows.get(el);
    };
    const frameItem = index => {
        const list = frameList();
        const el = typeof index === "number" ? list[index]
                 : list.find(f => f.getAttribute("name") === String(index)) || list.find(f => f.id === String(index));
        if (!el)
            throw new Error("no frame " + index);
        return frameWindow(el);
    };
    /* FIXME: only strings, numbers, booleans and null cross between documents; other values arrive as undefined */
    const crossable = v => v === null || typeof v === "string" || typeof v === "number" || typeof v === "boolean" ? v : undefined;
    const DIALOG_UNITS = { px: 1, cm: 96 / 2.54, mm: 96 / 25.4, in: 96, pt: 96 / 72, pc: 16 };
    const dialogLength = text => {
        /* FIXME: em and ex lengths are ignored */
        const match = /^\s*(-?\d*\.?\d+)\s*(px|cm|mm|in|pt|pc)?\s*$/i.exec(text);
        return match ? +match[1] * DIALOG_UNITS[(match[2] || "px").toLowerCase()] : NaN;
    };
    const showModalDialog = (url, args, options) => {
        const features = {};
        for (const part of String(options ?? "").split(";")) {
            const at = part.indexOf(":");
            if (at > 0)
                features[part.slice(0, at).trim().toLowerCase()] = part.slice(at + 1).trim();
        }
        const length = name => features[name] === undefined ? NaN : dialogLength(features[name]);
        const center = features.center === undefined || !/^(no|0|off)$/i.test(features.center);
        const target = resolve(String(url));
        if (!target)
            throw new Error("invalid dialog url " + url);
        const value = typeof args === "string" ? args.slice(0, 4096) : crossable(args);
        return N.modalDialog(target, value, length("dialogwidth"), length("dialogheight"), length("dialogleft"),
                             length("dialogtop"), center ? 1 : 0);
    };
    g.__lntDialogResult = () => crossable(g.returnValue);

    const BLOCKS = "p,div,h1,h2,h3,h4,h5,h6,li,td,th,blockquote,pre,address,center,dd,dt";
    const INLINE = { bold: ["b", "b,strong"], italic: ["i", "i,em"], underline: ["u", "u"], strikethrough: ["strike", "strike,s"],
                     subscript: ["sub", "sub"], superscript: ["sup", "sup"] };
    const FONT = { fontname: "face", fontsize: "size", forecolor: "color" };
    const JUSTIFY = { justifyleft: "left", justifycenter: "center", justifyright: "right", justifyfull: "justify", justifynone: "" };
    const LISTS = { insertorderedlist: "ol", insertunorderedlist: "ul" };
    const CLIPBOARD = new Set(["copy", "cut", "paste"]);
    const COMMANDS = new Set([...Object.keys(INLINE), ...Object.keys(FONT), ...Object.keys(JUSTIFY), ...Object.keys(LISTS),
                              ...CLIPBOARD, "backcolor", "createlink", "unlink", "indent", "outdent", "inserthorizontalrule",
                              "delete", "removeformat", "selectall", "unselect"]);
    const commandKey = name => {
        const key = String(name).toLowerCase();
        if (!COMMANDS.has(key))
            throw new Error("unsupported command " + name);
        return key;
    };
    const editing = d => docState(d).designMode === "On";
    const currentSelection = d => {
        const state = docState(d), s = state.selection;
        if (s && (!d.documentElement || !d.documentElement.contains(s.root)))
            state.selection = null;
        if (state.selection) {
            s.end = Math.min(s.end, s.root.childNodes.length);
            s.start = Math.min(s.start, s.end);
        } else if (editing(d) && d.body) {
            state.selection = { root: d.body, start: 0, end: 0 };
        }
        return state.selection;
    };
    const collapsed = s => !!s && s.start === s.end;
    const caretBlock = (s, create) => {
        if (s.root.nodeType === 1 && s.root !== doc().body && s.root.matches(BLOCKS))
            return s.root;
        const block = within(s.root.childNodes[s.start] || s.root, BLOCKS);
        if (block || !create)
            return block;
        const paragraph = doc().createElement("p");
        s.root.insertBefore(paragraph, s.root.childNodes[s.start] || null);
        s.root = paragraph;
        s.start = s.end = 0;
        return paragraph;
    };
    const selectedNodes = s => s ? [...s.root.childNodes].slice(s.start, s.end) : [];
    const selectedTexts = s => {
        const texts = [];
        const walk = node => {
            if (node.nodeType === 3) {
                if (node.data.length)
                    texts.push(node);
            } else if (node.nodeType === 1 && !/^(script|style)$/.test(node.localName)) {
                for (const child of [...node.childNodes])
                    walk(child);
            }
        };
        selectedNodes(s).forEach(walk);
        return texts;
    };
    const within = (node, selector) => {
        const stop = doc().body;
        for (let parent = node.parentNode; parent && parent !== stop && parent.nodeType === 1; parent = parent.parentNode)
            if (parent.matches(selector))
                return parent;
        return null;
    };
    const unwrap = el => {
        const parent = el.parentNode;
        while (el.firstChild)
            parent.insertBefore(el.firstChild, el);
        el.remove();
    };
    const wrapNode = (node, tag, attributes) => {
        const wrapper = doc().createElement(tag);
        for (const [name, v] of Object.entries(attributes || {}))
            wrapper.setAttribute(name, v);
        node.parentNode.insertBefore(wrapper, node);
        wrapper.appendChild(node);
        return wrapper;
    };
    const edit = (s, change) => {
        const before = s.root.childNodes.length;
        change();
        s.end = Math.max(s.start, Math.min(s.root.childNodes.length, s.end + s.root.childNodes.length - before));
    };
    const inlineState = (s, selector) => {
        const texts = selectedTexts(s), on = texts.filter(t => within(t, selector)).length;
        return { all: texts.length > 0 && on === texts.length, some: on > 0 && on < texts.length };
    };
    const blocksOf = s => {
        const blocks = [];
        for (const text of selectedTexts(s)) {
            const block = within(text, BLOCKS) || wrapNode(text, "div");
            if (!blocks.includes(block))
                blocks.push(block);
        }
        return blocks;
    };
    const LEGACY_FONT_SCALES = [3 / 4, 8 / 9, 1, 6 / 5, 3 / 2, 2, 3];
    const legacyFontSize = (pixels, medium) => {
        for (let size = 1; size < 7; size++)
            if (pixels < medium * (LEGACY_FONT_SCALES[size - 1] + LEGACY_FONT_SCALES[size]) / 2)
                return size;
        return 7;
    };
    const fontValue = (s, attribute) => {
        const text = selectedTexts(s)[0], font = text && within(text, "font[" + attribute + "]");
        if (font)
            return attribute === "size" ? parseInt(font.getAttribute(attribute), 10) || 0 : font.getAttribute(attribute);
        if (!text)
            return attribute === "size" ? 0 : "";
        const measured = N.measure();
        for (let el = text.parentElement; el; el = el.parentElement) {
            const box = boxOf(el);
            if (box)
                return attribute === "face" ? box[8] : attribute === "size" ? legacyFontSize(box[9], measured[2]) : box[10];
        }
        return attribute === "size" ? 0 : "";
    };
    const removeSelected = s => {
        for (const node of selectedNodes(s))
            node.remove();
        s.end = s.start;
    };
    const makeList = (s, tag) => {
        const nodes = selectedNodes(s);
        if (nodes.length === 1 && nodes[0].nodeType === 1 && nodes[0].localName === tag) {
            const list = nodes[0];
            for (const item of [...list.children]) {
                const paragraph = doc().createElement("p");
                while (item.firstChild)
                    paragraph.appendChild(item.firstChild);
                list.parentNode.insertBefore(paragraph, list);
            }
            list.remove();
            return;
        }
        if (!nodes.length)
            return;
        const list = doc().createElement(tag);
        s.root.insertBefore(list, nodes[0]);
        for (const node of nodes) {
            const item = doc().createElement("li");
            if (node.nodeType === 1 && node.matches(BLOCKS)) {
                while (node.firstChild)
                    item.appendChild(node.firstChild);
                node.remove();
            } else {
                item.appendChild(node);
            }
            list.appendChild(item);
        }
    };
    const runCommand = (s, key, v) => {
        if (INLINE[key]) {
            const [tag, selector] = INLINE[key], texts = selectedTexts(s);
            if (inlineState(s, selector).all) {
                /* FIXME: removes the whole formatting element, not only its selected part */
                for (const text of texts)
                    for (let el; (el = within(text, selector)); )
                        unwrap(el);
            } else {
                for (const text of texts)
                    if (!within(text, selector))
                        wrapNode(text, tag);
            }
        } else if (FONT[key]) {
            for (const text of selectedTexts(s)) {
                if (text.parentNode.localName === "font" && text.parentNode.childNodes.length === 1)
                    text.parentNode.setAttribute(FONT[key], String(v));
                else
                    wrapNode(text, "font", { [FONT[key]]: String(v) });
            }
        } else if (key === "backcolor") {
            for (const text of selectedTexts(s))
                wrapNode(text, "span", { style: "background-color: " + String(v) });
        } else if (key in JUSTIFY) {
            for (const block of blocksOf(s)) {
                if (JUSTIFY[key])
                    block.setAttribute("align", JUSTIFY[key]);
                else
                    block.removeAttribute("align");
            }
        } else if (key === "createlink") {
            for (const text of selectedTexts(s)) {
                const link = within(text, "a");
                if (link)
                    link.setAttribute("href", String(v));
                else
                    wrapNode(text, "a", { href: String(v) });
            }
        } else if (key === "unlink") {
            for (const text of selectedTexts(s))
                for (let link; (link = within(text, "a[href]")); )
                    unwrap(link);
        } else if (key === "removeformat") {
            for (const text of selectedTexts(s))
                for (let el; (el = within(text, "b,strong,i,em,u,strike,s,sub,sup,font,span")); )
                    unwrap(el);
        } else if (LISTS[key]) {
            makeList(s, LISTS[key]);
        } else if (key === "indent") {
            const nodes = selectedNodes(s);
            if (nodes.length) {
                const quote = doc().createElement("blockquote");
                s.root.insertBefore(quote, nodes[0]);
                for (const node of nodes)
                    quote.appendChild(node);
            }
        } else if (key === "outdent") {
            const quotes = selectedNodes(s).filter(node => node.nodeType === 1 && node.localName === "blockquote");
            const texts = selectedTexts(s), outer = texts.length ? within(texts[0], "blockquote") : null;
            for (const quote of quotes.length ? quotes : outer ? [outer] : [])
                unwrap(quote);
        } else if (key === "delete" || key === "cut") {
            removeSelected(s);
        } else if (key === "inserthorizontalrule") {
            removeSelected(s);
            s.root.insertBefore(doc().createElement("hr"), s.root.childNodes[s.start] || null);
            s.start = s.end = s.start + 1;
        } else if (key === "paste") {
            removeSelected(s);
            s.root.insertBefore(doc().createTextNode(String(v)), s.root.childNodes[s.start] || null);
            s.start = s.end = s.start + 1;
        }
    };
    const copySelection = (d, s) => {
        if (!s || s.end <= s.start)
            return false;
        const range = textRange(d, s);
        return N.clipboard(range.text, range.htmlText) === true;
    };
    const commandState = (d, name) => {
        const key = commandKey(name), s = currentSelection(d);
        if (INLINE[key])
            return inlineState(s, INLINE[key][1]).all;
        if (key in JUSTIFY) {
            const blocks = collapsed(s) ? [caretBlock(s, false)] : selectedTexts(s).map(text => within(text, BLOCKS));
            return !!JUSTIFY[key] && blocks.length > 0 &&
                   blocks.every(block => block && String(block.getAttribute("align") || "").toLowerCase() === JUSTIFY[key]);
        }
        if (LISTS[key]) {
            const texts = selectedTexts(s);
            return texts.length > 0 && texts.every(text => within(text, LISTS[key]));
        }
        return false;
    };
    const commandValue = (d, name) => {
        const key = commandKey(name), s = currentSelection(d), typed = docState(d).typing[FONT[key]];
        if (FONT[key] && collapsed(s) && typed !== undefined)
            return FONT[key] === "size" ? parseInt(typed, 10) || 0 : typed;
        if (FONT[key])
            return fontValue(s, FONT[key]);
        if (key === "backcolor") {
            const text = selectedTexts(s)[0], span = text && within(text, "span[style]");
            return span && span.style ? span.style.backgroundColor || "" : "";
        }
        return commandState(d, key);
    };
    const execCommand = (d, name, v) => {
        const key = commandKey(name), state = docState(d);
        if (key === "selectall") {
            if (!d.body)
                return false;
            state.selection = { root: d.body, start: 0, end: d.body.childNodes.length };
            state.typing = {};
            return true;
        }
        if (key === "unselect") {
            state.selection = null;
            state.typing = {};
            return true;
        }
        const s = currentSelection(d);
        if (key === "copy")
            return copySelection(d, s);
        if (!editing(d) || !s)
            return false;
        if (key === "cut" && !copySelection(d, s))
            return false;
        if (key === "paste") {
            v = N.clipboard();
            if (typeof v !== "string")
                return false;
        }
        if (collapsed(s) && FONT[key]) {
            state.typing[FONT[key]] = String(v);
            return true;
        }
        if (collapsed(s) && key in JUSTIFY) {
            const block = caretBlock(s, true);
            if (JUSTIFY[key])
                block.setAttribute("align", JUSTIFY[key]);
            else
                block.removeAttribute("align");
            return true;
        }
        edit(s, () => runCommand(s, key, v));
        return true;
    };
    const textRange = (d, s) => {
        const range = s ? { root: s.root, start: s.start, end: s.end } : null;
        const nodes = () => range && d.documentElement && d.documentElement.contains(range.root) ? selectedNodes(range) : [];
        return tagged({
            get text() { return nodes().map(node => node.nodeType === 3 ? node.data : node.nodeType === 1 ? shownText(node) : "").join(""); },
            get htmlText() { return nodes().map(node => node.nodeType === 3 ? node.data : node.nodeType === 1 ? node.outerHTML : "").join(""); },
            parentElement() { return range ? range.root : d.body; },
        }, "IHTMLTxtRange");
    };
    const selectTextRange = range => {
        const d = g.document, bounds = d ? textRanges.rangeOf(range, d) : null;
        if (!bounds || !d.body)
            return;
        const childOf = node => { while (node && node.parentNode !== d.body) node = node.parentNode; return node; };
        const index = node => node ? [...d.body.childNodes].indexOf(node) : -1;
        const first = index(childOf(bounds.start.node)), last = index(childOf(bounds.end.node));
        /* FIXME: the selection keeps whole children of the body instead of the range's exact endpoints */
        docState(d).selection = { root: d.body, start: Math.max(first, 0), end: bounds.collapsed ? Math.max(first, 0) : Math.max(last + 1, first + 1) };
    };
    const textRanges = makeTextRanges({ tagged, failWith, select: selectTextRange });
    g.__lntRangeIndent = range => {
        const d = g.document, bounds = d && d.body ? textRanges.rangeOf(range, d) : null;
        if (!bounds)
            return false;
        const list = [...d.body.childNodes];
        const childOf = node => { while (node && node.parentNode !== d.body) node = node.parentNode; return node; };
        const at = (p, end) => p.node === d.body ? (end ? p.offset - 1 : p.offset) : list.indexOf(childOf(p.node));
        const nodes = list.slice(Math.max(at(bounds.start, false), 0), at(bounds.end, true) + 1);
        if (!nodes.length)
            return false;
        const quote = d.createElement("blockquote"), paragraph = d.createElement("p");
        d.body.insertBefore(quote, nodes[0]);
        quote.appendChild(paragraph);
        for (const node of nodes)
            paragraph.appendChild(node);
        return true;
    };
    const selectionTextRange = d => {
        const s = currentSelection(d);
        return textRanges.fromSelection(d, s && s.end > s.start
            ? { startContainer: s.root, startOffset: s.start, endContainer: s.root, endOffset: s.end } : null);
    };
    const selectionObject = d => {
        const state = docState(d);
        if (!state.selectionObject)
            state.selectionObject = tagged({
                get type() { const s = currentSelection(d); return s && s.end > s.start ? "Text" : "None"; },
                get typeDetail() { return "undefined"; },
                empty() { state.selection = null; },
                clear() { const s = currentSelection(d); if (s) edit(s, () => removeSelected(s)); },
                createRange() { return selectionTextRange(d); },
            }, "IHTMLSelectionObject,IHTMLSelectionObject2");
        const ctor = ownClass("MSSelection");
        if (typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object" &&
            Object.getPrototypeOf(state.selectionObject) === Object.prototype)
            Object.setPrototypeOf(state.selectionObject, ctor.prototype);
        return state.selectionObject;
    };
    /* A document of DOMParser answers the display name of its MIME type and has no anchors (DocumentXmlMime) */
    const xmlMime = new WeakMap();
    let noAnchors = null;
    const emptyAnchors = () => noAnchors || (noAnchors = g.document.implementation.createHTMLDocument("").anchors);
    const compat = {
        "IHTMLElement.innerText": value(function () { return shownText(this); }, function (v) { this.textContent = v; }),
        "IHTMLElement.outerText": value(function () { const t = this.textContent; return t === "" ? typed(8, null) : t; }, function (v) {
            if (/^(html|body|head)$/i.test(this.localName)) failWith(0x800a0258);
            this.replaceWith(doc().createTextNode(String(v)));
            this.replaceChildren();
        }),
        "IHTMLElement.parentElement": value(function () { return this.parentElement; }),
        "IHTMLElement.children": value(function () { return elements(this.children); }),
        "IHTMLElement.recordNumber": constant(null),
        "IHTMLElement.isTextEdit": value(function () { return isTextEdit(this); }),
        "IHTMLElement.parentTextEdit": value(function () { return parentTextEdit(this); }),
        "IHTMLElement.offsetLeft": value(function () { return layoutOf(this).left; }),
        "IHTMLElement.offsetTop": value(function () { return layoutOf(this).top; }),
        "IHTMLElement.offsetWidth": value(function () { return layoutOf(this).width; }),
        "IHTMLElement.offsetHeight": value(function () { return layoutOf(this).height; }),
        "IHTMLElement.offsetParent": value(function () { return layoutOf(this).parent; }),
        "IHTMLElement.scrollIntoView": method(function (alignTop) { scrollToElement(this, alignTop); }),
        "IHTMLElement.filters": value(function () { return tagged([], "IHTMLFiltersCollection"); }),
        "IHTMLElement.getAttribute": method(function (name, flags = 0) {
            name = String(name);
            if (documentMode(doc()) < 8) {
                const found = legacyAttribute(this, name, flags & 1);
                if (found !== undefined)
                    return (flags & 2) && typeof found !== "string" ? String(found) : found;
            }
            let v = this.getAttribute(name);
            const linked = v !== null && foreignNodes.get(realAttrNode(this, name));
            if (linked)
                v = plain(linked.value) ?? "";
            /* A missing attribute that is a string property reads as an empty string (dom.c prop_tests) */
            if (!this.hasAttribute(name) && propertyAttribute(this, name))
                return typed(8, null);
            return v === null ? null : v;
        }),
        "IHTMLElement.setAttribute": method(function (name, v, flags = 0) {
            name = String(name);
            if (documentMode(doc()) < 8 && setLegacyAttribute(this, name, v, flags & 1))
                return;
            this.setAttribute(name, String(v));
            const node = realAttrNode(this, name);
            if (node && typeof v === "number")
                typedValues.set(node, { text: node.value, value: v });
            const linked = foreignNodes.get(node);
            if (linked)
                linked.value = String(v);
        }),
        "IHTMLElement.removeAttribute": method(function (name, flags = 0) {
            name = String(name);
            const store = expandos.get(this);
            const key = store && [...store.keys()].find(k => (flags & 1) ? k === name : k.toLowerCase() === name.toLowerCase());
            const had = this.hasAttribute(name) || key !== undefined;
            if (key !== undefined)
                store.delete(key);
            this.removeAttribute(name);
            return had;
        }),
        "IHTMLElement2.clientLeft": value(function () { return 0; }),
        "IHTMLElement2.insertAdjacentElement": method(function (where, el) { return insertAt(this, where, el); }),
        "IHTMLElement4.getAttributeNode": method(function (name) {
            name = String(name);
            const found = realAttrNode(this, name);
            if (found || documentMode(doc()) >= 8)
                return found || null;
            return [...realAttributes(this)].find(a => a.name.toLowerCase() === name.toLowerCase()) || virtualAttr(this, name);
        }),
        "IHTMLElement6.getAttributeNode": method(function (name) {
            /* only an attribute the element has: dom.c expects NULL for a property attribute that is not set */
            return realAttrNode(this, String(name));
        }),
        "IHTMLElement4.setAttributeNode": method(function (a) {
            if (!a)
                failWith(0x80070057);
            if (hostIds.has(a)) {
                /* an attribute node of another document: the element takes a node of its own document that lives from it */
                const foreign = a;
                a = this.ownerDocument.createAttribute(String(plain(a.name) ?? ""));
                const value = plain(foreign.value);
                a.value = value === null || value === undefined ? "" : String(value);
                foreignNodes.set(a, foreign);
            }
            else if (a.ownerElement)
                failWith(0x80070057);
            const old = this.setAttributeNode(a) || null;
            /* in the modes before 8 an attribute is a member of its element, as after setAttribute */
            if (documentMode(doc()) < 8)
                setLegacyAttribute(this, a.name, a.value, false);
            return old && foreignNodes.has(old) ? foreignNodes.get(old) : old;
        }),
        "IHTMLDocument5.createAttribute": method(function (name) {
            const a = this.createAttribute(String(name));
            rawValues.set(a, undefined);
            return a;
        }),
        "IHTMLElement2.clientTop": value(function () { return 0; }),
        "IDocumentRange.createRange": method(function () { return tagged(this.createRange(), "IHTMLDOMRange"); }),
        "IHTMLElement.contains": method(function (other) { return !!other && this.contains(other); }),
        "IHTMLElement.insertAdjacentHTML": method(function (where, html) {
            const t = doc().createElement("template");
            t.innerHTML = String(html);
            const nodes = [...(t.content || t).childNodes];
            const order = /^(afterbegin|afterend)$/i.test(where) ? nodes.reverse() : nodes;
            for (const n of order) insertAt(this, where, n);
            if (handlerMarkup(html))
                installAttributeHandlers(this.parentNode || this);
        }),
        "IHTMLElement.insertAdjacentText": method(function (where, text) { insertAt(this, where, doc().createTextNode(String(text))); }),
        "IHTMLElement2.scopeName": constant("HTML"),
        "IHTMLElement2.tagUrn": constant(""),
        "IHTMLElement2.currentStyle": value(function () { return styleBridge.current(this); }),
        "IHTMLElement2.runtimeStyle": value(function () { return styleBridge.runtime(this); }),
        "IHTMLElement2.readyState": value(function () {
            if (this.localName === "script")
                return scriptStates.get(this) || "uninitialized";
            return /^i?frame$/.test(this.localName) ? frameReadyState(this) : "complete";
        }),
        "IHTMLFrameBase2.readyState": value(function () { return frameReadyState(this); }),
        "IHTMLBodyElement.background": value(function () { return typed(8, this.getAttribute("background")); }, function (v) {
            if (v === null || v === undefined)
                this.removeAttribute("background");
            else
                this.setAttribute("background", String(v));
        }),
        "IHTMLBodyElement.createTextRange": method(function () { return textRanges.create(this.ownerDocument, null); }),
        "IHTMLObjectElement.object": value(function () { return plugins.has(this) ? N.external(OP.pluginObject, g.__lntRef(this), "") : null; }),
        "IHTMLObjectElement.classid": value(function () { return this.getAttribute("classid") ?? ""; },
                                            function (v) { this.setAttribute("classid", String(v)); createPlugin(this, false); }),
        "IHTMLObjectElement.width": value(function () { return this.getAttribute("width") ?? ""; },
                                          function (v) { this.setAttribute("width", String(v)); if (plugins.has(this)) N.external(OP.pluginAmbient, g.__lntRef(this), ""); }),
        "IHTMLObjectElement.height": value(function () { return this.getAttribute("height") ?? ""; },
                                           function (v) { this.setAttribute("height", String(v)); if (plugins.has(this)) N.external(OP.pluginAmbient, g.__lntRef(this), ""); }),
        "IHTMLFrameBase2.contentWindow": value(function () { return frameWindow(this); }),
        "IHTMLFrameElement3.contentDocument": value(function () { const w = frameWindow(this); return w ? w.document : null; }),
        "IHTMLFrameBase.src": value(function () { return this.getAttribute("src") ?? ""; },
                                       function (v) { this.setAttribute("src", String(v)); reloadFrame(this); }),
        "IHTMLElement2.canHaveChildren": constant(true),
        "IHTMLElement2.setCapture": method(() => {}),
        "IHTMLElement2.releaseCapture": method(() => {}),
        "IHTMLElement2.componentFromPoint": method(() => ""),
        "IHTMLElement2.doScroll": method(() => { if (!inPlaceActive) failWith(0x8000000A); }),
        "IHTMLElement2.getElementsByTagName": method(function (name) { return byTag(this, name); }),
        "IHTMLElement2.attachEvent": method(function (type, fn) { return attachEvent.call(this, type, hostFunction(fn, "attached")); }),
        "IHTMLElement2.detachEvent": method(function (type, fn) { return detachEvent.call(this, type, hostFunction(fn, "attached")); }),
        "IHTMLElement2.addFilter": method(() => {}),
        "IHTMLElement2.removeFilter": method(() => {}),
        "IHTMLElement2.behaviorUrns": value(function () { return tagged([], "IHTMLElementCollection"); }),
        "IHTMLElement2.addBehavior": method(() => 0),
        "IHTMLElement2.removeBehavior": method(() => false),
        "IHTMLElement2.accessKey": value(function () { return this.getAttribute("accesskey") || ""; }, function (v) { this.setAttribute("accesskey", String(v)); }),
        "IHTMLElement2.dir": value(function () { return rawAttribute(this, "dir") || null; }, function (v) { rawSetAttribute(this, "dir", String(v)); }),
        "IHTMLElement2.getExpression": method(() => null),
        "IHTMLElement2.setExpression": method(() => {}),
        "IHTMLElement2.removeExpression": method(() => false),
        "IHTMLElement2.readyStateValue": constant(4),
        "IHTMLElement3.isContentEditable": value(function () { return this.getAttribute("contenteditable") === "true"; }),
        "IHTMLElement3.contentEditable": value(function () { return this.getAttribute("contenteditable") || "inherit"; }, function (v) { this.setAttribute("contenteditable", String(v)); }),
        "IHTMLElement3.disabled": value(function () { return this.hasAttribute("disabled"); }, function (v) { v ? this.setAttribute("disabled", "") : this.removeAttribute("disabled"); }),
        "IHTMLElement3.isDisabled": value(function () { return this.hasAttribute("disabled"); }),
        "IHTMLElement3.hideFocus": value(function () { return false; }, () => {}),
        "IHTMLElement3.inflateBlock": value(function () { return false; }, () => {}),
        "IHTMLElement3.glyphMode": constant(0),
        "IHTMLElement3.isMultiLine": constant(true),
        "IHTMLElement3.canHaveHTML": constant(true),
        "IHTMLElement3.mergeAttributes": method(function (source) { for (const a of [...realAttributes(source)]) this.setAttribute(a.name, a.value); }),
        "IHTMLElement3.fireEvent": method(function (type, event) { return fireIE.call(this, type, event); }),
        "IEventTarget.addEventListener": method(function (type, fn, capture) { this.addEventListener(String(type), hostFunction(fn, true), !!capture); }),
        "IEventTarget.removeEventListener": method(function (type, fn, capture) { this.removeEventListener(String(type), hostFunction(fn, true), !!capture); }),
        "IHTMLElement3.dragDrop": method(() => false),
        "IHTMLElement3.setActive": method(() => {}),
        "IHTMLElement4.normalize": method(function () { this.normalize && this.normalize(); }),
        "IHTMLElement6.ie9_nodeName": value(function () { return this.nodeName; }),
        "IHTMLElement6.getElementsByTagNameNS": method(function (ns, name) { return byTag(this, name); }),
        "IHTMLElement6.getElementsByClassName": method(function (name) { return elements(this.getElementsByClassName(String(name))); }),
        "IHTMLElement6.hasAttributes": method(function () { return realAttributes(this).length > 0; }),
        "IHTMLUniqueName.uniqueID": value(function () { if (!this.__lntUniqueNumber) this.__lntUniqueNumber = ++uniqueSeed; return "ms__id" + this.__lntUniqueNumber; }),
        "IHTMLUniqueName.uniqueNumber": value(function () { if (!this.__lntUniqueNumber) this.__lntUniqueNumber = ++uniqueSeed; return this.__lntUniqueNumber; }),
        "IHTMLDOMNode.childNodes": value(function () { return children(this.childNodes); }),
        "IHTMLDOMNode.attributes": value(function () {
            if (!realAttributes(this))
                return null;
            return tagged(this.nodeType === 1 ? attrCollection(this) : realAttributes(this),
                          "IHTMLAttributeCollection,IHTMLAttributeCollection2,IHTMLAttributeCollection3,IHTMLAttributeCollection4");
        }),
        "IHTMLDOMNode.appendChild": method(function (node) { if (!node) failWith(0x80070057); return this.appendChild(node); }),
        "IHTMLDOMNode.insertBefore": method(function (node, ref) {
            if (!node)
                failWith(0x80070057);
            return this.insertBefore(node, ref === undefined ? null : ref);
        }),
        "IHTMLDOMNode.removeChild": method(function (node) { if (!node) failWith(0x80070057); return this.removeChild(node); }),
        "IHTMLDOMNode.removeNode": method(function () { if (this.parentNode) this.parentNode.removeChild(this); return this; }),
        "IHTMLDOMNode.swapNode": method(function (other) {
            const a = doc().createTextNode(""), b = doc().createTextNode("");
            this.replaceWith(a); other.replaceWith(b); a.replaceWith(other); b.replaceWith(this); return this;
        }),
        "IHTMLDOMNode.replaceNode": method(function (other) { this.replaceWith(other); return this; }),
        "IHTMLDOMNode2.ownerDocument": value(function () { return this.ownerDocument; }),
        "IHTMLDOMNode3.isSupported": method(() => true),
        "IHTMLDOMNode3.ie9_appendChild": method(function (n) { return this.appendChild(n); }),
        "IHTMLDOMNode3.ie9_insertBefore": method(function (n, ref) { return this.insertBefore(n, ref === undefined ? null : ref); }),
        "IHTMLDOMNode3.ie9_removeChild": method(function (n) { return this.removeChild(n); }),
        "IHTMLDOMNode3.ie9_replaceChild": method(function (n, o) { return this.replaceChild(n, o); }),
        "IHTMLDOMNode3.ie9_cloneNode": method(function (deep) { return this.cloneNode(!!deep); }),
        "IHTMLDOMNode3.ie9_hasAttributes": method(function () { return !!realAttributes(this) && realAttributes(this).length > 0; }),
        "IHTMLDOMNode3.ie9_nodeValue": value(function () { return this.nodeValue; }, function (v) { this.nodeValue = v; }),
        "IHTMLDOMTextNode.data": value(function () { return this.data; }, function (v) { this.data = String(v); }),
        "IHTMLDOMTextNode.length": value(function () { return this.data.length; }),
        "IHTMLDOMTextNode.toString": method(function () { return "[object Text]"; }),
        "IHTMLDOMTextNode.splitText": method(function (at) { return this.splitText(at); }),
        "IHTMLElementCollection.toString": method(function () { return "[object HTMLCollection]"; }),
        "IHTMLElementCollection.length": value(function () { return this.length; }),
        "IHTMLElementCollection.tags": method(function (name) { return elements([...this].filter(e => String(e.localName).toLowerCase() === String(name).toLowerCase())); }),
        "IHTMLElementCollection._newEnum": value(function () { return tagged([...this], "#enum"); }),
        "IHTMLDOMChildrenCollection._newEnum": value(function () { return tagged([...this], "#enum"); }),
        "IHTMLAttributeCollection.item": method(function (name) {
            const found = typeof name === "number" ? attrList(this)[name] : namedAttr(this, String(name));
            return found ?? failWith(0x80070057);
        }),
        "IHTMLAttributeCollection4.length": value(function () { const el = attrOwners.get(this); return el ? realAttributes(el).length : this.length; }),
        "IHTMLAttributeCollection4.item": method(function (i) { const el = attrOwners.get(this); return (el ? realAttributes(el)[i] : this[i]) ?? null; }),
        "IHTMLAttributeCollection4.getNamedItem": method(function (name) { const el = attrOwners.get(this); return (el ? realAttrNode(el, String(name)) : this.getNamedItem(String(name))) ?? null; }),
        "IHTMLAttributeCollection.length": value(function () { return attrList(this).length; }),
        "IHTMLAttributeCollection2.getNamedItem": method(function (name) {
            const found = namedAttr(this, String(name)), el = attrOwners.get(this);
            return found || !el || documentMode(el.ownerDocument) < 9 ? found : virtualAttr(el, String(name));
        }),
        "IHTMLAttributeCollection._newEnum": value(function () { return tagged(attrList(this), "#enum"); }),
        "IHTMLDOMAttribute.nodeName": value(function () { return ie8Names.has(this) ? ie8Names.get(this) : this.name; }),
        "IHTMLDOMAttribute.nodeValue": value(function () { const v = attrRaw(this); return v === "" ? typed(8, null) : v; },
                                             function (v) { setAttrRaw(this, v); }),
        "IHTMLDOMAttribute.specified": value(function () {
            const info = attrState.get(this);
            if (info && info.alias)
                return [...realAttributes(info.el)].some(a => a.name.toLowerCase() === info.alias.toLowerCase());
            if (info && info.ie8)
                return info.ie8 === "expando" || (info.ie8 === "handler" ? typeof info.el[info.name] === "string" : !!info.specified);
            /* A name the element has only as an attribute is never specified (dom.c setAttribute of formaction) */
            if (info && info.only)
                return false;
            return info ? expandoProp(info.el, info.name) : !!this.ownerElement;
        }),
        "IHTMLDOMAttribute2.expando": value(function () { return attrExpando(this); }),
        "IHTMLDOMAttribute2.value": value(function () { return attrText(this); }, function (v) { setAttrRaw(this, String(v ?? "")); }),
        "IHTMLDOMAttribute2.parentNode": constant(null),
        "IHTMLDOMAttribute2.childNodes": attrChildren("childNodes"),
        "IHTMLDOMAttribute2.firstChild": attrChildren("firstChild"),
        "IHTMLDOMAttribute2.lastChild": attrChildren("lastChild"),
        "IHTMLDOMAttribute2.previousSibling": constant(null),
        "IHTMLDOMAttribute2.nextSibling": constant(null),
        "IHTMLDOMAttribute2.attributes": constant(null),
        "IHTMLDOMAttribute2.hasChildNodes": method(function () { return documentMode(this.ownerDocument || doc()) >= 9 && this.hasChildNodes(); }),
        "IHTMLDOMAttribute2.appendChild": method(() => null),
        "IHTMLDOMAttribute2.insertBefore": method(() => null),
        "IHTMLDOMAttribute2.replaceChild": method(() => null),
        "IHTMLDOMAttribute2.removeChild": method(() => null),
        "IHTMLDOMAttribute2.cloneNode": method(function () { const c = this.cloneNode(); c.value = attrText(this); return c; }),
        "IHTMLDocument2.images": value(function () { return elements(this.querySelectorAll("img")); }),
        "IHTMLDocument2.applets": value(function () { return elements(this.querySelectorAll("applet,object")); }),
        "IHTMLDocument2.links": value(function () { return elements(this.querySelectorAll("a[href],area[href]")); }),
        "IHTMLDocument2.forms": value(function () { return elements(this.querySelectorAll("form")); }),
        "IHTMLDocument2.anchors": value(function () { return xmlMime.has(this) ? emptyAnchors() : elements(this.querySelectorAll("a[name], a[id]")); }),
        "IHTMLDocument2.scripts": value(function () { return elements(this.querySelectorAll("script")); }),
        "IHTMLDocument2.embeds": value(function () { return elements(this.querySelectorAll("embed")); }),
        "IHTMLDocument2.plugins": value(function () { return elements(this.querySelectorAll("embed")); }),
        "IHTMLDocument2.frames": value(() => g),
        "IHTMLDocument2.activeElement": value(function () { return this.activeElement || this.body; }),
        "IHTMLDocument2.designMode": value(function () { return docState(this).designMode; }, function (v) {
            const mode = { on: "On", off: "Off", inherit: "Inherit" }[String(v).toLowerCase()];
            if (!mode)
                throw new Error("invalid designMode " + v);
            if (mode === "On" && this === doc() && docState(this).designMode !== "On")
                N.state("designmode");
            docState(this).designMode = mode;
        }),
        "IHTMLDocument2.selection": value(function () { return selectionObject(this); }),
        "IHTMLDocument2.alinkColor": value(function () { return this.body ? this.body.getAttribute("alink") || "" : ""; }, function (v) { this.body && this.body.setAttribute("alink", String(v)); }),
        "IHTMLDocument2.bgColor": value(function () { return this.body ? this.body.getAttribute("bgcolor") || "#ffffff" : "#ffffff"; }, function (v) { this.body && this.body.setAttribute("bgcolor", String(v)); }),
        "IHTMLDocument2.fgColor": value(function () { return this.body ? this.body.getAttribute("text") || "#000000" : "#000000"; }, function (v) { this.body && this.body.setAttribute("text", String(v)); }),
        "IHTMLDocument2.linkColor": value(function () { return this.body ? this.body.getAttribute("link") || "#0000ff" : "#0000ff"; }, function (v) { this.body && this.body.setAttribute("link", String(v)); }),
        "IHTMLDocument2.vlinkColor": value(function () { return this.body ? this.body.getAttribute("vlink") || "#800080" : "#800080"; }, function (v) { this.body && this.body.setAttribute("vlink", String(v)); }),
        "IHTMLDocument2.referrer": value(() => String(loadInfo.referrer || "")),
        "IHTMLDocument2.lastModified": value(lastModified),
        "IHTMLDocument2.domain": value(function () { return docState(this).domain ?? (pageUrl.protocol === "about:" ? failWith(0x80004005) : g.location.hostname); }, putDomain),
        "IHTMLDocument2.cookie": value(() => N.cookie(pageUrl.href) ?? null, setCookie),
        "IHTMLDocument2.location": value(function () { return markupContainers.has(this) ? failWith(0x8000FFFF) : memberOf(this, "location"); },
                                          function (v) { memberOf(this, "location"); this.location = v; }),
        "IHTMLDocument2.body": value(function () { return markupContainers.has(this) ? this.querySelector("body") : memberOf(this, "body"); }),
        "IMarkupServices.CreateMarkupContainer": method(markupContainer),
        "IMarkupServices.ParseString": method(parseMarkup),
        "IHTMLDocument2.expando":value(function () { return docState(this).expando; }, function (v) { docState(this).expando = !!v; }),
        "IHTMLDocument2.charset": value(function () { return docState(this).charset; }, function (v) { docState(this).charset = String(v); }),
        "IHTMLDocument2.defaultCharset": value(function () { return docState(this).defaultCharset; }, function (v) { docState(this).defaultCharset = String(v); }),
        "IHTMLDocument2.mimeType": value(function () { return String(xmlMime.get(this) || loadInfo.mimeName || ""); }),
        "IHTMLDocument2.fileSize": value(fileSize),
        "IHTMLDocument2.fileCreatedDate": value(fileCreatedDate),
        "IHTMLDocument2.fileModifiedDate": value(fileModifiedDate),
        "IHTMLDocument2.fileUpdatedDate": value(fileUpdatedDate),
        "IHTMLDocument2.security": value(() => loadInfo.security ? String(loadInfo.security)
                                                                 : "This type of document does not have a security certificate."),
        "IHTMLDocument2.protocol": value(() => g.location.protocol === "https:" ? "HyperText Transfer Protocol with Privacy" : "HyperText Transfer Protocol"),
        "IHTMLDocument2.nameProp": value(function () { return this.title; }),
        "IHTMLDocument2.write": method(function (...parts) { this.write(...parts.flat()); }),
        "IHTMLDocument2.writeln": method(function (...parts) { this.writeln(...parts.flat()); }),
        "IHTMLDocument2.close": method(function () { this.close(); }),
        "IHTMLDocument2.clear": method(() => {}),
        "IHTMLDocument2.queryCommandSupported": method(name => COMMANDS.has(String(name).toLowerCase())),
        "IHTMLDocument2.queryCommandEnabled": method(function (name) {
            const key = commandKey(name);
            return key === "selectall" || key === "unselect" || CLIPBOARD.has(key) || editing(this);
        }),
        "IHTMLDocument2.queryCommandState": method(function (name) { return commandState(this, name); }),
        "IHTMLDocument2.queryCommandIndeterm": method(function (name) {
            const key = commandKey(name);
            return !!INLINE[key] && inlineState(currentSelection(this), INLINE[key][1]).some;
        }),
        /* TODO: queryCommandText returns no command description */
        "IHTMLDocument2.queryCommandText": method(() => ""),
        "IHTMLDocument2.queryCommandValue": method(function (name) { return commandValue(this, name); }),
        "IHTMLDocument2.execCommand": method(function (name, showUI, v) {
            const key = String(name).toLowerCase();
            /* FIXME: an element that is hidden is shown in design mode whatever this command asked for */
            if (key === "respectvisibilityindesign")
                return true;
            return COMMANDS.has(key) ? execCommand(this, name, v) : failWith(0x80040100);
        }),
        "IHTMLDocument2.execCommandShowHelp": method(() => false),
        "IHTMLDocument2.elementFromPoint": method((x, y) => elementAt(+x || 0, +y || 0)),
        "IHTMLDocument2.parentWindow": value(() => g),
        "IHTMLDocument2.toString": method(function () { return documentMode(this) < 9 ? "[object]" : "[object Document]"; }),
        "IHTMLDocument2.createElement": method(function (tag) {
            const s = String(tag).trim();
            if (s.startsWith("<")) { const t = this.createElement("template"); t.innerHTML = s; return (t.content || t).firstChild; }
            return this.createElement(s);
        }),
        "IHTMLDocument3.releaseCapture": method(() => {}),
        "IHTMLDocument3.recalc": method(() => {}),
        "IHTMLDocument3.uniqueID": value(() => "ms__id" + (++uniqueSeed)),
        "IHTMLDocument3.attachEvent": method(function (type, fn) { return attachEvent.call(this, type, hostFunction(fn, "attached")); }),
        "IHTMLDocument3.detachEvent": method(function (type, fn) { return detachEvent.call(this, type, hostFunction(fn, "attached")); }),
        "IHTMLDocument3.dir": value(function () { return this.documentElement.getAttribute("dir") || null; }, function (v) { this.documentElement.setAttribute("dir", String(v)); }),
        "IHTMLDocument3.parentDocument": constant(null),
        "IHTMLDocument3.enableDownload": value(function () { return docState(this).enableDownload; }, function (v) { docState(this).enableDownload = !!v; }),
        "IHTMLDocument3.baseUrl": value(function () { return docState(this).baseUrl; }, function (v) { docState(this).baseUrl = String(v); }),
        "IHTMLDocument3.childNodes": value(function () { return children(this.childNodes); }),
        "IHTMLDocument3.inheritStyleSheets": value(function () { return docState(this).inheritStyleSheets; }, function (v) { docState(this).inheritStyleSheets = !!v; }),
        "IHTMLDocument3.getElementsByName": method(function (name) {
            const legacy = documentMode(this) < 9, want = legacy ? String(name).toLowerCase() : String(name);
            return elements([...this.querySelectorAll("*")].filter(e => [e.getAttribute("id"), e.getAttribute("name")].some(v => v !== null && (legacy ? v.toLowerCase() : v) === want)));
        }),
        "IHTMLDocument3.getElementsByTagName": method(function (name) { return byTag(this, name); }),
        "IHTMLDocument4.focus": method(() => {}),
        "IHTMLDocument4.hasFocus": method(() => true),
        // one collection of the namespaces for a document (namespacesOf below)
        "IHTMLDocument4.namespaces": value(function () { return namespacesOf(this); }),
        "IHTMLDocument4.media": value(() => "", () => {}),
        "IHTMLDocument4.createEventObject": method(() => ieView(new (engineClass("Event"))(""))),
        "IHTMLDocument4.fireEvent": method(function (type, event) { return fireIE.call(this, type, event); }),
        "IHTMLDocument4.URLUnencoded": value(() => decodeURI(g.location.href)),
        "IHTMLXMLHttpRequest.responseXML": value(function () {
            if (this.readyState < 4)
                return null;
            /* TODO: from document mode 10 the response is an HTML document node */
            const handle = N.external(OP.xmlDocument, 0, String(this.responseText || ""));
            return handle === null ? null : g.__lntHost(handle);
        }),
        "IHTMLXMLHttpRequest.status": value(function () { return this.readyState < 2 ? failWith(0x80004005) : this.status; }),
        "IHTMLXMLHttpRequest.statusText": value(function () { return this.readyState < 2 ? failWith(0x80004005) : this.statusText; }),
        "IHTMLXMLHttpRequest.getAllResponseHeaders": method(function () { return this.readyState < 2 ? failWith(0x80004005) : this.getAllResponseHeaders(); }),
        "IHTMLXMLHttpRequest.getResponseHeader": method(function (name) {
            if (name === null || name === undefined || name === "")
                failWith(0x80070057);
            return this.readyState < 2 ? failWith(0x80004005) : this.getResponseHeader(name);
        }),
        "IHTMLXMLHttpRequest2.timeout": value(function () { return this.timeout; }, function (v) { if (+v < 0) failWith(0x80070057); this.timeout = +v; }),
        "IHTMLStorage.key": method(function (i) { return i < 0 || i >= this.length ? failWith(0x80070057) : this.key(i); }),
        "IHTMLStorage.remainingSpace": value(function () { return this.remainingSpace; }),
        "IHTMLDocument5.compatMode": value(function () { return documentMode(this) > 5 ? "CSS1Compat" : "BackCompat"; }),
        "IHTMLDocument6.documentMode": value(function () { return typed(4, documentMode(this)); }),
        "IHTMLLocation.host": locationPart("host", () => { const u = pageUrl, p = locationPort(u); return u.hostname ? u.hostname + (p ? ":" + p : "") : null; }),
        "IHTMLLocation.hostname": locationPart("hostname", () => pageUrl.hostname || null),
        "IHTMLLocation.port": locationPart("port", () => locationPort(pageUrl)),
        "IHTMLLocation.pathname": locationPart("pathname", () => pageUrl.protocol === "file:" ? pageUrl.pathname.replace(/^\//, "") : pageUrl.pathname),
        "IHTMLLocation.search": locationPart("search", () => pageUrl.search || null),
        "IHTMLLocation.hash": locationPart("hash", () => pageUrl.hash || null),
        "IHTMLDocument6.compatible": value(() => tagged([], "IHTMLDocumentCompatibleInfoCollection")),
        "IHTMLDocument6.updateSettings": method(() => {}),
        "IHTMLDocument7.defaultView": value(() => g),
        "IHTMLDocument7.getElementsByTagNameNS": method(function (ns, name) { return byTag(this, name); }),
        "IHTMLDocument7.getElementsByClassName": method(function (name) { return elements(this.getElementsByClassName(String(name))); }),
        "IHTMLDocument7.characterSet": constant("utf-8"),
        "IHTMLDocument7.inputEncoding": constant("utf-8"),
        "IHTMLDocument7.xmlEncoding": constant(null),
        "IHTMLDocument7.xmlStandalone": value(() => false, () => {}),
        "IHTMLDocument7.xmlVersion": value(() => null, () => {}),
        "IHTMLDocument7.hasAttributes": method(() => false),
        "IHTMLDocument7.ie9_body": value(function () { return this.body; }, () => {}),
        "IHTMLWindow2.close": method(() => {
            if (loadInfo.dialog)
                return void N.close();
            /* TODO: close the browser window when no WindowClosing sink cancels */
            N.external(OP.windowClosing, 0, "");
        }),
        "IHTMLWindow2.length": value(() => frameList().length),
        "IHTMLWindow2.item": method(index => frameItem(index)),
        "IHTMLWindow2._newEnum": value(() => tagged(frameList().map(frameWindow), "#enum")),
        "IHTMLWindow2.frames": value(() => g),
        "IHTMLWindow2.defaultStatus": value(() => String(windowState.defaultStatus ?? ""), v => { windowState.defaultStatus = String(v ?? ""); }),
        "IHTMLWindow2.status": value(() => String(windowState.status ?? ""), v => { windowState.status = String(v ?? ""); }),
        "IHTMLWindow2.confirm": method(message => g.confirm(message)),
        "IHTMLWindow2.prompt": method((message, initial) => g.prompt(message, initial)),
        "IHTMLWindow2.setTimeout": method((code, ms) => g.setTimeout(hostFunction(code), ms)),
        "IHTMLWindow2.setInterval": method((code, ms) => g.setInterval(hostFunction(code), ms)),
        "IHTMLWindow2.Option": value(() => tagged({ create: (text, v, d, s) => { const o = g.document.createElement("option"); if (text !== undefined) o.textContent = String(text); if (v !== undefined) o.setAttribute("value", String(v)); return o; } }, "IHTMLOptionElementFactory")),
        "IHTMLWindow2.opener": value(() => windowState.opener, v => { windowState.opener = v === undefined ? null : v; }),
        "IHTMLWindow2.name": value(() => g.name ? String(g.name) : typed(8, null), v => { g.name = String(v); }),
        "IHTMLWindow2.parent": value(() => ownerWindow(false)),
        "IHTMLWindow2.self": value(() => g),
        "IHTMLWindow2.top": value(() => ownerWindow(true)),
        "IHTMLWindow2.window": value(() => g),
        "IHTMLWindow2.closed": constant(false),
        "IHTMLWindow2.navigate": method(url => { g.location.href = String(url); }),
        "IHTMLWindow2.event": value(() => {
            const event = g.event;
            if (event === undefined || event === null || typeof event !== "object")
                return null;
            if (!windowViews.has(event))
                windowViews.set(event, ieCopy(ieView(event)));
            return windowViews.get(event);
        }),
        "IHTMLWindow2.clientInformation": value(() => g.navigator),
        "IHTMLWindow2.offscreenBuffering": value(() => "auto", () => {}),
        "IHTMLWindow2.showModalDialog": method((url, args, options) => showModalDialog(url, args, options)),
        /* TODO: showHelp opens no help viewer */
        "IHTMLWindow2.showHelp": method(() => {}),
        "IHTMLWindow2.moveTo": method(() => {}), "IHTMLWindow2.moveBy": method(() => {}),
        "IHTMLWindow2.resizeTo": method(() => {}), "IHTMLWindow2.resizeBy": method(() => {}),
        "IHTMLWindow2.toString": method(() => "[object Window]"),
        "IHTMLWindow3.screenLeft": value(() => 0), "IHTMLWindow3.screenTop": value(() => 0),
        "IHTMLWindow3.attachEvent": method((type, fn) => (windowAttach || g.attachEvent)(type, hostFunction(fn, "attached"))),
        "IHTMLWindow3.detachEvent": method((type, fn) => (windowDetach || g.detachEvent)(type, hostFunction(fn, "attached"))),
        "IHTMLWindow3.setTimeout": method((code, ms) => g.setTimeout(hostFunction(code), ms)),
        "IHTMLWindow3.setInterval": method((code, ms) => g.setInterval(hostFunction(code), ms)),
        "IHTMLWindow3.clipboardData": value(() => null),
        "IHTMLWindow3.showModelessDialog": method(() => null),
        "IHTMLWindow4.createPopup": method(() => null),
        "IHTMLWindow4.frameElement": value(() => null),
        "IHTMLWindow5.XMLHttpRequest": value(() => blankPage ? undefined : g.XMLHttpRequest ? tagged({ create: () => new g.XMLHttpRequest() }, "IHTMLXMLHttpRequestFactory") : null, () => {}),
        "IHTMLWindow6.XDomainRequest": value(() => blankPage ? undefined : g.XDomainRequest ? tagged({ create: () => new g.XDomainRequest() }, "IHTMLXDomainRequestFactory") : null, () => {}),
        "IHTMLXDomainRequest.timeout": value(function () { return this.timeout; }, function (v) { if (+v < 0) failWith(0x80070057); this.timeout = +v; }),
        "IHTMLWindow6.maxConnectionsPerServer": constant(6),
        "IHTMLWindow6.sessionStorage": value(() => pageUrl && pageUrl.protocol === "about:" && !blankPage ? failWith(1) : g.sessionStorage),
        "IHTMLWindow6.localStorage": value(() => pageUrl && pageUrl.protocol === "about:" && !blankPage ? failWith(1) : g.localStorage),
        "IHTMLWindow6.postMessage": method(function (message, targetOrigin, source, origin) {
            if (source === undefined)
                failWith(0x80004004);
            postWindowMessage(message, targetOrigin, source, origin);
        }),
        "IHTMLDocument2.title": value(function () { return this.title; }, function (v) { this.title = String(v); noteTitle(); }),
        "IDocumentEvent.createEvent": method(function (name) {
            if (/^messageevent$/i.test(String(name)) && g.MessageEvent)
            {
                const event = new (engineClass("MessageEvent"))("");
                for (const name of ["data", "origin"])
                    try { Object.defineProperty(event, name, { configurable: true, enumerable: true, writable: true, value: undefined }); } catch (e) {}
                return event;
            }
            const kind = String(name).toLowerCase();
            const Kind = { uievent: g.UIEvent, mouseevent: g.MouseEvent, keyboardevent: g.KeyboardEvent }[kind];
            let event;
            try { event = typeof Kind === "function" ? new Kind("") : null; } catch (e) { event = null; }
            if (!event)
                event = this.createEvent(String(name));
            if (kind in CREATED_EVENT_IFACES)
                createdEventIfaces.set(event, CREATED_EVENT_IFACES[kind]);
            return event;
        }),
        "IDOMStorageEvent.key": value(function () { return storageString(this, "key"); }),
        "IDOMStorageEvent.oldValue": value(function () { return storageString(this, "oldValue"); }),
        "IDOMStorageEvent.newValue": value(function () { return storageString(this, "newValue"); }),
        "IDOMEvent.type": value(function () { return createdEventIfaces.has(this) && this.type === "" ? null : this.type; }),
        "IEventTarget.dispatchEvent": method(function (event) {
            if (event === null || event === undefined)
                failWith(0x80070057);
            return this.dispatchEvent(event);
        }),
        "IDOMMessageEvent.data": value(function () { return this.data !== undefined ? this.data : documentMode(g.document) < 10 ? "" : undefined; }),
        "IDOMMessageEvent.origin": value(function () { return this.origin === undefined ? null : this.origin; }),
        "IDOMMessageEvent.source": value(function () { return this.source === undefined ? null : this.source; }),
        "IDOMMessageEvent.initMessageEvent": method(function (type, bubbles, cancelable, data, origin, lastEventId, source) {
            for (const [name, v] of [["type", String(type)], ["bubbles", !!bubbles], ["cancelable", !!cancelable]]) {
                try { Object.defineProperty(this, name, { configurable: true, writable: true, value: v }); } catch (e) {}
            }
            const own = (name, v) => Object.defineProperty(this, name, { configurable: true, enumerable: true, writable: true, value: v });
            if (data !== undefined && data !== null && data !== "")
                own("data", data);
            if (origin !== undefined && origin !== null && origin !== "")
                own("origin", String(origin));
            own("lastEventId", lastEventId === undefined || lastEventId === null ? "" : String(lastEventId));
            own("source", source === undefined ? null : source);
        }),
        "IHTMLWindow6.toStaticHTML": method(staticMarkup),
        "IHTMLWindow6.msWriteProfilerMark": method(() => {}),
        "IHTMLWindow7.getComputedStyle": method(function (node) { return styleBridge.computed(node && node.nodeType === 1 ? node : null); }),
        "IHTMLDocument5.implementation": value(() => tagged(document.implementation, documentMode(document) >= 9
            ? "IHTMLDOMImplementation,IHTMLDOMImplementation2,IDOMImplementation" : "IHTMLDOMImplementation,IDOMImplementation")),
        "IHTMLDOMImplementation.hasFeature": method(() => false),
        "IHTMLWindow7.styleMedia": value(() => tagged({ type: "screen", matchMedium: () => false }, "IHTMLStyleMedia")),
        "IHTMLEventObj.srcElement": value(function () {
            const raw = this.__lntTarget || this;
            const source = Object.prototype.hasOwnProperty.call(this, "srcElement") ? this.srcElement :
                           sources.get(raw) || this.target || raw.target;
            return source && source.nodeType === 1 ? source : null;
        }),
        "IHTMLEventObj.returnValue": value(function () { return "__lntReturnValue" in this ? this.__lntReturnValue : this.defaultPrevented ? false : quirks() ? undefined : true; },
                                           function (v) { this.__lntReturnValue = v; if (v === false) this.preventDefault(); }),
        "IHTMLEventObj.cancelBubble": value(function () { return !!this.__lntCancelBubble; }, function (v) { if (v) { this.__lntCancelBubble = true; this.stopPropagation(); } }),
        "IHTMLEventObj.fromElement": value(function () { return this.relatedTarget || null; }),
        "IHTMLEventObj.toElement": value(function () { return this.relatedTarget || null; }),
        "IHTMLEventObj.reason": constant(0),
        "IHTMLEventObj5.data": value(function () { return g.MessageEvent && this instanceof g.MessageEvent && this.data !== undefined ? String(this.data) : null; }),
        "IHTMLEventObj5.source": value(function () { return g.MessageEvent && this instanceof g.MessageEvent && this.source ? this.source : null; }),
        "IHTMLEventObj5.origin": value(function () { return g.MessageEvent && this instanceof g.MessageEvent && this.origin !== undefined ? this.origin : null; },
                                       () => failWith(0x80020003)),
        "IHTMLEventObj5.url": value(function () { return this.__lntWritableUrl === true && typeof this.url === "string" ? this.url : null; },
                                    function (v) {
                                        if (this.__lntWritableUrl !== true)
                                            failWith(0x80020003);
                                        if (v === null)
                                            failWith(0x80004003);
                                        this.url = String(v);
                                    }),
        "IHTMLEventObj.qualifier": constant(null),
        "IHTMLEventObj.srcFilter": constant(null),
        "IHTMLEventObj.x": value(function () { return this.clientX || 0; }),
        "IHTMLEventObj.y": value(function () { return this.clientY || 0; }),
    };
    for (const name of ["altKey", "ctrlKey", "shiftKey"])
        compat["IHTMLEventObj." + name] = value(function () { return !!this[name]; });
    for (const name of ["keyCode", "button", "clientX", "clientY", "offsetX", "offsetY", "screenX", "screenY"])
        compat["IHTMLEventObj." + name] = value(function () { return this[name] || 0; });
    const formsE_INVALIDARG = 0x80070057, formsE_BADVALUE = 0x800A017C;
    const allNodes = root => {
        const list = [];
        const walk = node => {
            for (let child = node.firstChild; child; child = child.nextSibling) {
                if (child.nodeType === 1 || child.nodeType === 8)
                    list.push(child);
                if (child.nodeType === 1)
                    walk(child);
            }
        };
        walk(root);
        return list;
    };
    const allCollection = root => elements(allNodes(root));
    const isElement = el => el !== null && typeof el === "object" && el.nodeType === 1;
    const stringAttr = name => value(function () { return isElement(this) && this.hasAttribute(name) ? rawAttribute(this, name) : null; },
                                     function (v) { if (isElement(this)) rawSetAttribute(this, name, v === null || v === undefined ? "" : String(v)); });
    const DOM_ERRORS = ["UnknownError", "IndexSizeError", "DOMStringSizeError", "HierarchyRequestError", "WrongDocumentError",
                        "InvalidCharacterError", "NoDataAllowedError", "NoModificationAllowedError", "NotFoundError",
                        "NotSupportedError", "InuseAttributeError", "InvalidStateError", "SyntaxError", "InvalidModificationError",
                        "NamespaceError", "InvalidAccessError", "ValidationError", "TypeMismatchError", "SecurityError",
                        "NetworkError", "AbortError", "UrlMismatchError", "QuotaExceededError", "TimeoutError",
                        "InvalidNodeTypeError", "DataCloneError", "ConstraintError", "DataError"];
    const domErrors = g.__lntDomErrors = new WeakMap();
    const domErrorIndex = v => Number.isInteger(v) && v >= 0 && v < DOM_ERRORS.length ? v : DOM_ERRORS.length - 1;
    const DOM_ERROR_CONSTS = [
        ["INDEX_SIZE_ERR", 1], ["DOMSTRING_SIZE_ERR", 2], ["HIERARCHY_REQUEST_ERR", 3], ["WRONG_DOCUMENT_ERR", 4],
        ["INVALID_CHARACTER_ERR", 5], ["NO_DATA_ALLOWED_ERR", 6], ["NO_MODIFICATION_ALLOWED_ERR", 7], ["NOT_FOUND_ERR", 8],
        ["NOT_SUPPORTED_ERR", 9], ["INUSE_ATTRIBUTE_ERR", 10], ["INVALID_STATE_ERR", 11], ["SYNTAX_ERR", 12],
        ["INVALID_MODIFICATION_ERR", 13], ["NAMESPACE_ERR", 14], ["INVALID_ACCESS_ERR", 15], ["VALIDATION_ERR", 16],
        ["TYPE_MISMATCH_ERR", 17], ["SECURITY_ERR", 18], ["NETWORK_ERR", 19], ["ABORT_ERR", 20], ["URL_MISMATCH_ERR", 21],
        ["QUOTA_EXCEEDED_ERR", 22], ["TIMEOUT_ERR", 23, 10], ["INVALID_NODE_TYPE_ERR", 24, 10], ["DATA_CLONE_ERR", 25, 10],
        ["PARSE_ERR", 81], ["SERIALIZE_ERR", 82]];
    let domExceptionProto = null;
    const domErrorOf = o => {
        const i = domErrors.get(o);
        if (i === undefined) {
            const error = new g.Error();
            errorNumbers.set(error, 0x8000ffff | 0);
            throw error;
        }
        return i;
    };
    const domExceptionShape = mode => {
        const D = {}, P = {};
        for (const [name, code, min] of DOM_ERROR_CONSTS) {
            if (min && mode < min)
                continue;
            Object.defineProperty(D, name, { enumerable: true, value: code });
            Object.defineProperty(P, name, { enumerable: true, value: code });
        }
        Object.defineProperty(D, "prototype", { value: P });
        Object.defineProperty(D, Symbol.toStringTag, { configurable: true, value: "DOMException" });
        Object.defineProperty(D, Symbol.hasInstance, { configurable: true, value: o => o !== null && typeof o === "object" && domErrors.has(o) });
        Object.defineProperty(P, "constructor", { configurable: true, writable: true, value: D });
        Object.defineProperty(P, Symbol.toStringTag, { configurable: true, value: "DOMExceptionPrototype" });
        const getters = { code() { const i = domErrorOf(this); return i > 25 ? 0 : i; }, message() { return DOM_ERRORS[domErrorOf(this)]; } };
        if (mode >= 10)
            getters.name = function () { return DOM_ERRORS[domErrorOf(this)]; };
        for (const name of Object.keys(getters))
            Object.defineProperty(P, name, { configurable: true, enumerable: true, get: getters[name] });
        Object.defineProperty(P, "toString", { configurable: true, writable: true, value: function toString() { return DOM_ERRORS[domErrorOf(this)]; } });
        domExceptionProto = P;
        return D;
    };
    const newDomException = code => {
        const e = Object.create(domExceptionProto);
        domErrors.set(e, domErrorIndex(code));
        Object.defineProperty(e, Symbol.toStringTag, { configurable: true, value: "DOMException" });
        return e;
    };
    g.__lntDomExceptionMode = mode => {
        if (mode < 9) {
            delete g.DOMException;
            domExceptionShape(mode);
        } else {
            Object.defineProperty(g, "DOMException", { configurable: true, writable: true, enumerable: false, value: domExceptionShape(mode) });
        }
    };
    g.__lntDomExceptionMode(11);
    const invalidSelector = text => /(^|,)\s*(,|$)/.test(text) || (!/["'\[]/.test(text) && /#(?![\w\u00a0-\uffff\\-])/.test(text)) ||
        /\[\s*[^\]"'=!]*!=/.test(text);
    const selectorParts = text => {
        const parts = [];
        let depth = 0, quote = "", start = 0;
        for (let i = 0; i < text.length; i++) {
            const c = text[i];
            if (quote) {
                if (c === "\\")
                    i++;
                else if (c === quote)
                    quote = "";
            } else if (c === "\\")
                i++;
            else if (c === "\"" || c === "'")
                quote = c;
            else if (c === "(" || c === "[")
                depth++;
            else if (c === ")" || c === "]")
                depth--;
            else if (c === "," && !depth) {
                parts.push(text.slice(start, i));
                start = i + 1;
            }
        }
        parts.push(text.slice(start));
        return parts;
    };
    g.__lntCheckSelector = (node, text) => {
        if (!invalidSelector(text)) {
            const parts = text.includes(",") ? selectorParts(text) : [];
            if (parts.length > 1) {
                const owner = node.nodeType === 9 ? node : node.ownerDocument;
                const probe = owner && pageFunction(owner.createElement) ? owner.createElement("div") : null;
                if (probe && elementMatches)
                    for (const part of parts)
                        elementMatches.call(probe, part);
            }
            return;
        }
        if (documentMode(node.ownerDocument || node) >= 9)
            throw newDomException(12);
        reflectFail(0x80070057);
    };
    g.__lntSelectorError = (node, e) => {
        if (!(e instanceof Error) || (e.constructor !== Error && e.constructor !== SyntaxError) || errorNumbers.has(e))
            return;
        if (documentMode(node.ownerDocument || node) >= 9)
            throw newDomException(12);
        reflectFail(0x80070057);
    };
    Object.assign(compat, {
        "IDOMException.code": value(function () { return this.code; }, function (v) { domErrors.set(this, domErrorIndex(Number(v))); }),
        "IDOMException.message": value(function () { return this.message; }),
    });
    const selectorCall = (node, run, text) => {
        const invalid = () => failWith(documentMode(node.ownerDocument || node) < 9 ? 0x80070057 : 0x8070000c);
        if (invalidSelector(text))
            invalid();
        try { return run(); } catch (e) { invalid(); }
    };
    const databindingAttr = name => value(function () {
        return String(this.localName).toLowerCase() === "option" || !this.hasAttribute(name) ? null : rawAttribute(this, name);
    }, function (v) { rawSetAttribute(this, name, String(v ?? "")); });
    const nullableAttr = name => value(function () {
        const v = isElement(this) ? rawAttribute(this, name) : null;
        return v === null || v === "" ? null : v;
    }, function (v) { if (isElement(this)) rawSetAttribute(this, name, v === null || v === undefined ? "" : String(v)); });
    const boolAttr = name => value(function () { return this.hasAttribute(name); },
                                   function (v) { v ? rawSetAttribute(this, name, "") : this.removeAttribute(name); });
    const numberAttr = (name, fallback) => value(function () {
        const n = parseInt(rawAttribute(this, name), 10);
        return isNaN(n) ? fallback : n;
    }, function (v) { rawSetAttribute(this, name, String(Math.trunc(+v || 0))); });
    const positiveAttr = (name, fallback, status) => value(function () {
        const n = parseInt(rawAttribute(this, name), 10);
        return isNaN(n) || n <= 0 ? fallback : n;
    }, function (v) {
        if (!(+v > 0))
            failWith(status);
        rawSetAttribute(this, name, String(Math.trunc(+v)));
    });
    const lengthAttr = name => value(function () {
        const v = this.hasAttribute(name) ? rawAttribute(this, name) : null;
        return typed(8, v === null ? null : v.replace(/px$/i, ""));
    }, function (v) {
        if (v === null || v === undefined || v === "")
            this.removeAttribute(name);
        else
            rawSetAttribute(this, name, typeof v === "number" ? String(v) : String(v).replace(/px$/i, ""));
    });
    const BASIC_COLORS = {
        black: "#000000", silver: "#c0c0c0", gray: "#808080", white: "#ffffff", maroon: "#800000", red: "#ff0000",
        purple: "#800080", fuchsia: "#ff00ff", green: "#008000", lime: "#00ff00", olive: "#808000", yellow: "#ffff00",
        navy: "#000080", blue: "#0000ff", teal: "#008080", aqua: "#00ffff",
    };
    const colorValue = v => typeof v === "number" ? "#" + ((v >>> 0) & 0xffffff).toString(16).padStart(6, "0")
                                                  : BASIC_COLORS[String(v).trim().toLowerCase()] || String(v);
    const NAMED_COLORS = new Map();
    const NAMED_COLOR_TEXT =
        "aliceblue f0f8ff antiquewhite faebd7 aqua 00ffff aquamarine 7fffd4 azure f0ffff beige f5f5dc bisque ffe4c4 black 000000 " +
        "blanchedalmond ffebcd blue 0000ff blueviolet 8a2be2 brown a52a2a burlywood deb887 cadetblue 5f9ea0 chartreuse 7fff00 " +
        "chocolate d2691e coral ff7f50 cornflowerblue 6495ed cornsilk fff8dc crimson dc143c cyan 00ffff darkblue 00008b " +
        "darkcyan 008b8b darkgoldenrod b8860b darkgray a9a9a9 darkgreen 006400 darkgrey a9a9a9 darkkhaki bdb76b darkmagenta 8b008b " +
        "darkolivegreen 556b2f darkorange ff8c00 darkorchid 9932cc darkred 8b0000 darksalmon e9967a darkseagreen 8fbc8f " +
        "darkslateblue 483d8b darkslategray 2f4f4f darkslategrey 2f4f4f darkturquoise 00ced1 darkviolet 9400d3 deeppink ff1493 " +
        "deepskyblue 00bfff dimgray 696969 dimgrey 696969 dodgerblue 1e90ff firebrick b22222 floralwhite fffaf0 forestgreen 228b22 " +
        "fuchsia ff00ff gainsboro dcdcdc ghostwhite f8f8ff gold ffd700 goldenrod daa520 gray 808080 green 008000 greenyellow adff2f " +
        "grey 808080 honeydew f0fff0 hotpink ff69b4 indianred cd5c5c indigo 4b0082 ivory fffff0 khaki f0e68c lavender e6e6fa " +
        "lavenderblush fff0f5 lawngreen 7cfc00 lemonchiffon fffacd lightblue add8e6 lightcoral f08080 lightcyan e0ffff " +
        "lightgoldenrodyellow fafad2 lightgray d3d3d3 lightgreen 90ee90 lightgrey d3d3d3 lightpink ffb6c1 lightsalmon ffa07a " +
        "lightseagreen 20b2aa lightskyblue 87cefa lightslategray 778899 lightslategrey 778899 lightsteelblue b0c4de lightyellow ffffe0 " +
        "lime 00ff00 limegreen 32cd32 linen faf0e6 magenta ff00ff maroon 800000 mediumaquamarine 66cdaa mediumblue 0000cd " +
        "mediumorchid ba55d3 mediumpurple 9370db mediumseagreen 3cb371 mediumslateblue 7b68ee mediumspringgreen 00fa9a " +
        "mediumturquoise 48d1cc mediumvioletred c71585 midnightblue 191970 mintcream f5fffa mistyrose ffe4e1 moccasin ffe4b5 " +
        "navajowhite ffdead navy 000080 oldlace fdf5e6 olive 808000 olivedrab 6b8e23 orange ffa500 orangered ff4500 orchid da70d6 " +
        "palegoldenrod eee8aa palegreen 98fb98 paleturquoise afeeee palevioletred db7093 papayawhip ffefd5 peachpuff ffdab9 " +
        "peru cd853f pink ffc0cb plum dda0dd powderblue b0e0e6 purple 800080 rebeccapurple 663399 red ff0000 rosybrown bc8f8f " +
        "royalblue 4169e1 saddlebrown 8b4513 salmon fa8072 sandybrown f4a460 seagreen 2e8b57 seashell fff5ee sienna a0522d " +
        "silver c0c0c0 skyblue 87ceeb slateblue 6a5acd slategray 708090 slategrey 708090 snow fffafa springgreen 00ff7f " +
        "steelblue 4682b4 tan d2b48c teal 008080 thistle d8bfd8 tomato ff6347 turquoise 40e0d0 violet ee82ee wheat f5deb3 " +
        "white ffffff whitesmoke f5f5f5 yellow ffff00 yellowgreen 9acd32";
    for (let i = 0, parts = NAMED_COLOR_TEXT.split(/\s+/); i + 1 < parts.length; i += 2)
        NAMED_COLORS.set(parts[i], "#" + parts[i + 1]);
    const SYSTEM_COLORS = { scrollbar: 0, background: 1, activecaption: 2, inactivecaption: 3, menu: 4, window: 5, windowframe: 6,
                            menutext: 7, windowtext: 8, captiontext: 9, activeborder: 10, inactiveborder: 11, appworkspace: 12,
                            highlight: 13, highlighttext: 14, buttonface: 15, buttonshadow: 16, graytext: 17, buttontext: 18,
                            inactivecaptiontext: 19, buttonhighlight: 20, threeddarkshadow: 21, threedface: 15, threedhighlight: 20,
                            threedlightshadow: 22, threedshadow: 16, infotext: 23, infobackground: 24 };
    const systemColor = name => {
        const c = N.sysColor(SYSTEM_COLORS[name]) >>> 0;
        return "#" + [c & 0xff, (c >>> 8) & 0xff, (c >>> 16) & 0xff].map(x => x.toString(16).padStart(2, "0")).join("");
    };
    const rgbChannel = c => {
        const n = parseFloat(c);
        return c.endsWith("%") ? Math.round(Math.min(Math.max(n, 0), 100) * 255 / 100) : Math.round(Math.min(Math.max(n, 0), 255));
    };
    const legacyColor = s => {
        const t = String(s);
        if (t === "")
            return null;
        if (t.toLowerCase() === "transparent")
            return "transparent";
        if (NAMED_COLORS.has(t.toLowerCase()))
            return NAMED_COLORS.get(t.toLowerCase());
        if (Object.prototype.hasOwnProperty.call(SYSTEM_COLORS, t.toLowerCase()))
            return systemColor(t.toLowerCase());
        const rgb = /^rgb\(\s*([-+]?(?:\d+\.?\d*|\.\d+)%?)\s*,\s*([-+]?(?:\d+\.?\d*|\.\d+)%?)\s*,\s*([-+]?(?:\d+\.?\d*|\.\d+)%?)\s*\)$/i.exec(t);
        if (rgb)
            return "#" + [rgb[1], rgb[2], rgb[3]].map(c => rgbChannel(c).toString(16).padStart(2, "0")).join("");
        let h = t.replace(/[\ud800-\udbff][\udc00-\udfff]/g, "00").slice(0, 128).replace(/^#/, "").replace(/[^0-9a-f]/gi, "0");
        while (!h.length || h.length % 3)
            h += "0";
        let n = h.length / 3;
        let parts = [h.slice(0, n), h.slice(n, 2 * n), h.slice(2 * n)];
        if (n > 8) {
            parts = parts.map(part => part.slice(n - 8));
            n = 8;
        }
        while (n > 2 && parts.every(part => part[0] === "0")) {
            parts = parts.map(part => part.slice(1));
            n--;
        }
        return "#" + parts.map(part => part.slice(0, 2)).map(part => parseInt(part, 16).toString(16).padStart(2, "0")).join("");
    };
    const COLOR_PROPS = { td: ["bgColor", "borderColor"], th: ["bgColor", "borderColor"], tr: ["bgColor", "borderColor"],
                          tbody: ["bgColor"], thead: ["bgColor"], tfoot: ["bgColor"], table: ["bgColor", "borderColor"],
                          body: ["bgColor", "text", "link", "vLink", "aLink"], font: ["color"], basefont: ["color"],
                          frameset: ["borderColor"], frame: ["borderColor"], hr: ["color"] };
    const colorRe = (fn, units) => new RegExp("^" + fn + "\\(" + units.map(u => "\\s*([-+]?(?:\\d+\\.?\\d*|\\.\\d+)" + u + ")\\s*").join(",") + "\\)$", "i");
    const RGB_RE = colorRe("rgb", ["%?", "%?", "%?"]), RGBA_RE = colorRe("rgba", ["%?", "%?", "%?", ""]);
    const HSL_RE = colorRe("hsl", ["", "%", "%"]), HSLA_RE = colorRe("hsla", ["", "%", "%", ""]);
    const alphaText = a => String(Math.min(Math.max(parseFloat(a), 0), 1));
    const hslParts = m => [((Math.trunc(parseFloat(m[1])) % 360) + 360) % 360,
                           ...[m[2], m[3]].map(c => Math.trunc(Math.min(Math.max(parseFloat(c), 0), 100)) + "%")];
    const normalColor = (s, modern, prefixTransparent) => {
        const t = modern ? s.trim() : s, lower = t.toLowerCase();
        if (t === "")
            return "";
        if (prefixTransparent ? /^transparent(\s|$)/i.test(t) : lower === "transparent")
            return "transparent";
        if (NAMED_COLORS.has(lower) || Object.prototype.hasOwnProperty.call(SYSTEM_COLORS, lower))
            return lower;
        let m = RGB_RE.exec(t);
        if (m)
            return "rgb(" + [m[1], m[2], m[3]].map(rgbChannel).join(",") + ")";
        if (modern) {
            if (lower === "currentcolor")
                return "currentColor";
            if ((m = RGBA_RE.exec(t)))
                return "rgba(" + [m[1], m[2], m[3]].map(rgbChannel).join(",") + "," + alphaText(m[4]) + ")";
            if ((m = HSL_RE.exec(t)))
                return "hsl(" + hslParts(m).join(",") + ")";
            if ((m = HSLA_RE.exec(t)))
                return "hsla(" + hslParts(m).concat(alphaText(m[4])).join(", ") + ")";
        }
        const h = t.replace(/^#/, "").replace(/[^0-9a-f]/gi, "0").toLowerCase();
        return !h.length ? "#000000" : h.length > 6 ? legacyColor(t) : "#" + h;
    };
    const putColor = v => {
        if (typeof v === "number") {
            const n = Math.trunc(v);
            return n >= 0 && n <= 0xffffff ? colorValue(n) : null;
        }
        return typeof v === "string" ? normalColor(v, false, true) : null;
    };
    const readColor = (el, raw) => raw === null ? "" : documentMode(el.ownerDocument || g.document) >= 9 ? raw
        : (n => n === "" || n === "transparent" ? n : legacyColor(n))(normalColor(raw, false, true));
    const rawColorAttr = (el, attr) => {
        legacyReading++;
        try { return el.getAttribute(attr); }
        finally { legacyReading--; }
    };
    const colorProtoSet = new WeakSet(), colorProtos = new WeakMap(), colorOwners = new WeakSet();
    const colorHooks = new WeakMap(), colorMerged = new Map();
    const colorMine = el => {
        const t = el && el.nodeType === 1 ? colorMerged.get(String(el.localName).toLowerCase()) : null;
        return t && t.isPrototypeOf(el) ? String(el.localName).toLowerCase() : null;
    };
    const colorHook = start => {
        const own = (o, k) => Object.prototype.hasOwnProperty.call(o, k), ops = ["setAttribute", "getAttribute", "removeAttribute"];
        let owner = start;
        while (owner && (colorProtoSet.has(owner) || reflectProtoSet.has(owner) || !ops.every(op => own(owner, op))))
            owner = Object.getPrototypeOf(owner);
        if (!owner || ops.some(op => !pageFunction(owner[op])))
            return null;
        let prevs = colorHooks.get(owner);
        if (prevs)
            return prevs;
        prevs = { setAttribute: owner.setAttribute, getAttribute: owner.getAttribute, removeAttribute: owner.removeAttribute };
        colorHooks.set(owner, prevs);
        const lowerOf = tag => COLOR_PROPS[tag].map(n => n.toLowerCase());
        const fns = {
            setAttribute(name, v, ...rest) {
                const tag = colorMine(this), lower = String(name).toLowerCase();
                if (!tag || !lowerOf(tag).includes(lower))
                    return prevs.setAttribute.call(this, name, v, ...rest);
                const mode = documentMode(this.ownerDocument || g.document);
                return prevs.setAttribute.call(this, lower, mode >= 8 ? normalColor(String(v), mode >= 9, mode < 10) : v, ...rest);
            },
            getAttribute(name, ...rest) {
                const tag = colorMine(this), lower = String(name).toLowerCase();
                if (!tag || !lowerOf(tag).includes(lower))
                    return prevs.getAttribute.call(this, name, ...rest);
                return legacyReading || documentMode(this.ownerDocument || g.document) >= 8 ? prevs.getAttribute.call(this, lower, ...rest)
                    : readColor(this, rawColorAttr(this, lower));
            },
            removeAttribute(name, ...rest) {
                const tag = colorMine(this), lower = String(name).toLowerCase();
                return prevs.removeAttribute.call(this, tag && lowerOf(tag).includes(lower) ? lower : name, ...rest);
            },
        };
        for (const op of ops) {
            const d = Object.getOwnPropertyDescriptor(owner, op), fn = { [op]: fns[op] }[op];
            if (Object.prototype.hasOwnProperty.call(prevs[op], "toString"))
                Object.defineProperty(fn, "toString", Object.getOwnPropertyDescriptor(prevs[op], "toString"));
            Object.defineProperty(owner, op, { configurable: d.configurable, enumerable: d.enumerable, writable: d.writable, value: fn });
        }
        return prevs;
    };
    const colorMerge = (target, tag) => {
        const base = Object.getPrototypeOf(target), prevs = base && colorHook(base);
        if (!prevs)
            return false;
        colorMerged.set(tag, target);
        if (colorProtoSet.has(target))
            return true;
        const props = {};
        for (const name of COLOR_PROPS[tag]) {
            const attr = name.toLowerCase();
            props[name] = { configurable: true, enumerable: true, get() { return readColor(this, rawColorAttr(this, attr)); }, set(v) {
                const text = putColor(v);
                if (text === null)
                    this.removeAttribute(attr);
                else
                    prevs.setAttribute.call(this, attr, text);
            } };
        }
        Object.defineProperties(target, props);
        colorProtoSet.add(target);
        return true;
    };
    const colorProto = (base, tag) => {
        let byTag = colorProtos.get(base);
        if (!byTag)
            colorProtos.set(base, byTag = new Map());
        let proto = byTag.get(tag);
        if (proto)
            return proto;
        const host = (el, fn, args) => {
            if (el === null || typeof el !== "object" || base.isPrototypeOf(el))
                return fn.apply(el, args);
            const local = el.localName || Reflect.get(base, "localName", el), d = el.ownerDocument || Reflect.get(base, "ownerDocument", el);
            if (!local || !d)
                return fn.apply(el, args);
            const saved = Object.getPrototypeOf(el);
            Object.setPrototypeOf(el, Object.getPrototypeOf(d.createElement(local)));
            try { return fn.apply(el, args); }
            finally { Object.setPrototypeOf(el, saved); }
        };
        const attrs = COLOR_PROPS[tag].map(n => n.toLowerCase()), props = {
            setAttribute: { configurable: true, writable: true, value: function (name, v, ...rest) {
                if (!proto.isPrototypeOf(this))
                    return host(this, base.setAttribute, [name, v, ...rest]);
                const mode = documentMode(this.ownerDocument || g.document), lower = String(name).toLowerCase();
                if (!attrs.includes(lower))
                    return base.setAttribute.call(this, name, v, ...rest);
                return base.setAttribute.call(this, lower, mode >= 8 ? normalColor(String(v), mode >= 9, mode < 10) : v, ...rest);
            } },
            getAttribute: { configurable: true, writable: true, value: function (name, ...rest) {
                if (!proto.isPrototypeOf(this))
                    return host(this, base.getAttribute, [name, ...rest]);
                const lower = String(name).toLowerCase();
                if (!attrs.includes(lower))
                    return base.getAttribute.call(this, name, ...rest);
                return legacyReading || documentMode(this.ownerDocument || g.document) >= 8 ? base.getAttribute.call(this, lower, ...rest)
                    : readColor(this, rawColorAttr(this, lower));
            } },
            removeAttribute: { configurable: true, writable: true, value: function (name, ...rest) {
                if (!proto.isPrototypeOf(this))
                    return host(this, base.removeAttribute, [name, ...rest]);
                const lower = String(name).toLowerCase();
                return base.removeAttribute.call(this, attrs.includes(lower) ? lower : name, ...rest);
            } },
        };
        for (const name of COLOR_PROPS[tag]) {
            const attr = name.toLowerCase();
            props[name] = { configurable: true, enumerable: true, get() { return readColor(this, rawColorAttr(this, attr)); }, set(v) {
                const text = putColor(v);
                if (text === null)
                    this.removeAttribute(attr);
                else
                    base.setAttribute.call(this, attr, text);
            } };
        }
        byTag.set(tag, proto = Object.create(base, props));
        colorProtoSet.add(proto);
        return proto;
    };
    const colorElement = el => {
        const tag = el && el.nodeType === 1 ? String(el.localName).toLowerCase() : "";
        if (!Object.prototype.hasOwnProperty.call(COLOR_PROPS, tag) || (el.namespaceURI && el.namespaceURI !== "http://www.w3.org/1999/xhtml"))
            return el;
        const base = Object.getPrototypeOf(el);
        if (base && !colorProtoSet.has(base))
            Object.setPrototypeOf(el, colorProto(base, tag));
        return el;
    };
    const thisCheckedCreates = new WeakSet();
    const reflectFail = hr => {
        const e = new g.Error();
        e.number = hr | 0;
        throw e;
    };
    const bankersRound = x => {
        const r = Math.round(x);
        return Math.abs(x % 1) === 0.5 ? 2 * Math.round(x / 2) : r;
    };
    const variantInt = raw => {
        if (raw === "")
            return 0;
        if (!/^\s*[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?\s*$/.test(raw))
            return null;
        const n = bankersRound(Number(raw));
        return n > 2147483647 || n < -2147483648 ? null : n + 0;
    };
    const reflectBool = attr => ({
        get: (el, raw, mode) => raw !== null && (mode >= 8 || raw !== ""),
        put(el, v, mode) {
            if (v)
                el.setAttribute(attr, mode >= 9 ? "" : attr);
            else
                el.removeAttribute(attr);
        },
        attr8: raw => raw === null ? "" : attr,
        attr7: (el, raw) => raw !== null && raw !== "",
    });
    const reflectList = (keywords, fold) => ({
        get: (el, raw) => raw === null ? "" : fold ? (keywords.includes(raw.toLowerCase()) ? raw.toLowerCase() : "")
                                                   : (keywords.includes(raw) ? raw : ""),
        put(el, v, mode, spec, attr) {
            if (v === null)
                reflectFail(formsE_INVALIDARG);
            const t = String(v), k = fold ? t.toLowerCase() : t;
            if (fold && t === "") {
                el.removeAttribute(attr);
                return;
            }
            if (!fold && t === spec.get(el, reflectRaw(el, attr), mode))
                return;
            if (!keywords.includes(k))
                reflectFail(formsE_INVALIDARG);
            el.setAttribute(attr, k);
        },
        norm: fold ? (t, mode) => mode < 9 && keywords.includes(t.toLowerCase()) ? t.toLowerCase() : t : null,
        attr7: (el, raw) => raw === null ? "" : raw,
    });
    const reflectInt = (dflt, listValue) => ({
        get(el, raw, mode) {
            if (raw === null)
                return dflt;
            if (mode < 8) {
                const n = variantInt(raw);
                return n === null || (listValue && n < 0) ? dflt : n;
            }
            const m = /^\s*([-+]?)(\d+)(\.\d*)?$/.exec(raw);
            if (!m)
                return 1;
            if (listValue && m[1] === "-")
                return 0;
            return Math.min(Math.trunc(Number(m[1] + m[2])), 2147483647) + 0;
        },
        norm(t, mode) {
            if (mode < 8)
                return t;
            if (t === "")
                return "1";
            const m = /^\s*([-+]?)(\d+)(\.\d*)?$/.exec(t);
            if (!m || (listValue && m[1] === "-"))
                return t;
            return String(Math.min(Math.trunc(Number(m[1] + m[2])), 2147483647) + 0);
        },
        put(el, v, mode, spec, attr) {
            const n = Number(v) | 0;
            if (listValue && n < 0)
                reflectFail(formsE_BADVALUE);
            if (n === spec.get(el, reflectRaw(el, attr), mode))
                return;
            el.setAttribute(attr, String(n));
        },
        attr7(el, raw) {
            if (raw === null)
                return dflt;
            const n = variantInt(raw);
            return n === null || (listValue && n < 0) ? raw : n;
        },
    });
    const lengthText = (t, pixelsOnly) => {
        const m = /^\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)(%?)/.exec(t);
        if (!m)
            return null;
        const c = Math.min(Math.max(Math.trunc(Number(m[1]) * 100), -2147483648), 2147483647);
        if (m[2] && !pixelsOnly)
            return String(c / 100) + "%";
        return String(Math.trunc(c / 100) + 0);
    };
    const reflectLength = (emptyText, pixelsOnly) => ({
        get: (el, raw) => raw === null || lengthText(raw, pixelsOnly) === null ? "" : raw,
        norm(t, mode) {
            if (t === "")
                return emptyText === null && mode === 8 ? null : emptyText ?? "";
            const n = lengthText(t, pixelsOnly);
            return n === null ? t : n;
        },
        put(el, v, mode, spec, attr) {
            if (v === null) {
                el.removeAttribute(attr);
                return;
            }
            if (typeof v === "boolean" || v === undefined || (typeof v === "number" && isNaN(v)))
                reflectFail(formsE_INVALIDARG);
            const t = String(v);
            if (t === "" && emptyText === null) {
                el.removeAttribute(attr);
                return;
            }
            const n = t === "" ? emptyText : lengthText(t, pixelsOnly);
            if (n === null)
                reflectFail(formsE_INVALIDARG);
            el.setAttribute(attr, n);
        },
        attr7: (el, raw) => raw === null ? "" : raw,
    });
    const reflectText = url => ({
        get: (el, raw) => raw === null ? "" : url ? citeUrl(raw) : raw,
        put(el, v, mode, spec, attr) { el.setAttribute(attr, String(v)); },
    });
    const reflectDefault = (fallback, valid, number) => ({
        get: (el, raw) => raw === null ? (number ? fallback : "") : valid.test(raw) ? (number ? parseInt(raw, 10) : raw) : fallback,
        put(el, v, mode, spec, attr) { el.setAttribute(attr, String(v)); },
    });
    const REFLECT_ALIGN = ["left", "center", "right", "justify"], REFLECT_CLEAR = ["left", "right", "all", "none"];
    const REFLECT_VALIGN = ["top", "middle", "bottom", "baseline"];
    const reflectNamed = (attrName, spec) => ({ ...spec, attrName });
    const reflectMissing = specs => Object.fromEntries(Object.entries(specs).map(([name, spec]) => [name, { ...spec, missingOnly: true }]));
    const reflectLong = {
        get(el, raw) {
            const n = raw === null ? NaN : parseInt(raw, 10);
            return isNaN(n) ? 0 : n;
        },
        put(el, v, mode, spec, attr) { el.setAttribute(attr, String(Number(v) | 0)); },
    };
    const reflectVAlign = {
        get: (el, raw) => raw === null ? "" : REFLECT_VALIGN.includes(raw.toLowerCase()) ? raw.toLowerCase() : "top",
        put(el, v, mode, spec, attr) { el.setAttribute(attr, String(v)); },
    };
    const reflectSpan = {
        get(el, raw) {
            const n = raw === null ? NaN : parseInt(raw, 10);
            return n >= 1 && n <= 1000 ? n : 1;
        },
        put(el, v, mode, spec, attr) { el.setAttribute(attr, String(Number(v) | 0)); },
    };
    const reflectLengthValue = {
        get: (el, raw) => raw === null ? "" : lengthText(raw, false) ?? "",
        put(el, v, mode, spec, attr) { el.setAttribute(attr, String(v)); },
    };
    const REFLECT_LIST_TYPES = ["1", "a", "A", "i", "I", "disc", "circle", "square"];
    const REFLECT_PROPS = (() => {
        const compact = { compact: reflectBool("compact") }, nowrap = { noWrap: reflectBool("nowrap") };
        const type = { type: reflectList(REFLECT_LIST_TYPES, false) };
        const phrase = { cite: reflectText(true), dateTime: reflectText(false) };
        const block = { cite: reflectText(true), width: reflectText(false), clear: reflectList(REFLECT_CLEAR, true) };
        const heading = { align: reflectList(REFLECT_ALIGN, true), clear: reflectList(REFLECT_CLEAR, true) };
        const cell = { ch: reflectNamed("char", reflectText(false)), chOff: reflectNamed("charoff", reflectText(false)) };
        const section = { align: reflectList(["left", "center", "right"], true), vAlign: reflectVAlign };
        const frame = { border: reflectText(false), frameBorder: reflectText(false), frameSpacing: reflectText(false),
                        height: reflectText(false), width: reflectText(false), longDesc: reflectText(true),
                        marginHeight: reflectText(false), marginWidth: reflectText(false), noResize: reflectBool("noresize"),
                        scrolling: reflectText(false), getSVGDocument: { method: () => null },
                        allowTransparency: { ...reflectBool("allowtransparency"), maxMode: 8 } };
        return {
            ol: [0, { ...compact, ...type, start: reflectInt(1, false) }], ul: [0, { ...compact, ...type }], dl: [0, compact],
            dir: [0, { ...compact, ...type }], menu: [0, { ...compact, ...type }], li: [0, { ...type, value: reflectInt(0, true) }],
            dd: [0, nowrap], dt: [0, nowrap],
            div: [0, { align: reflectList(REFLECT_ALIGN, true), noWrap: reflectBool("nowrap") }],
            label: [0, { htmlFor: reflectNamed("for", reflectText(false)) }],
            input: [8, { maxLength: reflectDefault(2147483647, /^\s*[-+]?\d/, true), size: reflectDefault(20, /^\s*[-+]?\d/, true), readOnly: reflectBool("readonly") }],
            hr: [0, { align: reflectList(REFLECT_ALIGN, true), noShade: reflectBool("noshade"),
                      width: reflectLength("1", false), size: reflectLength(null, true) }],
            b: [9, phrase], q: [9, phrase], del: [9, phrase], ins: [9, phrase], center: [9, block], pre: [9, block],
            p: [9, heading], h1: [9, heading], h2: [9, heading], h3: [9, heading], h4: [9, heading], h5: [9, heading], h6: [9, heading],
            br: [9, { clear: reflectList(REFLECT_CLEAR, true) }],
            font: [8, { face: reflectText(false), size: reflectDefault("3", /^\s*[-+]?\d/, false) }],
            basefont: [9, { face: reflectText(false), size: reflectDefault(3, /^\s*[-+]?\d/, true) }],
            base: [9, { href: reflectText(true), target: reflectText(false) }],
            td: [8, { ...cell, colSpan: reflectSpan, rowSpan: reflectSpan, abbr: reflectText(false), axis: reflectText(false), headers: reflectText(false), scope: reflectText(false), width: reflectText(false) }],
            th: [8, { ...cell, colSpan: reflectSpan, rowSpan: reflectSpan, abbr: reflectText(false), axis: reflectText(false), headers: reflectText(false), scope: reflectText(false), width: reflectText(false) }],
            frameset: [8, { rows: reflectText(false), cols: reflectText(false) }],
            a: [9, { href: reflectText(true) }],
            table: [8, { cellPadding: reflectText(false) }],
            tr: [9, { ...cell, height: reflectText(false) }],
            col: [9, { ...cell, ...section, width: reflectLengthValue, span: reflectSpan }],
            colgroup: [9, { ...cell, ...section, width: reflectLengthValue, span: reflectSpan }],
            tbody: [9, { ...cell, ...section }], thead: [9, { ...cell, ...section }], tfoot: [9, { ...cell, ...section }],
            frame: [0, reflectMissing(frame)],
            iframe: [0, reflectMissing({ ...frame, align: reflectText(false), hspace: reflectLong, vspace: reflectLong })],
        };
    })();
    const reflectRaw = (el, attr) => {
        legacyReading++;
        try { return el.getAttribute(attr); }
        finally { legacyReading--; }
    };
    const reflectProtoSet = new WeakSet(), reflectProtos = new WeakMap(), reflectNames = new WeakMap();
    const reflectAttrs = new Map(), reflectHooked = new WeakMap();
    const reflectMode = el => Math.max(documentMode(el.ownerDocument || g.document), g.document ? documentMode(g.document) : 0);
    const reflectSpecs = el => {
        const tag = el && el.nodeType === 1 ? String(el.localName).toLowerCase() : "";
        if (!Object.prototype.hasOwnProperty.call(REFLECT_PROPS, tag) || (el.namespaceURI && el.namespaceURI !== "http://www.w3.org/1999/xhtml"))
            return null;
        let specs = reflectAttrs.get(tag);
        if (!specs) {
            specs = new Map();
            for (const [name, spec] of Object.entries(REFLECT_PROPS[tag][1]))
                if (!spec.method)
                    specs.set(spec.attrName || name.toLowerCase(), spec);
            reflectAttrs.set(tag, specs);
        }
        return specs;
    };
    const reflectHook = proto => {
        for (const op of ["setAttribute", "getAttribute", "hasAttribute", "removeAttribute"]) {
            let owner = proto;
            while (owner && (colorProtoSet.has(owner) || reflectProtoSet.has(owner) || !Object.prototype.hasOwnProperty.call(owner, op)))
                owner = Object.getPrototypeOf(owner);
            if (!owner || (reflectHooked.get(owner) || new Set()).has(op))
                continue;
            const d = Object.getOwnPropertyDescriptor(owner, op), prev = d.value;
            if (typeof prev !== "function")
                continue;
            reflectHooked.set(owner, new Set([...(reflectHooked.get(owner) || []), op]));
            let fn;
            if (op === "setAttribute")
                fn = function (name, v, ...rest) {
                    const specs = reflectSpecs(this), lower = String(name).toLowerCase(), spec = specs && specs.get(lower);
                    if (!spec)
                        return prev.call(this, name, v, ...rest);
                    if (!spec.norm || (v !== null && typeof v === "object"))
                        return prev.call(this, lower, v, ...rest);
                    const t = spec.norm(String(v), reflectMode(this));
                    if (t === null)
                        return void this.removeAttribute(lower);
                    return prev.call(this, lower, t, ...rest);
                };
            else if (op === "getAttribute")
                fn = function (name, ...rest) {
                    const specs = reflectSpecs(this), lower = String(name).toLowerCase(), spec = specs && specs.get(lower);
                    if (!spec)
                        return prev.call(this, name, ...rest);
                    if (!legacyReading) {
                        const mode = reflectMode(this);
                        if (mode < 8 && spec.attr7)
                            return spec.attr7(this, reflectRaw(this, lower));
                        if (mode === 8 && spec.attr8)
                            return spec.attr8(reflectRaw(this, lower));
                    }
                    return prev.call(this, lower, ...rest);
                };
            else
                fn = function (name, ...rest) {
                    const specs = reflectSpecs(this), lower = String(name).toLowerCase();
                    return prev.call(this, specs && specs.has(lower) ? lower : name, ...rest);
                };
            Object.defineProperty(owner, op, { configurable: d.configurable, enumerable: d.enumerable, writable: d.writable, value: fn });
            if (Object.prototype.hasOwnProperty.call(prev, "toString"))
                Object.defineProperty(fn, "toString", Object.getOwnPropertyDescriptor(prev, "toString"));
        }
    };
    const reflectInstall = (target, tag, mode) => {
        let names = reflectNames.get(target);
        if (!names)
            reflectNames.set(target, names = new Set());
        for (const [name, spec] of Object.entries(REFLECT_PROPS[tag][1])) {
            if (names.has(name) || ((spec.method || spec.missingOnly) && name in target) || mode > (spec.maxMode ?? 11))
                continue;
            names.add(name);
            if (spec.method) {
                Object.defineProperty(target, name, { configurable: true, writable: true, enumerable: true,
                    value: { [name]() { return spec.method(this); } }[name] });
                continue;
            }
            const attr = spec.attrName || name.toLowerCase();
            Object.defineProperty(target, name, { configurable: true, enumerable: true,
                get() { return spec.get(this, reflectRaw(this, attr), reflectMode(this)); },
                set(v) {
                    try {
                        spec.put(this, v, reflectMode(this), spec, attr);
                    } catch (e) {
                        if (!browserPage)
                            throw e;
                        this.setAttribute(attr, String(v));
                    }
                } });
        }
    };
    let plainElement = null;
    /* the elements of a page are made before the window has its HTMLElement */
    const isPlainElement = proto => {
        if (!plainElement)
            plainElement = Object.getPrototypeOf(__lntParseHTML("<!DOCTYPE html><html><body><section></section></body></html>").document.querySelector("section"));
        return proto === plainElement;
    };
    const reflectShared = proto => proto !== (g.HTMLElement && g.HTMLElement.prototype) && !(browserPage && isPlainElement(proto)) && Object.prototype.hasOwnProperty.call(proto, "constructor")
        && !!proto.constructor && proto.constructor.prototype === proto;
    const reflectElement = el => {
        const specs = reflectSpecs(el);
        if (!specs)
            return el;
        const tag = String(el.localName).toLowerCase();
        const mode = reflectMode(el);
        if (mode < REFLECT_PROPS[tag][0])
            return el;
        const base = Object.getPrototypeOf(el);
        if (!base || reflectProtoSet.has(base))
            return el;
        reflectHook(base);
        if (reflectShared(base)) {
            reflectInstall(base, tag, mode);
            return el;
        }
        let byTag = reflectProtos.get(base);
        if (!byTag)
            reflectProtos.set(base, byTag = new Map());
        let proto = byTag.get(tag + ":" + mode);
        if (!proto) {
            byTag.set(tag + ":" + mode, proto = Object.create(base));
            reflectInstall(proto, tag, mode);
            reflectProtoSet.add(proto);
        }
        Object.setPrototypeOf(el, proto);
        return el;
    };
    const colorBridge = (attr, keepNull) => value(function () {
        const raw = rawColorAttr(this, attr);
        return typed(8, raw === null ? null : readColor(this, raw));
    }, function (v) {
        if (keepNull && (v === null || v === undefined))
            return;
        const text = v === "" ? null : putColor(v);
        if (text === null)
            this.removeAttribute(attr);
        else
            this.setAttribute(attr, text);
    });
    const styleExposed = (mode, current) => ["zIndex", "z-index", "float"].concat(
        current || mode >= 10 ? ["filter"] : [],
        current && mode >= 9 ? ["removeAttribute"] : [],
        !current ? ["setProperty", "removeProperty"] : [],
        mode >= 9 ? ["background-clip", "msTransform"] : [],
        mode >= 10 ? ["msTransition", "transform", "transition"] : []);
    let legacyToStringDone = false, legacyToStringBusy = 0;
    const legacyToStringMode = () => !legacyToStringBusy && !documentModeBusy && !!g.document && documentMode(g.document) < 9;
    const legacyHostObject = o => {
        if (o === null || (typeof o !== "object" && typeof o !== "function") || o === Object.prototype)
            return false;
        legacyToStringBusy++;
        try { return o === g || o.nodeType > 0 || (!!g.document && o === g.document.implementation) || !!g.__lntInterfaces(o) || methodViewSet.has(o); }
        catch (e) { return false; }
        finally { legacyToStringBusy--; }
    };
    const legacyHostString = { toString() {
        if (this === null || this === undefined)
            throw scriptError(g.TypeError, 0x138f);
        return this === g ? "[object Window]" : "[object]";
    } }.toString;
    const ownedValueSetters = new WeakSet();
    const installInputValue = () => {
        let owner = document.createElement("input");
        while (owner && !Object.prototype.hasOwnProperty.call(owner, "value"))
            owner = Object.getPrototypeOf(owner);
        const desc = owner && Object.getOwnPropertyDescriptor(owner, "value");
        if (!desc || !desc.get || !desc.set || ownedValueSetters.has(desc.set))
            return;
        const set = Object.getOwnPropertyDescriptor({ set value(v) { setOwnValue(this, v); } }, "value").set;
        ownedValueSetters.add(set);
        Object.defineProperty(owner, "value", { configurable: true, enumerable: desc.enumerable, get: desc.get, set });
    };
    const parsedDocs = new WeakSet();
    /* Reads only what XML forbids: an unknown entity is not an error here */
    const xmlWellFormed = text => {
        let i = 0;
        const n = text.length, open = [], space = " \t\r\n\uFEFF", nameStart = "[^\\s<>\\/=!?\"'&%#;()\\[\\],+*.0-9.\\-]", nameChar = "[^\\s<>\\/=!?\"'&%#;()\\[\\],+*.]*";
        const skipSpace = () => { while (i < n && space.includes(text[i])) i++; };
        const readName = () => { const m = new RegExp("^" + nameStart + nameChar).exec(text.slice(i)); if (!m) return ""; i += m[0].length; return m[0]; };
        const readTo = end => { const j = text.indexOf(end, i); if (j < 0) return false; i = j + end.length; return true; };
        const declaration = () => {
            if (text.startsWith("<!--", i)) {
                const end = text.indexOf("-->", i + 4);
                if (end < 0 || text.slice(i + 4, end).includes("--")) return false;
                i = end + 3;
                return true;
            }
            if (text.startsWith("<![CDATA[", i)) return readTo("]]>");
            if (!text.startsWith("<!DOCTYPE", i) || !space.includes(text[i + 9])) return false;
            let depth = 0, quote = "";
            for (i += 9; i < n; i++) {
                const c = text[i];
                if (quote) { if (c === quote) quote = ""; }
                else if (c === "\"" || c === "'") quote = c;
                else if (c === "[") depth++;
                else if (c === "]") { if (depth-- <= 0) return false; }
                else if (c === ">" && !depth) { i++; return true; }
            }
            return false;
        };
        const outside = allowType => {
            for (;;) {
                skipSpace();
                if (text.startsWith("<?", i)) { if (readTo("?>")) continue; return false; }
                if (text.startsWith("<!", i) && (allowType || !text.startsWith("<!DOCTYPE", i))) { if (declaration()) continue; return false; }
                return true;
            }
        };
        if (!outside(true) || text[i] !== "<") return false;
        for (;;) {
            if (text.startsWith("<?", i)) { if (!readTo("?>")) return false; }
            else if (text.startsWith("<!", i)) { if (!declaration()) return false; }
            else if (text.startsWith("</", i)) {
                i += 2;
                const closing = readName();
                if (!closing || open.pop() !== closing) return false;
                skipSpace();
                if (text[i++] !== ">") return false;
                if (!open.length) break;
            } else if (text[i] === "<") {
                i++;
                const tag = readName(), attributes = new Set();
                if (!tag) return false;
                for (;;) {
                    skipSpace();
                    if (text.startsWith("/>", i)) {
                        /* an element that closes as it opens: the root when nothing is open */
                        i += 2;
                        if (!open.length)
                            return outside(false) && i >= n;
                        break;
                    }
                    if (text[i] === ">") { i++; open.push(tag); break; }
                    const attribute = readName();
                    /* an attribute comes once in a tag */
                    if (!attribute || attributes.has(attribute)) return false;
                    attributes.add(attribute);
                    skipSpace();
                    if (text[i++] !== "=") return false;
                    skipSpace();
                    const quote = text[i++];
                    if (quote !== "\"" && quote !== "'") return false;
                    const end = text.indexOf(quote, i);
                    if (end < 0) return false;
                    i = end + 1;
                }
            } else if (text[i] === "&") {
                const entity = new RegExp("^&(?:#[0-9]+|#x[0-9A-Fa-f]+|" + nameStart + nameChar + ");").exec(text.slice(i));
                if (!entity) return false;
                i += entity[0].length;
            } else i++;
            if (i >= n) return false;
        }
        return outside(false) && i >= n;
    };
    /* The types Windows 11 names (DocumentXmlMime) */
    const PARSE_TYPES = new Set(["text/html", "text/xml", "application/xml", "application/xhtml+xml", "image/svg+xml"]);
    const wholePage = source => {
        const tags = source.replace(/<!--[\s\S]*?-->/g, "");
        if (/<html[\s>]/i.test(tags))
            return source;
        const type = /^\s*(?:<!--[\s\S]*?-->\s*)*<!DOCTYPE[^>]*>/i.exec(source), start = type ? type[0] : "", rest = source.slice(start.length);
        return start + (/<(?:head|body|frameset)[\s>]/i.test(tags) ? "<html>" + rest + "</html>" : "<html><head></head><body>" + rest + "</body></html>");
    };
    const installParsedDocToString = () => {
        const P = g.DOMParser && g.DOMParser.prototype;
        const desc = P && Object.getOwnPropertyDescriptor(P, "parseFromString");
        if (!desc || typeof desc.value !== "function" || parsedDocs.has(desc.value))
            return;
        const parse = desc.value;
        const wrapped = function parseFromString(text, type) {
            const rest = Array.prototype.slice.call(arguments, 2);
            const fail = (Kind, message, number) => {
                const error = new Kind(message);
                errorNumbers.set(error, number | 0);
                return error;
            };
            /* the number of arguments comes first, then the parser, then the values (Windows 11, the mode 11) */
            if (arguments.length < 2)
                throw fail(g.TypeError, "Argument not optional", 0x8000ffff);
            if (this === null || this === undefined || !Object.prototype.isPrototypeOf.call(P, this))
                throw fail(g.TypeError, "Invalid calling object", 0x8000ffff);
            /* The reader keeps an HTML text as spelled, where IE puts html and body around it */
            const mime = String(type).toLowerCase(), source = typeof text === "string" ? text : String(text);
            if (!PARSE_TYPES.has(mime))
                throw fail(g.Error, "Invalid argument.", 0x80070057);
            if (mime !== "text/html" && source !== "" && !xmlWellFormed(source))
                throw newDomException(12);
            const doc = parse.call(this, mime === "text/html" ? wholePage(source) : source, mime, ...rest);
            if (doc && mime === "text/html" && ![...doc.documentElement.children].some(e => e.localName === "frameset"))
                doc.body;
            if (doc && typeof doc === "object" && mime !== "text/html") {
                const mode = documentMode(g.document), name = mode < 11 ? "Document" : "XMLDocument";

                xmlMime.set(doc, mime === "application/xhtml+xml" ? "XHTML Document" : mime === "image/svg+xml" ? "SVG Document" : "XML Document");
                if (mode < 11)
                    Object.setPrototypeOf(doc, g.Document.prototype);
                Object.defineProperty(doc, "toString", { configurable: true, writable: true, value: function toString() { return "[object " + name + "]"; } });
                Object.defineProperty(doc, Symbol.toStringTag, { configurable: true, value: name });
                /* the document is made, and each element has the namespace it declares, none without one */
                try { Object.defineProperty(doc, "readyState", { configurable: true, enumerable: true, get: () => mode >= 11 ? "complete" : "uninitialized" }); } catch (e) {}
                const declare = (el, inherited) => {
                    const own = el.getAttribute("xmlns");
                    const uri = own === null || own === undefined ? inherited : own === "" ? null : String(own);
                    Object.defineProperty(el, "namespaceURI", { configurable: true, enumerable: true, get: () => uri });
                    for (const child of el.children)
                        declare(child, uri);
                };
                if (doc.documentElement)
                    declare(doc.documentElement, null);
            }
            return doc;
        };
        parsedDocs.add(wrapped);
        Object.defineProperty(P, "parseFromString", { configurable: true, writable: true, enumerable: desc.enumerable, value: wrapped });
        /* a node imported or adopted from such a document keeps the name it was written with */
        for (let layer = document, seen = new Set(); layer && !seen.has(layer); layer = getProto(layer)) {
            seen.add(layer);
            for (const name of ["importNode", "adoptNode"]) {
                const own = getOwnDesc(layer, name);
                if (!own || typeof own.value !== "function" || own.value.__lntXmlNames)
                    continue;
                const plain = own.value;
                const copy = { [name](node, deep) {
                    const written = !!node && node.nodeType === 1 && xmlMime.has(node.ownerDocument);
                    const result = plain.call(this, node, deep);
                    if (written)
                        for (const el of [result, ...result.querySelectorAll("*")])
                            for (const key of ["tagName", "nodeName"])
                                defineProp(el, key, { configurable: true, enumerable: true, get() { return el.localName; } });
                    return result;
                } }[name];
                defineProp(copy, "__lntXmlNames", { value: true });
                defineProp(layer, name, { configurable: true, writable: true, enumerable: own.enumerable, value: copy });
            }
        }
    };
    const installLegacyToString = document => {
        if (legacyToStringDone)
            return;
        legacyToStringDone = true;
        const objectToString = Object.prototype.toString;
        const callForm = { toString() { return legacyToStringMode() && (this === null || this === undefined || legacyHostObject(this)) ? "[object Object]" : objectToString.call(this); } }.toString;
        Object.defineProperty(Object.prototype, "toString", { configurable: true, enumerable: false,
            get() { return this !== Object.prototype && legacyToStringMode() && legacyHostObject(this) && !methodViewSet.has(this) ? legacyHostString : callForm; },
            set(v) { Object.defineProperty(this, "toString", { configurable: true, enumerable: this !== Object.prototype, writable: true, value: v }); } });
        const arrayToString = Array.prototype.toString;
        Object.defineProperty(Array.prototype, "toString", { configurable: true, enumerable: false, writable: true,
            value: { toString() {
                if (!legacyToStringMode() || !legacyHostObject(this))
                    return arrayToString.call(this);
                /* a host node is not an Array object there: "Array object expected" */
                if (this.nodeType > 0)
                    throw scriptError(g.TypeError, 0x13a7);
                return "[object]";
            } }.toString });
        const seen = new Set(), serializers = new Set();
        let serializing = 0;
        const nodes = [document.createElement("div"), document.createElement("a"), document.createElement("area"), document.createTextNode(""),
                       document.createAttribute("x"), document, document.createDocumentFragment(), document.createComment(""),
                       ...["script", "style", "textarea", "title"].map(t => document.createElement(t))];
        for (const node of nodes)
            for (let q = Object.getPrototypeOf(node); q && q !== Object.prototype; q = Object.getPrototypeOf(q)) {
                const d = Object.getOwnPropertyDescriptor(q, "toString");
                if (seen.has(q) || !d || typeof d.value !== "function")
                    continue;
                seen.add(q);
                const base = d.value;
                Object.defineProperty(q, "toString", { configurable: d.configurable, enumerable: d.enumerable, writable: d.writable,
                    value: { toString() {
                        if (serializing || !legacyToStringMode() || this === q || this.nodeType === 3)
                            return base.call(this);
                        const local = this.nodeType === 1 ? String(this.localName).toLowerCase() : "";
                        if (local === "a" || local === "area")
                            return this.hasAttribute("href") ? String(this.href) : typeof this.href === "string" ? this.href : "";
                        return "[object]";
                    } }.toString });
            }
        for (const node of nodes)
            for (let q = Object.getPrototypeOf(node); q && q !== Object.prototype; q = Object.getPrototypeOf(q))
                for (const name of ["outerHTML", "innerHTML"]) {
                    const d = Object.getOwnPropertyDescriptor(q, name);
                    if (!d || typeof d.get !== "function" || serializers.has(d.get) || !d.configurable)
                        continue;
                    const read = d.get;
                    const get = { get [name]() { serializing++; try { return read.call(this); } finally { serializing--; } } };
                    const wrapped = Object.getOwnPropertyDescriptor(get, name).get;
                    serializers.add(wrapped);
                    Object.defineProperty(q, name, { configurable: true, enumerable: d.enumerable, get: wrapped, set: d.set });
                }
        const perf = g.performance;
        for (const o of perf ? [perf, perf.navigation, perf.timing] : []) {
            const d = o && Object.getOwnPropertyDescriptor(o, "toString");
            if (!d || typeof d.value !== "function")
                continue;
            const base = d.value;
            Object.defineProperty(o, "toString", { configurable: d.configurable, enumerable: d.enumerable, writable: d.writable,
                value: { toString() { return legacyToStringMode() ? "[object]" : base.call(this); } }.toString });
        }
    };
    /* Below mode 9 a method of the page is a host object, not a function (Windows 11, modes 5, 7 and 8) */
    const methodViews = new WeakMap(), methodBase = Object.create(null);
    const nativeText = name => "\nfunction " + name + "() {\n    [native code]\n}\n";
    const dispatchFunction = (target, name, fn) => {
        const native = name === "call" ? functionCall : functionApply;
        const f = { [name](...args) {
            if (this !== target)
                throw scriptError(g.TypeError, 0x1b6);
            /* The errors of Windows 11 in modes 5, 7 and 8 for a call without an object and for a wrong argument array */
            if (args.length === 0 || args[0] === null || args[0] === undefined || (name === "apply" && typeof args[1] === "string"))
                throw scriptError(g.TypeError, 0xa0005);
            const array = args[1];
            if (name === "apply" && array !== null && array !== undefined && typeof array === "object" &&
                !Array.isArray(array) && objectTag.call(array) !== "[object Arguments]" && !g.__lntInterfaces(array))
                throw scriptError(g.TypeError, 0x1ae);
            try {
                /* the object comes as it was given, the window too: the method refuses it */
                return native.call(fn, ...args);
            } catch (e) {
                /* apply on an object the method refuses hands undefined back; call throws */
                if (name === "apply" && e !== null && e !== undefined && e.number === (0x800a0005 | 0))
                    return undefined;
                throw e;
            }
        } }[name];
        for (const own of ["length", "name", "prototype"])
            delete f[own];
        setProto(f, methodBase);
        defineProp(f, toPrimitiveKey, { value: () => nativeText(name) });
        N.hostMethod(f);
        methodViewSet.add(f);
        return f;
    };
    const boundViews = new WeakMap();
    /* Only these singletons keep their object when a method is called without one; the other objects share one view */
    const boundOwners = new WeakSet(), lastOwners = new WeakMap();
    /* Methods of the language's prototypes stay functions: the arrays of the reader use them */
    const languageLayers = new WeakSet(Array.from(languageGlobals, name => g[name])
        .filter(value => typeof value === "function" && value.prototype && typeof value.prototype === "object").map(value => value.prototype));
    const hostMethod = (fn, owner, dispatch = true) => {
        if (!legacyToStringMode())
            return fn;
        const bound = owner !== undefined && boundOwners.has(owner);
        if (!bound && owner !== undefined && lastOwners.get(fn) !== owner)
            lastOwners.set(fn, owner);
        const views = bound ? boundViews.get(owner) : methodViews;
        const known = views && views.get(fn);
        if (known)
            return known;
        /* the target is a bound function: callable and a constructor, with no own property a Proxy must report */
        const view = new Proxy(fn.bind(undefined), {
            /* read from an object, the method is that object's: called without an object it runs on it */
            apply: (t, self, args) => functionApply.call(fn, self !== undefined && self !== g ? self : bound ? owner : lastOwners.get(fn) ?? self, args),
            has: (t, k) => dispatch && (k === "call" || k === "apply"),
            get: (t, k) => !dispatch ? k === toPrimitiveKey ? () => nativeText(fn.name) : undefined
                                     : k === "call" || k === "apply" ? dispatchFunction(view, k, fn) : k === toPrimitiveKey ? () => nativeText(fn.name) : undefined,
            getOwnPropertyDescriptor: () => undefined,
            getPrototypeOf: () => methodBase,
            ownKeys: () => [],
            construct: (t, args, nt) => reflectConstruct(fn, args, nt),
        });
        N.hostMethod(view);
        methodViewSet.add(view);
        if (bound) {
            if (!boundViews.has(owner))
                boundViews.set(owner, new Map());
            boundViews.get(owner).set(fn, view);
        } else
            methodViews.set(fn, view);
        return view;
    };
    const methodLayers = new WeakSet();
    const hostMethodProp = (owner, name, dispatch = true) => {
        const d = getOwnDesc(owner, name);
        if (!d || !("value" in d) || typeof d.value !== "function" || !d.configurable || nativeSources.has(d.value))
            return;
        const get = function () { return hostMethod(d.value, this !== null && this !== undefined && typeof this === "object" ? this : undefined, dispatch); };
        defineProp(get, "__lntHostMethod", { value: d.value });
        defineProp(owner, name, { configurable: true, enumerable: d.enumerable, get,
            set(v) { defineProp(this, name, { configurable: true, enumerable: true, writable: true, value: v }); } });
    };
    const hostMethodLayer = layer => {
        if (!layer || methodLayers.has(layer) || languageLayers.has(layer))
            return;
        methodLayers.add(layer);
        for (const name of ownNames(layer))
            if (name !== "constructor" && !name.startsWith("__"))
                hostMethodProp(layer, name);
    };
    const hostMethodChain = object => {
        for (let layer = getProto(object); layer && layer !== Object.prototype; layer = getProto(layer))
            hostMethodLayer(layer);
    };
    const installHostMethods = () => {
        hostMethodWanted = true;
        const singletons = [document, navigator, location, history, screen, document.implementation, performance,
                            g.localStorage, g.sessionStorage];
        for (const o of singletons)
            if (o !== null && o !== undefined && typeof o === "object")
                boundOwners.add(o), hostMethodLayer(o), hostMethodChain(o);
        boundOwners.add(g);
        hostMethodChain(g);
        for (const name of ownNames(g))
            if (!languageGlobals.has(name) && /^[a-z]/.test(name))
                /* a function of the window has no call and no apply there (Windows 11: window.setTimeout) */
                hostMethodProp(g, name, false);
        const samples = [g.XMLHttpRequest && g.XMLHttpRequest.prototype, g.XDomainRequest && g.XDomainRequest.prototype,
                         document.getElementsByTagName("*"), document.body && document.body.childNodes, document.all,
                         document.styleSheets, document.namespaces, document.selection,
                         document.createEventObject && document.createEventObject(),
                         document.body && document.body.createTextRange && document.body.createTextRange()];
        for (const o of samples)
            if (o !== null && o !== undefined && typeof o === "object")
                hostMethodChain(o);
        for (const o of [document.createTextNode(""), document.createComment(""), document.createAttribute("x"),
                         document.createDocumentFragment(), document.doctype])
            if (o !== null && o !== undefined && typeof o === "object")
                hostMethodChain(o);
        for (const name of ownNames(g))
            if (!languageGlobals.has(name) && name !== "Enumerator" && name !== "VBArray" && /^[A-Z]/.test(name) &&
                typeof engineClass(name) === "function" && engineClass(name).prototype && typeof engineClass(name).prototype === "object")
                hostMethodLayer(g[name].prototype), hostMethodChain(g[name].prototype);
        for (const el of document.querySelectorAll("*"))
            hostMethodChain(el);
    };
    /* the prototype layers of a tag are made with its first element: their methods follow the same rule */
    let hostMethodWanted = false;
    const hostMethodElement = el => {
        if (hostMethodWanted && el && el.nodeType === 1)
            hostMethodChain(el);
    };
    /* The versions Windows 11 answers true from the given mode on; "" is no version */
    const HAS_FEATURE = { core: [["", 9], ["1.0", 9], ["2.0", 9]], xml: [["", 9], ["1.0", 9], ["2.0", 9]],
                          html: [["", 5], ["1.0", 5], ["2.0", 9]], xhtml: [["", 9], ["1.0", 9], ["2.0", 9]],
                          views: [["", 9], ["2.0", 9]], events: [["", 9], ["2.0", 9], ["3.0", 9]], uievents: [["", 9], ["3.0", 9]],
                          mouseevents: [["", 9], ["2.0", 9], ["3.0", 9]], htmlevents: [["", 9], ["2.0", 9], ["3.0", 9]],
                          mutationevents: [["", 9], ["2.0", 9], ["3.0", 9]], range: [["", 9], ["2.0", 9]],
                          traversal: [["", 9], ["2.0", 9]], css2: [["", 11], ["2.0", 11]] };
    const installHasFeature = () => {
        const implementation = g.document && g.document.implementation;
        if (!implementation)
            return;
        const hasFeature = { hasFeature(feature, version) {
            const versions = HAS_FEATURE[String(feature).toLowerCase()], asked = version === null || version === undefined ? "" : String(version);
            return !!versions && versions.some(([known, since]) => asked === known && documentMode(g.document) >= since);
        } }.hasFeature;
        /* a built-in function: no own length or name, and the text of a native function */
        delete hasFeature.length;
        delete hasFeature.name;
        defineProp(hasFeature, "toString", { configurable: true, writable: true, value: function () { return nativeText("hasFeature"); } });
        defineProp(implementation, "hasFeature", { configurable: true, writable: true, enumerable: true, value: hasFeature });
    };
    const styleViews = new WeakMap(), styleInners = new WeakMap();
    const STYLE_HIDDEN = { 8: ["setProperty", "removeProperty"] };
    const styleNumber = (k, v) => (k === "zIndex" || k === "z-index") && typeof v === "string" && /^-?\d+$/.test(v) ? +v : v;
    /* The names a page reads in place of the ones the declarations are kept under */
    const styleAlias = (mode, k) => {
        if (typeof k !== "string" || mode < 9)
            return k;
        const m = mode >= 10 ? /^ms(Transform|Transition|Animation|Perspective|BackfaceVisibility)(.*)$/.exec(k) : null;
        return k === "cssFloat" ? "float" : m ? m[1][0].toLowerCase() + m[1].slice(1) + m[2] : k;
    };
    const styleSetter = k => {
        for (const name of ["MSStyleCSSProperties", "MSCSSProperties", "CSSStyleDeclaration"]) {
            const ctor = ownClass(name);
            const d = typeof ctor === "function" && ctor.prototype ? Object.getOwnPropertyDescriptor(ctor.prototype, k) : null;
            if (d)
                return typeof d.set === "function" && !["length", "parentRule", "cssText"].includes(k);
        }
        return false;
    };
    const cssPropertyName = name => {
        const css = String(name).toLowerCase(), camel = css === "float" ? "cssFloat" : css.replace(/^-ms-/, "ms-").replace(/-([a-z])/g, (m, c) => c.toUpperCase());
        return styleSetter(camel) ? styleAlias(documentMode(g.document), camel).replace(/[A-Z]/g, c => "-" + c.toLowerCase()).replace(/^ms-/, "-ms-") : null;
    };
    /* linkedom's style is a Map, whose clear method hides the property of that name */
    const clearOf = inner => (/(?:^|;)\s*clear\s*:\s*([^;]*)/i.exec(String(inner.cssText || "")) || ["", ""])[1].trim();
    const STYLE_METHODS = {
        getPropertyValue(inner, name) {
            const css = cssPropertyName(name);
            return css === null ? "" : css === "clear" ? clearOf(inner) : String(inner.getPropertyValue(css) ?? "");
        },
        setProperty(inner, name, value, ...priority) {
            const css = cssPropertyName(name), named = !priority.length || priority[0] === "" || String(priority[0]).toLowerCase() === "important";
            if (css !== null && named)
                if (value === null || value === undefined || value === "" || styleBridge.valid(css, value))
                    inner.setProperty(css, value === null || value === undefined ? "" : String(value));
        },
        removeProperty(inner, name) {
            const css = cssPropertyName(name), old = css === null ? "" : css === "clear" ? clearOf(inner) : String(inner.getPropertyValue(css) ?? "");
            if (old !== "")
                inner.removeProperty(css);
            return old;
        },
    };
    const styleProperty = (inner, k) => {
        if (k in inner)
            return true;
        const proto = typeof engineClass("CSSStyleDeclaration") === "function" ? engineClass("CSSStyleDeclaration").prototype : null;
        const d = proto && Object.getOwnPropertyDescriptor(proto, k);
        return !!d && typeof d.set === "function";
    };
    const styleView = (inner, iface = null) => {
        if (inner === null || typeof inner !== "object")
            return inner;
        let view = styleViews.get(inner);
        if (view)
            return view;
        const bound = new Map();
        const mode = () => documentMode(g.document);
        const hidden = k => mode() < 9 && STYLE_HIDDEN[8].includes(k);
        const current = iface === "MSCurrentStyleCSSProperties";
        const read = k => {
            if (k === "toString" && mode() < 9)
                return legacyHostString;
            if (!current && mode() >= 9 && Object.prototype.hasOwnProperty.call(STYLE_METHODS, k)) {
                if (!bound.has(k))
                    bound.set(k, { [k](...args) { return STYLE_METHODS[k](inner, ...args); } }[k]);
                return bound.get(k);
            }
            k = styleAlias(mode(), k);
            let v = k === "clear" ? clearOf(inner) || (current ? undefined : "") : Reflect.get(inner, k, inner);
            if (v === undefined && current && typeof k === "string" && (mode() < 9 || styleSetter(k))) {
                v = styleBridge(inner, "IHTMLCurrentStyle", k, 1, []);
                return v === styleBridge.NONE ? undefined : (v !== null && typeof v === "object" && "__lntVt" in v ? v.v : v) ?? "";
            }
            if (typeof v !== "function")
                return styleNumber(k, v);
            if (!bound.has(k))
                bound.set(k, v.bind(inner));
            return bound.get(k);
        };
        const ownName = k => typeof k === "string" && !hidden(k) && k in inner && (mode() < 9 || k.includes("-") || k === "float");
        view = new Proxy({}, {
            get: (t, k) => k === Symbol.for("lnt.styleInner") ? inner
                : k === Symbol.toStringTag && iface && mode() >= 9 ? iface
                : k === "toString" && iface && mode() >= 9 ? Object.assign(() => "[object " + iface + "]", { __lntStyleTag: true })
                : Object.prototype.hasOwnProperty.call(t, k) ? Reflect.get(t, k) : read(k),
            set: (t, k, v) => {
                const own = Object.getOwnPropertyDescriptor(t, k);
                if (current && mode() >= 9 && (k in inner || styleSetter(k)))
                    throw newDomException(7);
                k = styleAlias(mode(), k);
                if (own && "value" in own)
                    t[k] = v;
                else if (k === "clear")
                    v === "" || v === null ? inner.removeProperty(k) : inner.setProperty(k, String(v));
                else if ((k === "clip" && mode() >= 9) || (k === "cssText" && mode() < 8))
                    styleBridge(inner, "IHTMLStyle", k, 2, [v]);
                else if (mode() >= 9 && typeof k === "string" && !k.includes("-") && !styleProperty(inner, k))
                    /* removeAttribute leaves the page's own member of a style and answers false (documentmode "style attribute") */
                    Object.defineProperty(t, k, { configurable: true, enumerable: true, writable: true, value: v });
                else
                    Reflect.set(inner, k, v);
                return true;
            },
            has: (t, k) => k in t || (!hidden(k) && k in inner),
            getOwnPropertyDescriptor: (t, k) => Object.prototype.hasOwnProperty.call(t, k) ? Reflect.getOwnPropertyDescriptor(t, k)
                : ownName(k) ? { configurable: true, enumerable: true, writable: true, value: read(k) } : undefined,
            ownKeys: t => Reflect.ownKeys(t),
            getPrototypeOf: () => {
                const ctor = iface && mode() >= 9 && ownClass(iface);
                return typeof ctor === "function" && ctor.prototype && typeof ctor.prototype === "object" ? ctor.prototype : Object.getPrototypeOf(inner);
            },
        });
        styleViews.set(inner, view);
        styleInners.set(view, inner);
        return view;
    };
    const DOCUMENT_COLORS = [["bgColor", "bgColor"], ["fgColor", "text"], ["linkColor", "link", "#0000ff"], ["alinkColor", "aLink"], ["vlinkColor", "vLink"]];
    const SELECT_INDEXES_AHEAD = 64, selectIndexCounts = new WeakMap();
    const extendSelectIndexes = (el, count) => {
        for (let i = selectIndexCounts.get(el) ?? 0; i < count; i++)
            Object.defineProperty(el, String(i), { configurable: true, enumerable: false, get() {
                const options = this.querySelectorAll("option");
                extendSelectIndexes(this, Math.min(i, options.length) + SELECT_INDEXES_AHEAD);
                return options[i] ?? null;
            } });
        selectIndexCounts.set(el, Math.max(count, selectIndexCounts.get(el) ?? 0));
    };
    const selectIndexes = el => {
        if (el && el.nodeType === 1 && String(el.localName).toLowerCase() === "select")
            extendSelectIndexes(el, el.querySelectorAll("option").length + SELECT_INDEXES_AHEAD);
        return el;
    };
    const formIndexStore = new WeakMap(), formIndexGetters = new WeakSet();
    const formIndexes = (form, count) => {
        let store = formIndexStore.get(form);
        if (!store)
            formIndexStore.set(form, store = {});
        for (let i = 0; i < count; i++) {
            const key = String(i), d = Object.getOwnPropertyDescriptor(form, key);
            if (d && (formIndexGetters.has(d.get) || !d.configurable))
                continue;
            if (d && "value" in d)
                store[key] = d.value;
            const get = function () { const control = formControls(this)[i]; return control !== undefined ? control : store[key]; };
            formIndexGetters.add(get);
            Object.defineProperty(form, key, { configurable: true, enumerable: false, get, set(v) { store[key] = v; } });
        }
    };
    const formElement = el => {
        if (!el || el.nodeType !== 1 || String(el.localName).toLowerCase() !== "form")
            return el;
        if (!Object.prototype.hasOwnProperty.call(el, "length"))
            Object.defineProperty(el, "length", { configurable: true, enumerable: false, get() {
                const count = formControls(this).length;
                formIndexes(this, count);
                return count;
            } });
        formIndexes(el, formControls(el).length);
        return el;
    };
    const modalDialogs = new WeakSet(), customStates = new WeakMap();
    /* what the user or a script put into the fields of browser pages */
    const fieldTexts = new WeakMap(), fieldTicks = new WeakMap();
    const foldedAway = el => {
        const owner = el.parentNode;
        return !!owner && owner.localName === "details" && !owner.hasAttribute("open") && owner.children.find(child => child.localName === "summary") !== el;
    };
    /* the tags of browser pages that have no class of their own in the DOM library */
    const TAG_CLASSES = { form: "Form", table: "Table", caption: "TableCaption", thead: "TableSection", tbody: "TableSection", tfoot: "TableSection",
                          tr: "TableRow", td: "TableCell", th: "TableCell", col: "TableCol", colgroup: "TableCol", fieldset: "FieldSet", legend: "Legend",
                          optgroup: "OptGroup", datalist: "DataList", output: "Output", label: "Label", dialog: "Dialog", details: "Details",
                          progress: "Progress", meter: "Meter", video: "Video", audio: "Audio", track: "Track", map: "Map", area: "Area", object: "Object",
                          embed: "Embed", div: "Div", span: "Span", p: "Paragraph", ul: "UList", ol: "OList", li: "LI", dl: "DList", hr: "HR", br: "BR",
                          pre: "Pre", blockquote: "Quote", q: "Quote", time: "Time", picture: "Picture", h1: "Heading", h2: "Heading", h3: "Heading",
                          h4: "Heading", h5: "Heading", h6: "Heading" };
    const tagClasses = new Map();
    const tagClass = kind => {
        if (!tagClasses.has(kind)) {
            const Parent = kind === "Video" || kind === "Audio" ? tagClass("Media") : plainElement.constructor, name = "HTML" + kind + "Element";
            const Kind = { [name]: class extends Parent {} }[name];
            Object.defineProperty(Kind.prototype, Symbol.toStringTag, { configurable: true, value: name });
            tagClasses.set(kind, Kind);
        }
        return tagClasses.get(kind);
    };
    const classElement = el => {
        const kind = browserPage && el && el.nodeType === 1 && Object.hasOwn(TAG_CLASSES, el.localName) ? TAG_CLASSES[el.localName] : null;
        if (kind && (!el.namespaceURI || el.namespaceURI === "http://www.w3.org/1999/xhtml") && isPlainElement(Object.getPrototypeOf(el)))
            Object.setPrototypeOf(el, tagClass(kind).prototype);
        return el;
    };
    const installTagClasses = define => {
        for (const [tag, kind] of Object.entries(TAG_CLASSES))
            if (Object.getPrototypeOf(document.createElement(tag)) !== plainElement && document.createElement(tag) instanceof tagClass(kind))
                define("HTML" + kind + "Element", tagClass(kind));
        define("HTMLMediaElement", tagClass("Media"));
    };
    const elementFixups = [classElement, reflectElement, colorElement];
    const fixupElement = el => {
        for (const fix of elementFixups)
            el = fix(el) || el;
        return formElement(el);
    };
    const fixupTree = root => {
        for (const r of [root, root && root.content])
            if (r && pageFunction(r.querySelectorAll))
                for (const el of [...r.querySelectorAll("*")])
                    fixupElement(el);
    };
    const pageLinkColor = el => {
        const body = el && el.ownerDocument && el.ownerDocument.body, link = body && pageFunction(body.getAttribute) ? body.getAttribute("link") : null;
        const m = link && (el.localName === "a" || el.localName === "area") && el.hasAttribute("href") ? /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(link) : null;
        return m ? "rgb(" + m.slice(1).map(x => parseInt(x, 16)).join(", ") + ")" : "";
    };
    /* The text of an element is read into nodes of another document, and its attributes stay there */
    const attributeOwners = el => {
        if (el && el.nodeType === 1)
            for (const a of realAttributes(el))
                if (a && a.ownerDocument !== el.ownerDocument)
                    a.ownerDocument = el.ownerDocument;
        return el;
    };
    const foreignNames = new WeakMap(), tokenLists = new WeakMap(), tokenOwners = new WeakMap();
    const classText = el => {
        const a = el.getAttributeNode("class");
        return a ? String(a.value) : "";
    };
    const tokensOf = el => classText(el).split(/\s+/).filter(Boolean);
    const putClass = (el, text) => {
        let a = el.getAttributeNode("class");
        if (!a)
            el.setAttributeNode(a = el.ownerDocument.createAttribute("class"));
        a.value = text;
    };
    const tokenOf = args => {
        if (!args.length) {
            const error = new g.TypeError("Argument not optional");
            errorNumbers.set(error, 0x8000ffff | 0);
            throw error;
        }
        const token = String(args[0]);
        if (token === "" || /\s/.test(token))
            throw newDomException(token === "" ? 12 : 5);
        return token;
    };
    const tokenOwner = list => {
        const el = tokenOwners.get(list);
        if (!el)
            throw new g.TypeError("Invalid calling object");
        return el;
    };
    const TOKEN_MEMBERS = {
        add(...args) {
            const el = tokenOwner(this), token = tokenOf(args), old = classText(el);
            if (!tokensOf(el).includes(token))
                putClass(el, old + (old === "" || /\s$/.test(old) ? "" : " ") + token);
        },
        contains(...args) { return tokensOf(tokenOwner(this)).includes(tokenOf(args)); },
        item(index) { return tokensOf(tokenOwner(this))[Math.trunc(+index) || 0] ?? null; },
        remove(...args) {
            const el = tokenOwner(this), token = tokenOf(args), tokens = tokensOf(el);
            if (tokens.includes(token))
                putClass(el, tokens.filter(t => t !== token).join(" "));
        },
        toggle(...args) {
            const present = tokensOf(tokenOwner(this)).includes(tokenOf(args));
            TOKEN_MEMBERS[present ? "remove" : "add"].call(this, args[0]);
            return !present;
        },
        toString() { return classText(tokenOwner(this)); },
    };
    const tokenList = el => {
        if (tokenLists.has(el))
            return tokenLists.get(el);
        const proto = engineClass("DOMTokenList").prototype, index = k => typeof k === "string" && /^(0|-?[1-9]\d*)$/.test(k);
        const list = new Proxy(Object.create(proto), {
            /* the DOM looks elements up by class through has */
            get: (t, k, r) => k === "has" && !("has" in t) ? names => String(names).split(/\s+/).filter(Boolean).every(n => tokensOf(el).includes(n))
                : index(k) ? tokensOf(el)[k] ?? null : Reflect.get(t, k, r),
            set: (t, k, v) => index(k) || Reflect.set(t, k, v),
            has: (t, k) => index(k) ? +k >= 0 && +k < tokensOf(el).length : k in t,
            getOwnPropertyDescriptor: (t, k) => index(k) ? +k >= 0 && +k < tokensOf(el).length ? { configurable: true, enumerable: true, writable: true, value: tokensOf(el)[k] } : undefined
                : Reflect.getOwnPropertyDescriptor(t, k),
            ownKeys: t => [...tokensOf(el).keys()].map(String).concat(Reflect.ownKeys(t)),
        });
        tokenOwners.set(list, el);
        tokenLists.set(el, list);
        return list;
    };
    const memberOwner = (o, name) => {
        while (o && !Object.prototype.hasOwnProperty.call(o, name))
            o = Object.getPrototypeOf(o);
        return o;
    };
    /* Replaces a member where it is defined, with the attributes it has there */
    const replaceMember = (sample, name, make) => {
        const owner = memberOwner(sample, name), d = owner && Object.getOwnPropertyDescriptor(owner, name);
        if (d && d.configurable)
            Object.defineProperty(owner, name, Object.assign({}, d, make(d)));
    };
    const accessor = (name, get, set) => {
        const pair = Object.getOwnPropertyDescriptor({ get [name]() { return get(this); }, set [name](v) { if (set) set(this, v); } }, name);
        return { get: pair.get, set: pair.set };
    };
    const MODIFIERS = { ctrlKey: "Control", shiftKey: "Shift", altKey: "Alt", metaKey: "Meta" };
    const installPageEvents = () => {
        const protoOf = name => typeof engineClass(name) === "function" && engineClass(name).prototype && typeof engineClass(name).prototype === "object" ? engineClass(name).prototype : null;
        const define = (proto, name, descriptor) => {
            const old = Object.getOwnPropertyDescriptor(proto, name);
            if (!old || old.configurable)
                Object.defineProperty(proto, name, Object.assign({ configurable: true, enumerable: old ? old.enumerable : true }, descriptor));
        };
        const member = (proto, name, get, set) => {
            const accessors = { get [name]() { return get.call(this, eventState(this)); },
                                set [name](v) { if (set) set.call(this, eventState(this), v); } };
            const { get: read, set: write } = Object.getOwnPropertyDescriptor(accessors, name);
            define(proto, name, { get: read, set: write });
        };
        const call = (proto, name, fn) => define(proto, name, { writable: true, value: { [name](...args) { return fn.apply(this, args); } }[name] });
        const field = (proto, name, initial) =>
            member(proto, name, state => name in state.fields ? state.fields[name] : initial, (state, v) => { if (state.open) state.fields[name] = v; });
        const fill = (event, fields) => Object.assign(eventState(event).fields, fields);
        const Base = protoOf("Event");
        if (!Base)
            return;
        for (const name of ["type", "bubbles", "cancelable", "timeStamp"])
            member(Base, name, state => state[name], (state, v) => { if (state.open) state[name] = v; });
        member(Base, "eventPhase", state => state.phase);
        member(Base, "target", state => state.target);
        member(Base, "currentTarget", state => state.current);
        member(Base, "srcElement", state => state.target && state.target !== g && state.target.nodeType ? state.target : null);
        member(Base, "defaultPrevented", state => state.prevented);
        member(Base, "isTrusted", state => state.trusted);
        member(Base, "cancelBubble", state => state.stopped, (state, v) => { if (state.phase > 1) state.stopped = !!v; });
        call(Base, "preventDefault", function () {
            const state = eventState(this);
            if (state.running && this.cancelable)
                state.prevented = true;
        });
        call(Base, "stopPropagation", function () { eventState(this).stopped = true; });
        call(Base, "stopImmediatePropagation", function () { eventState(this).stopped = eventState(this).immediate = true; });
        const init = function (type, bubbles, cancelable) {
            const state = eventState(this);
            if (state.target)
                return false;
            Object.assign(state, { type: String(type), bubbles: !!bubbles, cancelable: !!cancelable });
            return true;
        };
        call(Base, "initEvent", function (...args) { init.apply(this, args); });
        const UI = protoOf("UIEvent"), Mouse = protoOf("MouseEvent"), Keyboard = protoOf("KeyboardEvent"), Custom = protoOf("CustomEvent");
        const initView = function (type, bubbles, cancelable, view, detail) {
            if (!init.call(this, type, bubbles, cancelable))
                return false;
            fill(this, { view: view ?? null, detail: detail | 0 });
            return true;
        };
        if (UI) {
            field(UI, "detail", 0);
            field(UI, "view", null);
            call(UI, "initUIEvent", function (...args) { initView.apply(this, args); });
        }
        for (const proto of [Mouse, Keyboard])
            for (const name of proto ? Object.keys(MODIFIERS) : [])
                field(proto, name, false);
        if (Mouse) {
            for (const name of ["button", "buttons", "clientX", "clientY", "layerX", "layerY", "offsetX", "offsetY", "screenX", "screenY"])
                field(Mouse, name, 0);
            for (const name of ["fromElement", "relatedTarget", "toElement"])
                field(Mouse, name, null);
            for (const [name, axis] of [["pageX", 0], ["pageY", 1]])
                member(Mouse, name, function () { return this[axis ? "clientY" : "clientX"] + (N.scroll()[axis] || 0); });
            member(Mouse, "x", function () { return this.clientX; });
            member(Mouse, "y", function () { return this.clientY; });
            member(Mouse, "which", function () { return this.button + 1; });
            call(Mouse, "initMouseEvent", function (type, bubbles, cancelable, view, detail, screenX, screenY, clientX, clientY, ctrlKey, altKey, shiftKey, metaKey, button, relatedTarget) {
                if (initView.call(this, type, bubbles, cancelable, view, detail))
                    fill(this, { screenX: screenX | 0, screenY: screenY | 0, clientX: clientX | 0, clientY: clientY | 0, ctrlKey: !!ctrlKey, altKey: !!altKey,
                                 shiftKey: !!shiftKey, metaKey: !!metaKey, button: button | 0, relatedTarget: relatedTarget ?? null });
            });
        }
        if (Keyboard) {
            for (const [name, initial] of [["char", ""], ["charCode", 0], ["key", ""], ["keyCode", 0], ["locale", ""], ["location", 0], ["repeat", false], ["which", 0]])
                field(Keyboard, name, initial);
            call(Keyboard, "initKeyboardEvent", function (type, bubbles, cancelable, view, key, location, modifiers, repeat, locale) {
                if (!initView.call(this, type, bubbles, cancelable, view, 0))
                    return;
                const held = String(modifiers ?? "").split(/\s+/);
                fill(this, { key: String(key ?? ""), location: location | 0, repeat: !!repeat, locale: String(locale ?? "") });
                for (const name of Object.keys(MODIFIERS))
                    fill(this, { [name]: held.includes(MODIFIERS[name]) });
            });
        }
        if (Custom) {
            field(Custom, "detail", undefined);
            call(Custom, "initCustomEvent", function (type, bubbles, cancelable, detail) {
                if (init.call(this, type, bubbles, cancelable))
                    fill(this, { detail });
            });
        }
        const document = g.document, plain = document.createEvent;
        if (!pageFunction(plain))
            return;
        Object.defineProperty(document, "createEvent", { configurable: true, writable: true, value: function createEvent(name) {
            const kind = { event: "Event", events: "Event", htmlevents: "Event", uievent: "UIEvent", uievents: "UIEvent", mouseevent: "MouseEvent",
                           mouseevents: "MouseEvent", keyboardevent: "KeyboardEvent", messageevent: "MessageEvent", storageevent: "StorageEvent",
                           progressevent: "ProgressEvent", customevent: "CustomEvent", pagetransitionevent: "PageTransitionEvent" }[String(name).toLowerCase()];
            const proto = kind ? protoOf(kind) : null;
            if (!proto)
                return plain.call(this, name);
            const event = Object.create(proto);
            eventState(event).open = false;
            return event;
        } });
    };
    const installPageDom = (mode, hiddenLayer) => {
        const document = g.document, div = document.createElement("div");
        const layer = hiddenLayer && Object.prototype.isPrototypeOf.call(hiddenLayer, div) ? hiddenLayer : null;
        replaceMember(document, "documentElement", () => accessor("documentElement", d => [...d.childNodes].find(n => n.nodeType === 1) || null));
        for (const name of ["childElementCount", "firstElementChild", "lastElementChild", "nextElementSibling", "previousElementSibling"])
            for (let owner = memberOwner(document, name); owner; owner = memberOwner(document, name)) {
                const d = Object.getOwnPropertyDescriptor(owner, name);
                if (!d.configurable || !layer)
                    break;
                if (!Object.prototype.hasOwnProperty.call(layer, name))
                    Object.defineProperty(layer, name, d);
                delete owner[name];
            }
        for (const sample of [div, document.createElementNS("http://www.w3.org/2000/svg", "g")]) {
            for (const name of ["tagName", "nodeName"])
                replaceMember(sample, name, d => accessor(name, node => foreignNames.has(node) ? foreignNames.get(node).name
                    : node.nodeType === 1 && node.namespaceURI === "http://www.w3.org/2000/svg" ? node.localName : d.get.call(node)));
            replaceMember(sample, "namespaceURI", d => accessor("namespaceURI", node => foreignNames.has(node) ? foreignNames.get(node).uri : d.get.call(node)));
        }
        replaceMember(document.createDocumentFragment(), "textContent", d => accessor("textContent",
            node => node.nodeType === 11 ? [...node.childNodes].filter(n => n.nodeType !== 8 && n.nodeType !== 7).map(n => n.textContent ?? "").join("") : d.get.call(node),
            (node, v) => {
                if (node.nodeType !== 11)
                    return d.set ? d.set.call(node, v) : undefined;
                while (node.firstChild)
                    node.removeChild(node.firstChild);
                if (v !== null && v !== undefined && String(v) !== "")
                    node.appendChild(node.ownerDocument.createTextNode(String(v)));
            }));
        replaceMember(document.createElement("title"), "text", () => accessor("text", el => el.textContent,
            (el, v) => { el.textContent = v === null || v === undefined ? "" : String(v); }));
        const attrProto = Object.getPrototypeOf(document.createAttribute("x")), isAttr = node => Object.prototype.isPrototypeOf.call(attrProto, node);
        Object.defineProperty(attrProto, "specified", Object.assign({ configurable: true, enumerable: true }, accessor("specified", () => true)));
        replaceMember(attrProto, "textContent", d => accessor("textContent", node => isAttr(node) ? node.value : d.get.call(node),
            (node, v) => { if (isAttr(node)) node.value = v ?? ""; else if (d.set) d.set.call(node, v); }));
        for (const name of ["appendChild", "insertBefore", "replaceChild", "removeChild"])
            replaceMember(attrProto, name, d => ({ value: { [name](...args) {
                if (isAttr(this))
                    throw newDomException(name === "removeChild" ? 8 : 3);
                return d.value.apply(this, args);
            } }[name] }));
        if (mode >= 10 && typeof engineClass("DOMTokenList") === "function") {
            const proto = engineClass("DOMTokenList").prototype;
            for (const name of Object.keys(TOKEN_MEMBERS))
                Object.defineProperty(proto, name, { configurable: true, writable: true, enumerable: true, value: TOKEN_MEMBERS[name] });
            Object.defineProperty(proto, "length", Object.assign({ configurable: true, enumerable: true }, accessor("length", list => tokensOf(tokenOwner(list)).length)));
            replaceMember(div, "classList", () => accessor("classList", tokenList));
            replaceMember(div, "className", () => accessor("className", classText, (el, v) => putClass(el, String(v))));
        }
        if (typeof g.XMLSerializer === "function")
            Object.defineProperty(g.XMLSerializer.prototype, "serializeToString", { configurable: true, writable: true, enumerable: true,
                value: { serializeToString(node) { return xmlText(node, null); } }.serializeToString });
        for (const el of document.querySelectorAll("*"))
            attributeOwners(el);
        if (!elementFixups.includes(attributeOwners))
            elementFixups.push(attributeOwners);
    };
    /* W3C DOM Parsing and Serialization, "XML serialization" */
    const xmlText = (node, parentUri) => {
        const escape = (text, attribute) => String(text ?? "").replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, attribute ? "&quot;" : "\"");
        const children = uri => [...node.childNodes].map(child => xmlText(child, uri)).join("");
        if (node === null || typeof node !== "object" || !node.nodeType)
            reflectFail(0x80070057);
        switch (node.nodeType) {
            case 1: {
                const uri = node.namespaceURI ?? null, html = uri === "http://www.w3.org/1999/xhtml", name = node.localName;
                const attributes = realAttributes(node).filter(a => a.name !== "xmlns").map(a => " " + a.name + "=\"" + escape(a.value, true) + "\"").join("");
                const start = "<" + name + (uri !== parentUri ? " xmlns=\"" + escape(uri, true) + "\"" : "") + attributes, content = children(uri);
                if (content === "" && (!html || /^(area|base|basefont|bgsound|br|col|embed|frame|hr|img|input|keygen|link|meta|param|source|track|wbr)$/.test(name)))
                    return start + (html ? " />" : "/>");
                return start + ">" + content + "</" + name + ">";
            }
            case 3: return escape(node.data);
            case 4: return "<![CDATA[" + node.data + "]]>";
            case 7: return "<?" + node.target + " " + node.data + "?>";
            case 8: return "<!--" + node.data + "-->";
            case 9: case 11: return children(null);
            case 10: return "<!DOCTYPE " + node.name + (node.publicId ? " PUBLIC \"" + node.publicId + "\"" : node.systemId ? " SYSTEM" : "") + (node.systemId ? " \"" + node.systemId + "\"" : "") + ">";
            default: return "";
        }
    };
    const colorDocument = document => {
        let owner = document;
        while (owner && !Object.prototype.hasOwnProperty.call(owner, "createElement"))
            owner = Object.getPrototypeOf(owner);
        if (owner && !colorOwners.has(owner)) {
            colorOwners.add(owner);
            const create = owner.createElement;
            Object.defineProperty(owner, "createElement", { configurable: true, writable: true, enumerable: Object.getOwnPropertyDescriptor(owner, "createElement").enumerable,
                value: ({ createElement(...args) { return fixupElement(create.apply(this, args)); } }).createElement });
        }
        for (const el of [...document.querySelectorAll("*")])
            fixupElement(el);
        const proto = Object.getPrototypeOf(document);
        for (const [name, prop, initial = ""] of DOCUMENT_COLORS)
            if (proto && !(name in proto))
                Object.defineProperty(proto, name, { configurable: true, enumerable: true, get() {
                    const b = this.body;
                    return b && prop in b && b[prop] || initial;
                }, set(v) {
                    const b = this.body;
                    if (b && prop in b)
                        b[prop] = v;
                } });
    };
    const frameLengthAttr = name => value(function () { return typed(8, rawAttribute(this, name)); }, function (v) {
        if (v === null || v === undefined || v === "") {
            this.removeAttribute(name);
            return;
        }
        const n = typeof v === "number" ? Math.trunc(v) : parseInt(String(v), 10);
        if (isNaN(n))
            failWith(formsE_INVALIDARG);
        rawSetAttribute(this, name, String(n));
    });
    const INDEX_SIZE_STATUS = 0x80700001, UNEXPECTED_STATUS = 0x8000FFFF;
    const tableLengthAttr = name => value(function () { return typed(8, rawAttribute(this, name)); }, function (v) {
        if (v === null || v === undefined || v === "") {
            this.removeAttribute(name);
            return;
        }
        const m = typeof v === "number" ? null : /^\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?)\s*(%?)/i.exec(String(v));
        const n = typeof v === "number" ? Math.trunc(v) : m ? Math.trunc(parseFloat(m[1])) : NaN;
        if (!(n > 0))
            failWith(formsE_INVALIDARG);
        rawSetAttribute(this, name, String(n) + (m ? m[2] : ""));
    });
    const ALIGN_KEYWORDS = { left: "left", center: "center", right: "right", middle: "center" };
    const VALIGN_KEYWORDS = { top: "top", middle: "middle", bottom: "bottom", baseline: "baseline", center: "middle" };
    const keywordAttr = (name, keywords) => value(function () { return this.hasAttribute(name) ? rawAttribute(this, name) : null; }, function (v) {
        const text = v === null || v === undefined ? "" : String(v);
        if (text === "") {
            this.removeAttribute(name);
            return;
        }
        if (!Object.prototype.hasOwnProperty.call(keywords, text.toLowerCase()))
            failWith(formsE_INVALIDARG);
        rawSetAttribute(this, name, keywords[text.toLowerCase()]);
    });
    const BODY_SCROLL_KEYWORDS = { yes: "yes", no: "no", auto: "auto" };
    const sectionRows = el => [...el.children].filter(c => c.localName === "tr");
    const CLEAR_KEYWORDS = { left: "left", right: "right", all: "all", both: "both", none: "none" };
    const PARA_ALIGN_KEYWORDS = { left: "left", center: "center", right: "right", justify: "justify" };
    /* attribute names that are also string properties of an element */
    const PROPERTY_ATTRIBUTES = new Set(["cite", "datetime", "clear", "width", "align", "color", "size", "face", "title"]);
    const propertyAttribute = (el, name) => {
        const lower = name.toLowerCase();
        if (!PROPERTY_ATTRIBUTES.has(lower) && !(lower === "href" && el.localName === "base"))
            return false;
        const ifaces = ["IHTMLElement", "IHTMLElement2"].concat(TAGS[el.localName] || []);
        return ifaces.some(iface => Object.prototype.hasOwnProperty.call(compat, iface + "." + lower)
                                   || Object.prototype.hasOwnProperty.call(compat, iface + "." + name));
    };
    const clearAttr = value(function () { return this.hasAttribute("clear") ? rawAttribute(this, "clear") : null; }, function (v) {
        if (v === "") {
            this.removeAttribute("clear");
            return;
        }
        if (typeof v !== "string" || !Object.prototype.hasOwnProperty.call(CLEAR_KEYWORDS, v.toLowerCase()))
            failWith(formsE_INVALIDARG);
        rawSetAttribute(this, "clear", CLEAR_KEYWORDS[v.toLowerCase()]);
    });
    const textAttr = name => value(function () { return this.hasAttribute(name) ? rawAttribute(this, name) : null; },
                                   function (v) { rawSetAttribute(this, name, v === undefined ? "" : String(v)); });
    const citeUrl = v => {
        const base = doc() && doc().baseURI ? String(doc().baseURI) : "";
        try {
            return new URL(v, base || undefined).href;
        } catch (e) {
            return /^about:/i.test(base) && !/^[a-z][a-z0-9+.-]*:/i.test(v) ? "about:" + v : v;
        }
    };
    const urlAttr = name => value(function () { return this.hasAttribute(name) ? citeUrl(rawAttribute(this, name)) : ""; },
                                  function (v) { rawSetAttribute(this, name, v === null || v === undefined ? "" : String(v)); });
    const blockAttr = name => value(function () {
        return g.__lntHiddenName(this, name) || !this.hasAttribute(name) ? null : rawAttribute(this, name);
    }, function (v) {
        if (!g.__lntHiddenName(this, name))
            rawSetAttribute(this, name, v === undefined ? "" : String(v));
    });
    const sectionInsert = (el, at) => {
        const rows = sectionRows(el);
        if (documentMode(el.ownerDocument) < 9 && !(el.parentElement && el.parentElement.localName === "table"))
            return null;
        const row = el.ownerDocument.createElement("tr");
        el.insertBefore(row, at === -1 || at === rows.length ? null : rows[at]);
        return row;
    };
    const sectionDelete = (el, at) => {
        const rows = sectionRows(el);
        if (at === -1) {
            if (rows.length)
                el.removeChild(rows[rows.length - 1]);
            return;
        }
        el.removeChild(rows[at]);
    };
    const absoluteUrl = v => { try { return new URL(v, doc() && doc().baseURI ? doc().baseURI : undefined).href; } catch (e) { return v; } };
    const linkHref = el => el.hasAttribute("href") ? absoluteUrl(el.getAttribute("href")) : "";
    const linkUrl = el => { try { return new URL(linkHref(el)); } catch (e) { return null; } };
    /* ftp: and ws: without the two slashes name no host in mode 10 and above (Wine dom.js, anchor) */
    const opaquePath = el => {
        const m = /^\s*(?:ftp|wss?):(?!\/\/)([^?#]*)/i.exec(el.getAttribute("href") || "");
        return m && documentMode(el.ownerDocument || doc()) >= 10 ? m[1] : null;
    };
    const linkPart = (part, get) => value(function () {
        const u = linkUrl(this);
        const v = u ? get(u, opaquePath(this), documentMode(this.ownerDocument || doc())) : "";
        return v === "" || v === null || v === undefined ? null : v;
    }, function (v) {
        const u = linkUrl(this);
        if (!u)
            return;
        u[part] = v === null || v === undefined ? "" : String(v);
        this.setAttribute("href", u.href);
    });
    const formOf = el => {
        const id = el.getAttribute("form");
        if (id) {
            const owner = el.ownerDocument && el.ownerDocument.getElementById(id);
            if (owner && owner.localName === "form")
                return owner;
        }
        for (let parent = el.parentElement; parent; parent = parent.parentElement)
            if (parent.localName === "form")
                return parent;
        return null;
    };
    const formControls = form => [...form.querySelectorAll("input,select,textarea,button,object,fieldset")]
        .filter(el => formOf(el) === form);
    const selectOf = option => {
        for (let parent = option.parentElement; parent; parent = parent.parentElement)
            if (parent.localName === "select")
                return parent;
        return null;
    };
    const optionsOf = select => [...select.querySelectorAll("option")].filter(o => selectOf(o) === select);
    const optionState = new WeakMap();
    const multipleSelect = select => select.hasAttribute("multiple");
    const pickedIndex = select => {
        const options = optionsOf(select);
        const picked = options.map(o => optionState.has(o) ? optionState.get(o) : o.hasAttribute("selected"));
        let found = multipleSelect(select) ? picked.indexOf(true) : picked.lastIndexOf(true);
        if (found < 0 && options.length && !multipleSelect(select) && !(parseInt(select.getAttribute("size"), 10) > 1))
            found = 0;
        return found;
    };
    const pickIndex = (select, index) => optionsOf(select).forEach((o, i) => optionState.set(o, i === index));
    const optionSelected = option => {
        const select = selectOf(option);
        if (select && !multipleSelect(select))
            return optionsOf(select)[pickedIndex(select)] === option;
        return optionState.has(option) ? optionState.get(option) : option.hasAttribute("selected");
    };
    const optionText = option => String(option.textContent || "").replace(/\s+/g, " ").trim();
    const optionValue = option => option.hasAttribute("value") ? option.getAttribute("value") : optionText(option);
    const collectionItem = (list, name, index) => {
        if (typeof name === "number") {
            if (name < 0)
                return documentMode(doc()) < 9 ? failWith(formsE_INVALIDARG) : null;
            return list[name] === undefined ? null : list[name];
        }
        if (name === undefined || name === null)
            return elements(list);
        const key = String(name).toLowerCase();
        const found = list.filter(e => isElement(e) && (String(e.getAttribute("id") ?? "").toLowerCase() === key ||
                                                         String(e.getAttribute("name") ?? "").toLowerCase() === key));
        if (typeof index === "number") {
            if (index < 0)
                failWith(formsE_INVALIDARG);
            return found[index] === undefined ? null : found[index];
        }
        return found.length === 0 ? null : found.length === 1 ? found[0] : elements(found);
    };
    const ownValue = (el, fallback) => Object.prototype.hasOwnProperty.call(el, "value") ? el.value : fallback(el);
    const setOwnValue = (el, v) => Object.defineProperty(el, "value", { configurable: true, enumerable: true, writable: true,
                                                                        value: v === null || v === undefined ? "" : String(v) });
    const nullIfEmpty = v => v === null || v === undefined || v === "" ? null : String(v);
    const tableOf = el => {
        for (let parent = el.parentElement; parent; parent = parent.parentElement)
            if (parent.localName === "table")
                return parent;
        return null;
    };
    const tableRows = table => {
        const rank = row => ({ thead: 0, tbody: 1, table: 1, tfoot: 2 })[row.parentElement.localName];
        const rows = [...table.querySelectorAll("tr")].filter(row => row.parentElement === table ||
            (row.parentElement.parentElement === table && rank(row) !== undefined));
        return rows.map((row, at) => [row, at]).sort((a, b) => rank(a[0]) - rank(b[0]) || a[1] - b[1]).map(pair => pair[0]);
    };
    const rowCells = row => [...row.children].filter(c => /^(td|th)$/.test(c.localName));
    const FORM_ENCODINGS = ["application/x-www-form-urlencoded", "multipart/form-data", "text/plain"];
    const navigatorCollections = new WeakMap();
    const navigatorCollection = (nav, name, kind) => {
        let store = navigatorCollections.get(nav);
        if (!store)
            navigatorCollections.set(nav, store = {});
        if (!store[name])
            store[name] = tagged({ length: 0, refresh() {} }, kind);
        return store[name];
    };
    const ieTag = el => el.nodeType === 8 || el.nodeType === 10 ? "!" : String(el.namespaceURI === "http://www.w3.org/2000/svg" ? el.localName : el.tagName.toUpperCase());
    Object.assign(compat, {
        "IHTMLElement6.msMatchesSelector": method(function (s) { return selectorCall(this, () => elementMatches.call(this, String(s)), String(s)); }),
        "IElementSelector.querySelector": method(function (s) { return selectorCall(this, () => this.querySelector(String(s)), String(s)); }),
        "IElementSelector.querySelectorAll": method(function (s) { return selectorCall(this, () => this.querySelectorAll(String(s)), String(s)); }),
        "IDocumentSelector.querySelector": method(function (s) { return selectorCall(this, () => this.querySelector(String(s)), String(s)); }),
        "IDocumentSelector.querySelectorAll": method(function (s) { return selectorCall(this, () => this.querySelectorAll(String(s)), String(s)); }),
        "IHTMLDatabinding.dataFld": databindingAttr("dataFld"),
        "IHTMLDatabinding.dataSrc": databindingAttr("dataSrc"),
        "IHTMLDatabinding.dataFormatAs": databindingAttr("dataFormatAs"),
        "IHTMLElement5.role": value(function () { return this.getAttribute("role"); }, function (v) { this.setAttribute("role", String(v ?? "")); }),
        "IHTMLElement5.ariaLevel": value(function () { return parseInt(this.getAttribute("aria-level"), 10) || 0; },
                                         function (v) { this.setAttribute("aria-level", String(v)); }),
        "IHTMLDivElement.align": value(function () { return this.hasAttribute("align") ? this.getAttribute("align") : null; }, function (v) {
            if (!["left", "center", "right", "justify"].includes(String(v).toLowerCase()))
                failWith(0x80070057);
            this.setAttribute("align", String(v).toLowerCase());
        }),
        "IHTMLDivElement.noWrap": boolAttr("nowrap"),
        "IHTMLBlockElement.clear": clearAttr,
        "IHTMLBRElement.clear": clearAttr,
        "IHTMLBlockElement2.cite": blockAttr("cite"),
        "IHTMLBlockElement2.width": blockAttr("width"),
        "IHTMLParaElement.align": keywordAttr("align", PARA_ALIGN_KEYWORDS),
        "IHTMLHeaderElement.align": keywordAttr("align", PARA_ALIGN_KEYWORDS),
        "IHTMLPhraseElement2.cite": textAttr("cite"),
        "IHTMLPhraseElement2.dateTime": textAttr("datetime"),
        "IHTMLFontElement.face": stringAttr("face"),
        "IHTMLFontElement.size": value(function () { return typed(8, this.getAttribute("size")); }, function (v) {
            if (v === null) {
                this.removeAttribute("size");
                return;
            }
            if (typeof v === "number") {
                this.setAttribute("size", String(Math.trunc(v)));
                return;
            }
            if (typeof v !== "string")
                failWith(formsE_INVALIDARG);
            if (v === "") {
                this.setAttribute("size", "3");
                return;
            }
            const m = /^[ \t\n\r\f]*([-+]?)(\d+)/.exec(v);
            if (!m)
                failWith(formsE_INVALIDARG);
            const n = Math.min(Math.max(parseInt(m[1] + m[2], 10), -2147483648), 2147483647);
            this.setAttribute("size", (m[1] === "+" ? "+" : "") + String(n));
        }),
        "IHTMLBaseFontElement.size": value(function () {
            const n = parseInt(this.getAttribute("size"), 10);
            return isNaN(n) ? 3 : n;
        }, function (v) { this.setAttribute("size", String(Math.trunc(+v || 0))); }),
        "IHTMLBaseElement.href": stringAttr("href"),
        "IHTMLBaseElement2.href": urlAttr("href"),
        "IHTMLPhraseElement3.cite": urlAttr("cite"),
        "IHTMLBlockElement3.cite": value(function () {
            return g.__lntHiddenName(this, "cite") ? "" : urlAttr("cite").call(this, 1, []);
        }, function (v) {
            if (!g.__lntHiddenName(this, "cite"))
                urlAttr("cite").call(this, 2, [v]);
        }),
        "IHTMLFontElement.color": colorBridge("color"),
        "IHTMLBaseFontElement.color": colorBridge("color"),
        "IHTMLBaseFontElement.face": stringAttr("face"),
        "IHTMLBaseElement.target": stringAttr("target"),
        "IHTMLDDElement.noWrap": boolAttr("nowrap"),
        "IHTMLHRElement.width": value(function () { return typed(8, this.hasAttribute("width") ? this.getAttribute("width") : null); }, function (v) {
            if (v === null) {
                this.removeAttribute("width");
                return;
            }
            if (typeof v === "number") {
                this.setAttribute("width", String(Math.trunc(v)));
                return;
            }
            if (typeof v !== "string")
                failWith(formsE_INVALIDARG);
            if (v === "") {
                this.setAttribute("width", "1");
                return;
            }
            const m = /^\s*([-+]?\d+)(?:\.\d*)?\s*(%?)/.exec(v);
            if (!m)
                failWith(formsE_INVALIDARG);
            this.setAttribute("width", String(parseInt(m[1], 10)) + m[2]);
        }),
        "IHTMLHRElement.size": value(function () { return typed(8, this.hasAttribute("size") ? this.getAttribute("size") : null); }, function (v) {
            if (v === null || v === undefined || v === "") {
                this.removeAttribute("size");
                return;
            }
            const n = typeof v === "number" ? Math.trunc(v) : parseInt(String(v), 10);
            if (isNaN(n))
                failWith(formsE_INVALIDARG);
            this.setAttribute("size", String(n));
        }),
        "IHTMLHRElement.color": colorBridge("color"),
        "IHTMLHRElement.noShade": boolAttr("noshade"),
        "IHTMLOListElement.start": value(function () {
            const n = parseInt(this.getAttribute("start"), 10);
            return isNaN(n) ? 1 : n;
        }, function (v) { this.setAttribute("start", String(Math.trunc(+v))); }),
        "IHTMLOListElement.type": value(function () { return this.hasAttribute("type") ? this.getAttribute("type") : null; }, function (v) {
            if (!["1", "a", "A", "i", "I"].includes(String(v)))
                failWith(formsE_INVALIDARG);
            this.setAttribute("type", String(v));
        }),
        "IHTMLOListElement.compact": boolAttr("compact"),
        "IHTMLUListElement.type": stringAttr("type"),
        "IHTMLUListElement.compact": boolAttr("compact"),
        "IHTMLLIElement.value": value(function () {
            const n = parseInt(this.getAttribute("value"), 10);
            return isNaN(n) ? 0 : n;
        }, function (v) {
            const n = Math.trunc(+v || 0);
            const current = parseInt(this.getAttribute("value"), 10);
            if (n === (isNaN(current) ? 0 : current))
                return;
            if (n <= 0)
                failWith(formsE_BADVALUE);
            this.setAttribute("value", String(n));
        }),
    });
    Object.assign(compat, {
        "IHTMLElement.id": stringAttr("id"),
        "IHTMLElement.title": value(function () { return isElement(this) && this.hasAttribute("title") ? this.getAttribute("title") : null; },
                                   function (v) { if (isElement(this)) this.setAttribute("title", v === undefined ? "" : String(v)); }),
        "IHTMLElement.className": nullableAttr("class"),
        "IHTMLElement.lang": nullableAttr("lang"),
        "IHTMLElement.language": nullableAttr("language"),
        "IHTMLElement.tagName": value(function () { return ieTag(this); }),
        "IHTMLElement6.ie9_tagName": value(function () { return ieTag(this); }),
        "IHTMLElement6.tagName": value(function () { return ieTag(this); }),
        "IHTMLElement.innerHTML": value(function () { const html = this.innerHTML; return html === "" ? null : html; },
                                        function (v) {
            this.innerHTML = v == null ? "" : String(v);
            rawNoscript(this);
            if (documentMode(this.ownerDocument) < 9)
                for (const svg of [...this.querySelectorAll("*")].filter(e => String(e.localName).toLowerCase() === "svg" || e.namespaceURI === "http://www.w3.org/2000/svg"))
                    svg.remove();
        }),
        "IHTMLRectCollection._newEnum": value(function () { return this._newEnum(); }),
        "IHTMLElement2.getClientRects": method(function () {
            const rects = Array.prototype.slice.call(this.getClientRects()).map(r => tagged({ top: r.top, left: r.left, right: r.right, bottom: r.bottom,
                                                                     width: r.right - r.left, height: r.bottom - r.top }, "IHTMLRect,IHTMLRect2"));
            const list = { length: rects.length, item: index => {
                const i = Number(index);
                if (!Number.isInteger(i) || i < 0 || i >= rects.length)
                    failWith(0x80070057);
                return rects[i];
            } };
            list._newEnum = () => tagged([...rects], "#enum");
            return tagged(list, "IHTMLRectCollection");
        }),
        "IHTMLElement.all": value(function () { return allCollection(this); }),
        "IHTMLDocument2.all": value(function () { return allCollection(this); }),
        "IHTMLElement.sourceIndex": value(function () { return allNodes(doc()).indexOf(this); }),
        "IHTMLElement.toString": method(function () { return this.localName === "a" ? linkHref(this) : "[object]"; }),
        "IHTMLElement7.spellcheck": value(function () { return isElement(this) && String(this.getAttribute("spellcheck")).toLowerCase() === "true"; },
                                          function (v) { this.setAttribute("spellcheck", v ? "true" : "false"); }),
        "IHTMLDOMNode.nodeValue": value(function () { return this.nodeValue; }, function (v) {
            if (this.nodeType !== 1 && this.nodeType !== 9 && this.nodeType !== 11)
                this.nodeValue = v === null ? null : String(v);
        }),
        "IHTMLElementCollection.item": method(function (name, index) { return collectionItem([...this], name, index); }),
        "IHTMLDOMChildrenCollection.item": method(function (index) {
            const n = this[index];
            return n === undefined ? failWith(formsE_INVALIDARG) : n;
        }),
        "IOmNavigator.toString": method(function () { return documentMode(doc()) < 9 ? "[object]" : "[object Navigator]"; }),
        "IHTMLBodyElement.bgColor": colorBridge("bgcolor"),
        "IHTMLBodyElement.text": colorBridge("text"),
        "IHTMLBodyElement.link": colorBridge("link"),
        "IHTMLBodyElement.vLink": colorBridge("vlink"),
        "IHTMLBodyElement.aLink": colorBridge("alink"),
        "IOmNavigator.cpuClass": constant(N.cpuClass),
        "IOmNavigator.userAgent": value(function () { return String(N.sessionUserAgent()); }),
        "IOmNavigator.appVersion": value(function () { const ua = String(N.sessionUserAgent()); return ua.length < 8 ? null : ua.slice(8); }),
        "IOmNavigator.plugins": value(function () { return navigatorCollection(this, "plugins", "IHTMLPluginsCollection"); }),
        "IOmNavigator.mimeTypes": value(function () { return navigatorCollection(this, "mimeTypes", "IHTMLMimeTypesCollection"); }),
        "IHTMLWindow2.Image": value(() => tagged({ create: (w, h) => {
            const img = g.document.createElement("img");
            if (w !== undefined && w !== null)
                img.setAttribute("width", String(w));
            if (h !== undefined && h !== null)
                img.setAttribute("height", String(h));
            return img;
        } }, "IHTMLImageElementFactory")),

        "IHTMLSelectElement.type": value(function () { return multipleSelect(this) ? "select-multiple" : "select-one"; }),
        "IHTMLSelectElement.length": value(function () { return optionsOf(this).length; }, function (v) {
            const want = Math.trunc(+v || 0);
            if (want < 0)
                failWith(formsE_INVALIDARG);
            const options = optionsOf(this);
            for (let i = options.length; i < want; i++)
                this.appendChild(this.ownerDocument.createElement("option"));
            for (let i = options.length - 1; i >= want; i--)
                options[i].parentNode.removeChild(options[i]);
        }),
        "IHTMLSelectElement.selectedIndex": value(function () { return pickedIndex(this); }, function (v) {
            const index = Math.trunc(+v);
            pickIndex(this, index >= 0 && index < optionsOf(this).length ? index : -1);
        }),
        "IHTMLSelectElement.value": value(function () {
            const option = optionsOf(this)[pickedIndex(this)];
            return option ? nullIfEmpty(optionValue(option)) : null;
        }, function (v) {
            pickIndex(this, optionsOf(this).findIndex(o => optionValue(o) === String(v ?? "")));
        }),
        "IHTMLSelectElement.size": value(function () {
            const n = parseInt(this.getAttribute("size"), 10);
            return isNaN(n) || n < 0 ? 0 : n;
        }, function (v) {
            if (+v < 0)
                failWith(formsE_BADVALUE);
            this.setAttribute("size", String(Math.trunc(+v || 0)));
        }),
        "IHTMLSelectElement.name": nullableAttr("name"),
        "IHTMLSelectElement.form": value(function () { return formOf(this); }),
        "IHTMLSelectElement.disabled": boolAttr("disabled"),
        "IHTMLSelectElement.multiple": boolAttr("multiple"),
        "IHTMLSelectElement.options": value(function () { return this; }),
        "IHTMLSelectElement.item": method(function (name, index) { return collectionItem(optionsOf(this), name, index); }),
        "IHTMLSelectElement.tags": method(function (name) {
            return elements(optionsOf(this).filter(o => String(o.localName).toLowerCase() === String(name).toLowerCase()));
        }),
        "IHTMLSelectElement._newEnum": value(function () { return tagged(optionsOf(this), "#enum"); }),
        "IHTMLSelectElement.remove": method(function (index) {
            const at = Math.trunc(+index);
            if (!(at >= 0))
                failWith(formsE_INVALIDARG);
            const option = optionsOf(this)[at];
            if (option)
                option.parentNode.removeChild(option);
        }),
        "IHTMLSelectElement.add": method(function (element, before) {
            const options = optionsOf(this);
            const ref = typeof before === "number" ? options[before] : isElement(before) ? before : null;
            if (ref && ref.parentNode)
                ref.parentNode.insertBefore(element, ref);
            else
                this.appendChild(element);
        }),

        "IHTMLOptionElement.selected": value(function () { return optionSelected(this); }, function (v) {
            const select = selectOf(this);
            if (select && !multipleSelect(select)) {
                if (v)
                    pickIndex(select, optionsOf(select).indexOf(this));
                else if (optionSelected(this))
                    optionState.set(this, false);
                return;
            }
            optionState.set(this, !!v);
        }),
        "IHTMLOptionElement.defaultSelected": value(function () { return this.hasAttribute("selected"); }, function (v) {
            if (!optionState.has(this))
                optionState.set(this, optionSelected(this));
            v === true ? this.setAttribute("selected", "") : this.removeAttribute("selected");
        }),
        "IHTMLOptionElement.value": value(function () { return optionValue(this); }, function (v) { this.setAttribute("value", String(v ?? "")); }),
        "IHTMLOptionElement.text": value(function () { return optionText(this); }, function (v) { this.textContent = String(v ?? ""); }),
        "IHTMLOptionElement.index": value(function () {
            const select = selectOf(this);
            return select ? Math.max(0, optionsOf(select).indexOf(this)) : 0;
        }),
        "IHTMLOptionElement.form": value(function () { const select = selectOf(this); return select ? formOf(select) : null; }),

        "IHTMLInputElement.type": value(function () { return String(this.getAttribute("type") || "text").toLowerCase(); }),
        "IHTMLInputElement.value": value(function () { return nullIfEmpty(ownValue(this, el => el.getAttribute("value"))); },
                                         function (v) { setOwnValue(this, v); }),
        "IHTMLInputElement.defaultValue": value(function () { const a = realAttrNode(this, "value"), v = a ? a.value : null; return v === null || v === "" ? null : v; },
                                                function (v) { (attributeSet || this.setAttribute).call(this, "value", v === null || v === undefined ? "" : String(v)); }),
        "IHTMLInputElement.checked": value(function () { return this.checked === undefined ? this.hasAttribute("checked") : !!this.checked; },
                                           function (v) { this.checked = !!v; }),
        "IHTMLInputElement.defaultChecked": value(function () { return this.hasAttribute("checked"); }, function (v) {
            const checked = this.checked;
            if (v)
                (attributeSet || this.setAttribute).call(this, "checked", "");
            else
                this.removeAttribute("checked");
            this.checked = checked;
        }),
        "IHTMLInputElement.maxLength": numberAttr("maxlength", 0x7fffffff),
        "IHTMLInputElement.name": nullableAttr("name"),
        "IHTMLInputElement.src": nullableAttr("src"),
        "IHTMLInputElement.size": positiveAttr("size", 20, formsE_BADVALUE),
        "IHTMLInputElement.readOnly": boolAttr("readonly"),
        "IHTMLInputElement.disabled": boolAttr("disabled"),
        "IHTMLInputElement.complete": value(function () { return g.__lntImageComplete(this); }),
        "IHTMLInputElement.form": value(function () { return formOf(this); }),
        "IHTMLInputElement.alt": nullableAttr("alt"),
        "IHTMLInputElement.align": nullableAttr("align"),

        "IHTMLButtonElement.type": value(function () { return String(this.getAttribute("type") || "submit").toLowerCase(); }),
        "IHTMLButtonElement.value": nullableAttr("value"),
        "IHTMLButtonElement.name": nullableAttr("name"),
        "IHTMLButtonElement.disabled": boolAttr("disabled"),
        "IHTMLButtonElement.form": value(function () { return formOf(this); }),

        "IHTMLTextAreaElement.type": value(() => "textarea"),
        "IHTMLTextAreaElement.value": value(function () { return nullIfEmpty(ownValue(this, el => el.textContent)); },
                                            function (v) { setOwnValue(this, v); }),
        "IHTMLTextAreaElement.defaultValue": value(function () { return nullIfEmpty(this.textContent); },
                                                   function (v) { this.textContent = String(v ?? ""); }),
        "IHTMLTextAreaElement.name": nullableAttr("name"),
        "IHTMLTextAreaElement.readOnly": boolAttr("readonly"),
        "IHTMLTextAreaElement.disabled": boolAttr("disabled"),
        "IHTMLTextAreaElement.form": value(function () { return formOf(this); }),

        "IHTMLScriptElement.type": nullableAttr("type"),
        "IHTMLScriptElement.src": nullableAttr("src"),
        "IHTMLScriptElement.htmlFor": nullableAttr("for"),
        "IHTMLScriptElement.event": nullableAttr("event"),
        "IHTMLScriptElement.defer": boolAttr("defer"),
        "IHTMLScriptElement.text": value(function () { return this.textContent; }, function (v) { this.textContent = String(v ?? ""); }),

        "IHTMLImgElement.align": nullableAttr("align"),
        "IHTMLImgElement.name": nullableAttr("name"),
        "IHTMLImgElement.alt": nullableAttr("alt"),
        "IHTMLImgElement.src": value(function () {
            if (!this.hasAttribute("src"))
                return "";
            const src = this.getAttribute("src");
            return /^blocked::/i.test(src) ? "BLOCKED::" : absoluteUrl(src);
        },
                                     function (v) { this.setAttribute("src", String(v ?? "")); }),
        "IHTMLImgElement.complete": value(function () { return g.__lntImageComplete(this); }),
        "IHTMLImgElement.fileSize": value(function () {
            const src = this.getAttribute("src");
            const url = src ? absoluteUrl(src) : "";
            const file = /^file:/i.test(url) ? N.fileInfo(url) : null;
            return file ? String(file[0]) : ""; /* FIXME: only file: images report their size */
        }),
        "IHTMLImgElement.isMap": boolAttr("ismap"),
        "IHTMLImgElement.width": value(function () { return imageLength(this, 0); }, function (v) { rawSetAttribute(this, "width", String(v)); }),
        "IHTMLImgElement.height": value(function () { return imageLength(this, 1); }, function (v) { rawSetAttribute(this, "height", String(v)); }),

        "IHTMLStyleElement.media": nullableAttr("media"),
        "IHTMLStyleElement.type": nullableAttr("type"),

        "IHTMLTable.rows": value(function () { return elements(tableRows(this)); }),
        "IHTMLTable.tBodies": value(function () { return elements([...this.children].filter(c => c.localName === "tbody")); }),
        "IHTMLTable.tHead": value(function () { return [...this.children].find(c => c.localName === "thead") || null; }),
        "IHTMLTable.tFoot": value(function () { return [...this.children].find(c => c.localName === "tfoot") || null; }),
        "IHTMLTable.cellSpacing": lengthAttr("cellspacing"),
        "IHTMLTable.cellPadding": lengthAttr("cellpadding"),
        "IHTMLTable.bgColor": colorBridge("bgcolor"),
        "IHTMLTable.borderColor": colorBridge("bordercolor"),
        "IHTMLTable.insertRow": method(function (index = -1) {
            const rows = tableRows(this);
            const at = Math.trunc(+index);
            if (at < -1 || at > rows.length)
                failWith(formsE_INVALIDARG);
            const row = this.ownerDocument.createElement("tr");
            const ref = at === -1 || at === rows.length ? null : rows[at];
            if (ref) {
                ref.parentNode.insertBefore(row, ref);
            } else if (rows.length) {
                rows[rows.length - 1].parentNode.appendChild(row);
            } else {
                let body = [...this.children].find(c => c.localName === "tbody");
                if (!body)
                    body = this.appendChild(this.ownerDocument.createElement("tbody"));
                body.appendChild(row);
            }
            return row;
        }),
        "IHTMLTable.deleteRow": method(function (index = -1) {
            const rows = tableRows(this);
            const at = Math.trunc(+index);
            const row = at === -1 ? rows[rows.length - 1] : rows[at];
            if (at < -1 || at >= rows.length)
                failWith(formsE_INVALIDARG);
            if (row)
                row.parentNode.removeChild(row);
        }),
        "IHTMLTable.caption": value(function () { return [...this.children].find(c => c.localName === "caption") || null; }),
        "IHTMLTable.createCaption": method(function () {
            const caption = [...this.children].find(c => c.localName === "caption");
            return caption || this.insertBefore(this.ownerDocument.createElement("caption"), this.firstChild);
        }),
        "IHTMLTable.deleteCaption": method(function () {
            const caption = [...this.children].find(c => c.localName === "caption");
            if (caption)
                this.removeChild(caption);
        }),
        "IHTMLTable.createTHead": method(function () {
            const head = [...this.children].find(c => c.localName === "thead");
            if (head)
                return head;
            let ref = this.firstChild;
            while (ref && (ref.nodeType !== 1 || ref.localName === "caption" || ref.localName === "colgroup"))
                ref = ref.nextSibling;
            return this.insertBefore(this.ownerDocument.createElement("thead"), ref);
        }),
        "IHTMLTable.deleteTHead": method(function () {
            const head = [...this.children].find(c => c.localName === "thead");
            if (head)
                this.removeChild(head);
        }),
        "IHTMLTable.createTFoot": method(function () {
            return [...this.children].find(c => c.localName === "tfoot") || this.appendChild(this.ownerDocument.createElement("tfoot"));
        }),
        "IHTMLTable.deleteTFoot": method(function () {
            const foot = [...this.children].find(c => c.localName === "tfoot");
            if (foot)
                this.removeChild(foot);
        }),

        "IHTMLTableSection.rows": value(function () { return elements([...this.children].filter(c => c.localName === "tr")); }),
        "IHTMLTableSection.align": keywordAttr("align", ALIGN_KEYWORDS),
        "IHTMLTableSection.vAlign": keywordAttr("valign", VALIGN_KEYWORDS),
        "IHTMLTableSection.bgColor": colorBridge("bgcolor", true),
        "IHTMLTableSection.insertRow": method(function (index = -1) {
            const at = Math.trunc(+index);
            if (at < -1 || at > sectionRows(this).length)
                failWith(formsE_INVALIDARG);
            return sectionInsert(this, at);
        }),
        "IHTMLTableSection.deleteRow": method(function (index = -1) {
            const rows = sectionRows(this);
            const at = Math.trunc(+index);
            if (at !== -1 && (at < 0 || at >= rows.length)) {
                if (!rows.length && documentMode(this.ownerDocument) < 9)
                    return;
                failWith(formsE_INVALIDARG);
            }
            sectionDelete(this, at);
        }),
        "IHTMLTableSection3.ch": stringAttr("ch"),
        "IHTMLTableSection3.chOff": stringAttr("choff"),
        "IHTMLTableSection4.ch": stringAttr("char"),
        "IHTMLTableSection4.chOff": stringAttr("charoff"),
        "IHTMLTableSection4.insertRow": method(function (index = -1) {
            const at = Math.trunc(+index);
            if (at < -1 || at > sectionRows(this).length)
                failWith(INDEX_SIZE_STATUS);
            if (documentMode(this.ownerDocument) < 9)
                failWith(UNEXPECTED_STATUS);
            return sectionInsert(this, at);
        }),
        "IHTMLTableSection4.deleteRow": method(function (index = -1) {
            const at = Math.trunc(+index);
            if (at !== -1 && (at < 0 || at >= sectionRows(this).length))
                failWith(INDEX_SIZE_STATUS);
            if (documentMode(this.ownerDocument) < 9)
                failWith(UNEXPECTED_STATUS);
            sectionDelete(this, at);
        }),
        "IHTMLTableCol.span": value(function () {
            const n = parseInt(this.getAttribute("span"), 10);
            return n > 0 ? n : 1;
        }, function (v) {
            const n = Math.trunc(+v);
            if (!(n >= 1 && n <= 1000))
                failWith(formsE_BADVALUE);
            this.setAttribute("span", String(n));
        }),
        "IHTMLTableCol.width": tableLengthAttr("width"),
        "IHTMLTableCol.align": keywordAttr("align", ALIGN_KEYWORDS),
        "IHTMLTableCol.vAlign": keywordAttr("valign", VALIGN_KEYWORDS),
        "IHTMLTableCol2.ch": stringAttr("ch"),
        "IHTMLTableCol2.chOff": stringAttr("choff"),
        "IHTMLTableCol3.ch": stringAttr("char"),
        "IHTMLTableCol3.chOff": stringAttr("charoff"),
        "IHTMLTableRow2.height": tableLengthAttr("height"),
        "IHTMLTableRow3.ch": stringAttr("ch"),
        "IHTMLTableRow3.chOff": stringAttr("choff"),
        "IHTMLTableRow4.ch": stringAttr("char"),
        "IHTMLTableRow4.chOff": stringAttr("charoff"),
        "IHTMLTableRow4.insertCell": method(function (index = -1) {
            const at = Math.trunc(+index);
            if (at < -1 || at > rowCells(this).length)
                failWith(INDEX_SIZE_STATUS);
            if (documentMode(this.ownerDocument) < 9)
                failWith(UNEXPECTED_STATUS);
            return compat["IHTMLTableRow.insertCell"].call(this, 0, [at]);
        }),
        "IHTMLTableRow4.deleteCell": method(function (index = -1) {
            const at = Math.trunc(+index);
            if (at !== -1 && (at < 0 || at >= rowCells(this).length))
                failWith(INDEX_SIZE_STATUS);
            if (documentMode(this.ownerDocument) < 9)
                failWith(UNEXPECTED_STATUS);
            compat["IHTMLTableRow.deleteCell"].call(this, 0, [at]);
        }),
        "IHTMLTableCell2.abbr": stringAttr("abbr"),
        "IHTMLTableCell2.axis": stringAttr("axis"),
        "IHTMLTableCell2.ch": stringAttr("ch"),
        "IHTMLTableCell2.chOff": stringAttr("choff"),
        "IHTMLTableCell2.headers": stringAttr("headers"),
        "IHTMLTableCell2.scope": stringAttr("scope"),
        "IHTMLTableCell3.ch": stringAttr("char"),
        "IHTMLTableCell3.chOff": stringAttr("charoff"),

        "IHTMLTableRow.cells": value(function () { return elements(rowCells(this)); }),
        "IHTMLTableRow.align": nullableAttr("align"),
        "IHTMLTableRow.vAlign": nullableAttr("valign"),
        "IHTMLTableRow.bgColor": colorBridge("bgcolor"),
        "IHTMLTableRow.borderColor": colorBridge("bordercolor"),
        "IHTMLTableRow.rowIndex": value(function () { const table = tableOf(this); return table ? tableRows(table).indexOf(this) : -1; }),
        "IHTMLTableRow.sectionRowIndex": value(function () {
            const parent = this.parentElement;
            return parent ? [...parent.children].filter(c => c.localName === "tr").indexOf(this) : -1;
        }),
        "IHTMLTableRow.insertCell": method(function (index = -1) {
            const cells = rowCells(this);
            const at = Math.trunc(+index);
            if (at < -1 || at > cells.length)
                failWith(formsE_INVALIDARG);
            const cell = this.ownerDocument.createElement("td");
            this.insertBefore(cell, at === -1 || at === cells.length ? null : cells[at]);
            return cell;
        }),
        "IHTMLTableRow.deleteCell": method(function (index = -1) {
            const cells = rowCells(this);
            const at = Math.trunc(+index);
            if (at < -1 || at >= cells.length)
                failWith(formsE_INVALIDARG);
            const cell = at === -1 ? cells[cells.length - 1] : cells[at];
            if (cell)
                this.removeChild(cell);
        }),

        "IHTMLTableCell.cellIndex": value(function () { return this.parentElement ? rowCells(this.parentElement).indexOf(this) : -1; }),
        "IHTMLTableCell.align": nullableAttr("align"),
        "IHTMLTableCell.vAlign": nullableAttr("valign"),
        "IHTMLTableCell.bgColor": colorBridge("bgcolor"),
        "IHTMLTableCell.borderColor": colorBridge("bordercolor"),
        "IHTMLTableCell.width": lengthAttr("width"),
        "IHTMLTableCell.height": lengthAttr("height"),
        "IHTMLTableCell.rowSpan": positiveAttr("rowspan", 1, formsE_INVALIDARG),
        "IHTMLTableCell.colSpan": positiveAttr("colspan", 1, formsE_INVALIDARG),

        "IHTMLLabelElement.htmlFor": stringAttr("for"),

        "IHTMLObjectElement.vspace": numberAttr("vspace", 0),
        "IHTMLObjectElement.hspace": numberAttr("hspace", 0),
        "IHTMLObjectElement.name": nullableAttr("name"),

        "IHTMLAnchorElement.href": value(function () { return linkHref(this); }, function (v) { this.setAttribute("href", String(v ?? "")); }),
        "IHTMLAnchorElement.target": nullableAttr("target"),
        "IHTMLAnchorElement.rel": nullableAttr("rel"),
        "IHTMLAnchorElement.name": nullableAttr("name"),
        "IHTMLAnchorElement.hostname": linkPart("hostname", u => u.hostname),
        "IHTMLAnchorElement.host": linkPart("host", (u, opaque, mode) => opaque || !u.hostname ? "" : mode >= 10 ? u.host : u.hostname + ":" + (u.port || locationPort(u) || "")),
        "IHTMLAnchorElement.port": linkPart("port", u => locationPort(u)),
        "IHTMLAnchorElement.search": linkPart("search", u => u.search),
        "IHTMLAnchorElement.hash": linkPart("hash", u => u.hash),
        "IHTMLAnchorElement.pathname": linkPart("pathname", (u, opaque, mode) => mode < 10 ? u.pathname : u.protocol === "about:" ? "/" + u.pathname : opaque ?? u.pathname),
        "IHTMLAnchorElement.protocol": linkPart("protocol", u => u.protocol),
        "IHTMLAreaElement.href": value(function () { return linkHref(this); }, function (v) { this.setAttribute("href", String(v ?? "")); }),

        "IHTMLMetaElement.name": stringAttr("name"),
        "IHTMLMetaElement.content": stringAttr("content"),
        "IHTMLMetaElement.httpEquiv": stringAttr("http-equiv"),
        "IHTMLFormElement2.acceptCharset": value(function () { return this.hasAttribute("accept-charset") ? this.getAttribute("accept-charset") : "UNKNOWN"; },
                                                 function (v) { this.setAttribute("accept-charset", v === null || v === undefined ? "" : String(v)); }),
        "IHTMLBodyElement.scroll": keywordAttr("scroll", BODY_SCROLL_KEYWORDS),
        "IHTMLFrameSetElement.rows": stringAttr("rows"),
        "IHTMLFrameSetElement.cols": stringAttr("cols"),
        "IHTMLFrameSetElement.name": nullableAttr("name"),
        "IHTMLFrameSetElement.frameBorder": stringAttr("frameborder"),
        "IHTMLFrameSetElement.border": frameLengthAttr("border"),
        "IHTMLFrameSetElement.frameSpacing": frameLengthAttr("framespacing"),
        "IHTMLFrameSetElement.borderColor": colorBridge("bordercolor"),
        "IHTMLMetaElement.url": nullableAttr("url"),
        "IHTMLMetaElement.charset": nullableAttr("charset"),

        "IHTMLFormElement.length": value(function () { return formControls(this).length; }),
        "IHTMLFormElement.elements": value(function () { return documentMode(doc()) < 9 ? this : elements(formControls(this)); }),
        "IHTMLFormElement.item": method(function (name, index) { return collectionItem(formControls(this), name, index); }),
        "IHTMLFormElement._newEnum": value(function () { return tagged(formControls(this), "#enum"); }),
        "IHTMLFormElement.name": nullableAttr("name"),
        "IHTMLFormElement.target": nullableAttr("target"),
        "IHTMLFormElement.action": nullableAttr("action"),
        "IHTMLFormElement.method": value(function () {
            const v = String(this.getAttribute("method") || "").toLowerCase();
            return v === "post" ? "post" : "get";
        }, function (v) {
            const want = String(v ?? "").toLowerCase();
            if (want !== "get" && want !== "post")
                failWith(formsE_INVALIDARG);
            this.setAttribute("method", want);
        }),
        "IHTMLFormElement.encoding": value(function () {
            const v = String(this.getAttribute("enctype") || "").toLowerCase();
            return FORM_ENCODINGS.includes(v) ? v : FORM_ENCODINGS[0];
        }, function (v) {
            const want = String(v ?? "").toLowerCase();
            if (!FORM_ENCODINGS.includes(want))
                failWith(formsE_INVALIDARG);
            this.setAttribute("enctype", want);
        }),

        "IHTMLLinkElement.href": value(function () { return this.hasAttribute("href") ? absoluteUrl(this.getAttribute("href")) : null; },
                                       function (v) { this.setAttribute("href", String(v ?? "")); }),
        "IHTMLLinkElement.rel": nullableAttr("rel"),
        "IHTMLLinkElement.rev": nullableAttr("rev"),
        "IHTMLLinkElement.type": nullableAttr("type"),
        "IHTMLLinkElement.media": nullableAttr("media"),
        "IHTMLLinkElement.disabled": boolAttr("disabled"),
    });
    const attrNameOf = (el, name) => [...realAttributes(el)].map(a => a.name).find(n => n.toLowerCase() === name) || name;
    const dimensionAttr = name => value(function () { return typed(8, this.hasAttribute(name) ? rawAttribute(this, name) : null); }, function (v) {
        if (v === null || v === undefined || v === "") {
            this.removeAttribute(name);
            return;
        }
        const text = String(v).trim();
        const n = parseFloat(text);
        rawSetAttribute(this, name, typeof v === "number" ? String(Math.trunc(v)) : /%$/.test(text) || isNaN(n) ? text : String(Math.trunc(n)));
    });
    const SCROLLING = ["yes", "no", "auto"];
    g.__lntDynamicKeys = o => {
        const keys = Object.keys(Object(o));
        if (isElement(o))
            for (const a of [...realAttributes(o)])
                if (!(a.name in o) && !keys.includes(a.name))
                    keys.push(a.name);
        return keys;
    };
    Object.assign(compat, {
        "IHTMLElement.document": value(function () {
            const w = /^i?frame$/.test(this.localName) ? frameWindow(this) : null;
            return w ? w.document : this.ownerDocument;
        }),
        "IHTMLElement2.tabIndex": value(function () { return +rawAttribute(this, attrNameOf(this, "tabindex")) || 0; },
                                        function (v) { rawSetAttribute(this, attrNameOf(this, "tabindex"), String(Math.trunc(+v || 0))); }),
        "IHTMLDocument2.open": method(function () { this.open(); return g; }),
        "IHTMLTable.align": nullableAttr("align"),
        "IHTMLTable.width": dimensionAttr("width"),
        "IHTMLTable.frame": stringAttr("frame"),
        "IHTMLTable3.summary": stringAttr("summary"),
        "IHTMLFrameBase.scrolling": value(function () {
            const v = (this.getAttribute("scrolling") || "").toLowerCase();
            return SCROLLING.includes(v) ? v : "auto";
        }, function (v) {
            const text = String(v ?? "").toLowerCase();
            if (!SCROLLING.includes(text))
                failWith(0x80070057);
            this.setAttribute("scrolling", text);
        }),
        "IHTMLFrameBase.frameBorder": stringAttr("frameborder"),
        "IHTMLFrameBase.marginHeight": lengthAttr("marginheight"),
        "IHTMLFrameBase.marginWidth": lengthAttr("marginwidth"),
        "IHTMLIFrameElement3.contentDocument": value(function () { const w = frameWindow(this); return w ? w.document : null; }),
        "IHTMLIFrameElement2.height": dimensionAttr("height"),
        "IHTMLIFrameElement2.width": dimensionAttr("width"),
    });
    /* The namespaces of a document as measured on Windows 11 on 2026-12-14, mode 9 */
    const namespaceInfos = new WeakMap(), namespaceCollections = new WeakMap();
    let namespaceFallback = null;
    const namespaceList = collection => namespaceInfos.get(collection) || [];
    const namespaceItem = function (key) {
        const list = namespaceList(this);
        const info = typeof key === "string" ? list.find(n => n.name === key) : list[Math.trunc(Number(key))];
        if (!info)
            reflectFail(0x80070057);
        return info;
    };
    const namespaceAdd = function (name, urn) {
        const proto = typeof engineClass("MSNamespaceInfo") === "function" && engineClass("MSNamespaceInfo").prototype && typeof engineClass("MSNamespaceInfo").prototype === "object" ? engineClass("MSNamespaceInfo").prototype : Object.prototype;
        const info = Object.create(proto);
        for (const [key, text] of [["name", name], ["urn", urn], ["readyState", "complete"]])
            Object.defineProperty(info, key, { configurable: true, enumerable: true, writable: true, value: text == null ? "" : String(text) });
        namespaceList(this).push(info);
        return info;
    };
    const namespacesOf = doc => {
        // below the mode 9 the collection stays what it was (an array of the bridge): only the mode 9 is measured
        if (documentMode(doc && doc.nodeType === 9 ? doc : g.document) < 9)
            return tagged([], "IHTMLNamespaceCollection");
        if (doc !== null && typeof doc === "object" && namespaceCollections.has(doc))
            return namespaceCollections.get(doc);
        const ownProto = typeof engineClass("MSNamespaceInfoCollection") === "function" && engineClass("MSNamespaceInfoCollection").prototype && typeof engineClass("MSNamespaceInfoCollection").prototype === "object";
        /* The window has no interface for the collection in modes 10 and 11 */
        const proto = ownProto ? g.MSNamespaceInfoCollection.prototype : (namespaceFallback || (namespaceFallback = Object.create(Object.prototype)));
        if (!Object.prototype.hasOwnProperty.call(proto, "add")) {
            Object.defineProperty(proto, "length", { configurable: true, enumerable: true, get() { return namespaceList(this).length; } });
            Object.defineProperty(proto, "add", { configurable: true, enumerable: true, writable: true, value: namespaceAdd });
            Object.defineProperty(proto, "item", { configurable: true, enumerable: true, writable: true, value: namespaceItem });
        }
        // called like its item: the target is a bound function, callable and with no own property a Proxy must report
        const collection = new Proxy((function () {}).bind(undefined), {
            apply: (t, self, args) => namespaceItem.apply(namespaceInfos.has(self) ? self : collection, args),
            get: (t, k, r) => Reflect.get(proto, k, r),
            has: (t, k) => k in proto,
            set: () => true,
            ownKeys: () => [],
            getOwnPropertyDescriptor: () => undefined,
            getPrototypeOf: () => proto,
        });
        namespaceInfos.set(collection, []);
        if (doc !== null && typeof doc === "object")
            namespaceCollections.set(doc, collection);
        return collection;
    };
    const sheetOwners = new WeakMap(), sheetObjects = new WeakMap();
    /* One object for the sheet, the styleSheet and the item of document.styleSheets, as IE has one */
    let pageSheetOf = null, rawSheetOf = null;
    const pageSheetOwners = new WeakMap();
    const sheetEdits = new WeakMap();
    /* TODO: a change through the style of a rule is not counted, the view keeps the old declaration */
    const watchSheet = raw => {
        if (sheetEdits.has(raw))
            return;
        sheetEdits.set(raw, 0);
        for (const name of ["insertRule", "deleteRule"]) {
            const method = raw[name];
            if (typeof method === "function")
                Object.defineProperty(raw, name, { configurable: true, writable: true, value: function (...args) {
                    const result = method.apply(this, args);
                    sheetEdits.set(raw, sheetEdits.get(raw) + 1);
                    return result;
                } });
        }
    };
    const sheetEditCount = el => {
        const raw = rawSheetOf && rawSheetOf(el);
        return (raw && sheetEdits.get(raw)) || 0;
    };
    const styleText = el => sheetEditCount(el) ? Array.from(rawSheetOf(el).cssRules, rule => rule.cssText).join("\n") : el.textContent || "";
    const linkedTexts = new Map(), unloadedSheets = new WeakSet();
    const sheetSource = el => {
        if (el.localName === "style")
            return styleText(el);
        const url = resolve(rawAttribute(el, "href") || "");
        if (!url)
            return "";
        if (!linkedTexts.has(url)) {
            let text = null;
            try { text = N.fetch(url); } catch (e) {}
            linkedTexts.set(url, text === null || text === undefined ? "" : String(text));
        }
        return linkedTexts.get(url);
    };
    const activeSheets = d => [...d.querySelectorAll("style,link")].filter(el => {
        const media = rawAttribute(el, "media");
        return (el.localName === "style" || /(^|\s)stylesheet(\s|$)/i.test(rawAttribute(el, "rel") || "")) && el.disabled !== true && (!media || mediaHolds(media));
    });
    /* [object CSSStyleSheet], measured on Windows 11 on 2026-12-13 */
    const sheetTag = Object.create(Object.prototype);
    Object.defineProperty(sheetTag, Symbol.toStringTag, { configurable: true, value: "CSSStyleSheet" });
    const sheetOf = el => {
        if (!sheetObjects.has(el)) {
            const sheet = tagged(Object.create(sheetTag), "IHTMLStyleSheet,IHTMLStyleSheet2,IHTMLStyleSheet4");
            Object.defineProperty(sheet, "addRule", { configurable: true, writable: true,
                value: function (...args) { return compat["IHTMLStyleSheet.addRule"].call(this, 0, args); } });
            Object.defineProperty(sheet, "rules", { configurable: true,
                get() {
                    const list = compat["IHTMLStyleSheet.rules"].call(this, 1, []);
                    const length = () => compat["IHTMLStyleSheetRulesCollection.length"].call(list, 1, []);
                    const item = compat["IHTMLStyleSheetRulesCollection.item"];
                    if (!Object.prototype.hasOwnProperty.call(list, "length"))
                        Object.defineProperty(list, "length", { configurable: true, get: length });
                    return liveIndexed(list, () => Array.from({ length: length() }, (_, i) => item.call(list, 0, [i])));
                } });
            /* The same list as rules, from mode 9 on (documentmode stylesheet_props) */
            if (documentMode(el.ownerDocument || g.document) >= 9)
                Object.defineProperty(sheet, "cssRules", Object.getOwnPropertyDescriptor(sheet, "rules"));
            for (const name of ["href", "title", "type", "media", "disabled", "parentStyleSheet", "owningElement", "readOnly", "imports", "id", "cssText"]) {
                const f = compat["IHTMLStyleSheet." + name];
                if (f && !(name in sheet))
                    Object.defineProperty(sheet, name, { configurable: true, get() { return f.call(this, 1, []); }, set(v) { f.call(this, 2, [v]); } });
            }
            for (const name of ["removeRule", "addImport", "removeImport"])
                if (compat["IHTMLStyleSheet." + name] && !(name in sheet))
                    Object.defineProperty(sheet, name, { configurable: true, writable: true,
                        value: function (...args) { return compat["IHTMLStyleSheet." + name].call(this, 0, args); } });
            sheetOwners.set(sheet, el);
            sheetObjects.set(el, sheet);
        }
        return sheetObjects.get(el);
    };
    const sheetOwner = sheet => sheetOwners.get(sheet);
    const importPattern = /@import\s+(?:url\(\s*(["']?)([^"')]*)\1\s*\)|(["'])([^"']*)\3)[^;{}]*;/g;
    const sheetText = sheet => {
        const owner = sheetOwner(sheet);
        return owner && owner.localName === "style" ? String(owner.textContent || "").replace(/\/\*[^]*?\*\//g, "") : "";
    };
    const sheetImports = sheet => [...sheetText(sheet).matchAll(importPattern)].map(m => m[2] ?? m[4]);
    const importText = url => "@import url(\"" + url + "\");";
    const writeSheet = (sheet, imports, rules) => {
        const owner = sheetOwner(sheet);
        if (owner && owner.localName === "style")
            owner.textContent = imports.map(importText).concat(rules.map(ruleText)).join("\n");
    };
    const importSheets = new WeakMap();
    const importSheet = (parent, url) => {
        const sheet = tagged({}, "IHTMLStyleSheet,IHTMLStyleSheet2,IHTMLStyleSheet4");
        importSheets.set(sheet, { parent, url });
        for (const name of ["href", "parentStyleSheet", "imports"])
            Object.defineProperty(sheet, name, { configurable: true, get() { return compat["IHTMLStyleSheet." + name].call(this, 1, []); } });
        return sheet;
    };
    const sheetRules = sheet => {
        const text = sheetText(sheet).replace(importPattern, "");
        return [...text.matchAll(/([^{}]+)\{([^{}]*)\}/g)].map(m => ({ selector: m[1].trim(), body: m[2].trim() }))
                                                          .filter(r => r.selector);
    };
    const ruleText = r => r.selector + " { " + r.body + (r.body && !r.body.endsWith(";") ? "; }" : " }");
    const setSheetRules = (sheet, rules) => writeSheet(sheet, sheetImports(sheet), rules);
    const ruleObjects = new WeakMap();
    const sheetRule = (sheet, index) => {
        const rule = tagged({}, "IHTMLStyleSheetRule");
        ruleObjects.set(rule, { sheet, index });
        return rule;
    };
    const ruleOf = rule => {
        const ref = ruleObjects.get(rule);
        return ref ? sheetRules(ref.sheet)[ref.index] : undefined;
    };
    const rulesCollection = sheet => {
        const list = tagged({}, "IHTMLStyleSheetRulesCollection");
        ruleObjects.set(list, { sheet, index: -1 });
        return list;
    };
    const sheetElements = d => [...d.querySelectorAll("style,link")].filter(el => el.localName === "style" ||
                                                                          /(^|\s)stylesheet(\s|$)/i.test(el.getAttribute("rel") || ""));
    Object.assign(compat, {
        "IHTMLDocument2.styleSheets": value(function () {
            return tagged(sheetElements(this).map(sheetOf), "IHTMLStyleSheetsCollection,IHTMLStyleSheetsCollection2");
        }),
        "IHTMLDocument2.createStyleSheet": method(function (url) {
            const node = url ? this.createElement("link") : this.createElement("style");
            if (url) { node.setAttribute("rel", "stylesheet"); node.setAttribute("href", String(url)); }
            (this.head || this.documentElement).appendChild(node);
            return sheetOf(node);
        }),
        "IHTMLStyleSheetsCollection.length": value(function () { return this.length; }),
        "IHTMLStyleSheetsCollection.item": method(function (index) {
            const found = typeof index === "number" ? this[Math.trunc(index)]
                        : this.find(s => sheetOwner(s) && sheetOwner(s).id === String(index));
            if (!found)
                failWith(0x80070057);
            return found;
        }),
        "IHTMLStyleSheetsCollection._newEnum": value(function () { return tagged([...this], "#enum"); }),
        "IHTMLStyleElement.styleSheet": value(function () { return sheetOf(this); }),
        "IHTMLStyleElement2.sheet": value(function () { return sheetOf(this); }),
        "IHTMLStyleSheet.href": value(function () { const i = importSheets.get(this); if (i) return i.url; const o = sheetOwner(this); return o && o.localName === "link" ? o.getAttribute("href") : null; },
                                     function (v) { const o = sheetOwner(this); if (o && o.localName === "link") o.setAttribute("href", String(v ?? "")); }),
        "IHTMLStyleSheet.title": value(function () { const o = sheetOwner(this); return o ? o.getAttribute("title") ?? "" : ""; },
                                      function (v) { const o = sheetOwner(this); if (o) o.setAttribute("title", String(v ?? "")); }),
        "IHTMLStyleSheet.type": value(function () { const o = sheetOwner(this); return (o && o.getAttribute("type")) || "text/css"; }),
        "IHTMLStyleSheet.id": value(function () { const o = sheetOwner(this); return o ? o.id : ""; }),
        "IHTMLStyleSheet.media": value(function () { const o = sheetOwner(this); return o ? o.getAttribute("media") ?? "" : ""; },
                                      function (v) { const o = sheetOwner(this); if (o) o.setAttribute("media", String(v ?? "")); }),
        "IHTMLStyleSheet.disabled": value(function () { const o = sheetOwner(this); return !!o && o.hasAttribute("disabled"); },
                                         function (v) { const o = sheetOwner(this); if (o) v ? o.setAttribute("disabled", "") : o.removeAttribute("disabled"); }),
        "IHTMLStyleSheet.readOnly": value(function () { const o = sheetOwner(this); return !!o && o.localName === "link"; }),
        "IHTMLStyleSheet.owningElement": value(function () { return sheetOwner(this) || null; }),
        "IHTMLStyleSheet.parentStyleSheet": value(function () { const i = importSheets.get(this); return i ? i.parent : null; }),
        "IHTMLStyleSheet.imports": value(function () {
            return tagged(sheetImports(this).map(url => importSheet(this, url)), "IHTMLStyleSheetsCollection,IHTMLStyleSheetsCollection2");
        }),
        "IHTMLStyleSheet.addImport": method(function (url, index = -1) {
            const imports = sheetImports(this), rules = sheetRules(this);
            const at = +index < 0 || +index > imports.length ? imports.length : Math.trunc(+index);
            imports.splice(at, 0, String(url ?? ""));
            writeSheet(this, imports, rules);
            return at;
        }),
        "IHTMLStyleSheet.removeImport": method(function (index) {
            const imports = sheetImports(this), rules = sheetRules(this);
            const at = Math.trunc(+index);
            if (!(at >= 0 && at < imports.length))
                failWith(0x80070057);
            imports.splice(at, 1);
            writeSheet(this, imports, rules);
        }),
        "IHTMLStyleSheet.rules": value(function () { return rulesCollection(this); }),
        "IHTMLStyleSheet.cssText": value(function () {
            const rules = sheetRules(this);
            return rules.length ? rules.map(ruleText).join("\n") : null;
        }, function (v) {
            const o = sheetOwner(this);
            if (o && o.localName === "style")
                o.textContent = v === null || v === undefined ? "" : String(v);
        }),
        "IHTMLStyleSheet.addRule": method(function (selector, style, index = -1) {
            const rules = sheetRules(this);
            const at = +index < 0 || +index > rules.length ? rules.length : Math.trunc(+index);
            rules.splice(at, 0, { selector: String(selector ?? "").trim(), body: String(style ?? "").trim() });
            setSheetRules(this, rules);
            return -1;
        }),
        "IHTMLStyleSheet.removeRule": method(function (index) {
            const rules = sheetRules(this);
            const at = Math.trunc(+index);
            if (!(at >= 0 && at < rules.length))
                failWith(0x80070057);
            rules.splice(at, 1);
            setSheetRules(this, rules);
        }),
        "IHTMLStyleSheetRulesCollection.length": value(function () { const ref = ruleObjects.get(this); return ref ? sheetRules(ref.sheet).length : 0; }),
        "IHTMLStyleSheetRulesCollection.item": method(function (index) {
            const ref = ruleObjects.get(this);
            const at = Math.trunc(+index);
            if (!ref || !(at >= 0 && at < sheetRules(ref.sheet).length))
                failWith(0x80070057);
            return sheetRule(ref.sheet, at);
        }),
        "IHTMLStyleSheetRule.selectorText": value(function () { const r = ruleOf(this); return r ? r.selector : null; }, function (v) {
            const ref = ruleObjects.get(this);
            const rules = ref ? sheetRules(ref.sheet) : [];
            if (!rules[ref ? ref.index : -1])
                failWith(0x80070057);
            rules[ref.index].selector = String(v ?? "").trim();
            setSheetRules(ref.sheet, rules);
        }),
        "IHTMLStyleSheetRule.readOnly": value(function () { const ref = ruleObjects.get(this); const o = ref ? sheetOwner(ref.sheet) : null; return !!o && o.localName === "link"; }),
        /* TODO: IHTMLStyleSheetRule.style needs an IHTMLRuleStyle object backed by the rule's declarations */
    });
    const styleBridge = (() => {
        const NONE = {};
        const E_INVALIDARG = 0x80070057;
        const BAD = Symbol("bad");
        const STYLE_IFACES = "IHTMLStyle,IHTMLStyle2,IHTMLStyle3,IHTMLStyle4,IHTMLStyle5,IHTMLStyle6,IHTMLCSSStyleDeclaration,IHTMLCSSStyleDeclaration2";
        const IFACE = /^IHTML(Style|CSSStyleDeclaration|RuleStyle|CurrentStyle)\d*$/;
        const SIDES = ["top", "right", "bottom", "left"];
        const NUM = /^[-+]?(?:\d+(?:\.\d*)?|\.\d+)$/;
        const LEN = /^[-+]?(?:\d+(?:\.\d*)?|\.\d+)(?:px|em|ex|ch|rem|vw|vh|vmin|vmax|cm|mm|in|pt|pc|%)$/i;
        const ZERO = /^[-+]?(?:0+(?:\.0*)?|\.0+)$/;
        const REPEAT = /^(repeat|no-repeat|repeat-x|repeat-y)$/i, ATTACH = /^(scroll|fixed|local)$/i, POS = /^(left|right|center|top|bottom)$/i;
        const ANIM_KW = /^(none|ease|linear|ease-in|ease-out|ease-in-out|step-start|step-end|infinite|normal|reverse|alternate|alternate-reverse|forwards|backwards|both|running|paused|(cubic-bezier|steps)\(.*\)|[\d.]+m?s|[\d.]+)$/i;

        const kebab = s => s.replace(/[A-Z]/g, c => "-" + c.toLowerCase());
        /* the methods a page sees know the names of its document mode only */
        const rawStyle = o => styleInners.get(o) ?? o;
        const sget = (o, k) => {
            const v = rawStyle(o).getPropertyValue(k);
            if (typeof v === "string" || typeof v === "number")
                return String(v);
            const m = new RegExp("(?:^|;) *" + k + " *: *([^;]*)", "i").exec(String(o.cssText || ""));
            return m ? m[1].trim() : "";
        };
        const sset = (o, k, v) => { if (v == null || v === "") rawStyle(o).removeProperty(k); else rawStyle(o).setProperty(k, String(v)); };
        const skeys = o => pageFunction(o.item) && typeof o.length === "number"
            ? Array.from({ length: o.length }, (_, i) => o.item(i)) : [...o];
        const snapshot = o => skeys(o).map(k => k + ":" + sget(o, k)).join(";");
        const vbstr = v => typed(8, v === "" || v == null ? null : v);
        const isLen = t => LEN.test(t) || ZERO.test(t);
        const ident = t => /^-?[a-z][a-z0-9-]*$/i.test(t) || /^(-ms-)?calc\(/i.test(t);
        const len = (x, L) => {
            if (x == null || x === "") return "";
            const s = String(x).trim();
            if (!s) return "";
            if (L) return NUM.test(s) ? s + "px" : s;
            return isLen(s) || ident(s) ? s : BAD;
        };
        const color = x => typeof x === "number" ? "#" + ((x >>> 0) & 0xffffff).toString(16).padStart(6, "0")
                                                 : x == null ? "" : String(x).trim();
        const split = s => {
            const out = [];
            s = String(s);
            for (let i = 0; i < s.length;) {
                if (/\s/.test(s[i])) { i++; continue; }
                let j = i;
                if (/^url\(/i.test(s.slice(i, i + 4))) {
                    j = i + 4;
                    while (j < s.length && /\s/.test(s[j])) j++;
                    const q = s[j];
                    if (q === '"' || q === "'") {
                        const e = s.indexOf(q, j + 1);
                        j = e < 0 ? -1 : s.indexOf(")", e);
                        j = j < 0 ? s.length : j + 1;
                    } else {
                        while (j < s.length && !(s[j] === ")" && (j + 1 === s.length || /\s/.test(s[j + 1]))))
                            j += s[j] === "\\" ? 2 : 1;
                        j = Math.min(j + 1, s.length);
                    }
                } else {
                    for (let depth = 0; j < s.length && (depth || !/\s/.test(s[j])); j++)
                        depth += s[j] === "(" ? 1 : s[j] === ")" && depth ? -1 : 0;
                }
                out.push(s.slice(i, j));
                i = j;
            }
            return out;
        };
        const decls = s => {
            const out = [];
            let cur = "", q = "";
            for (const c of String(s)) {
                if (q) { if (c === q) q = ""; }
                else if (c === '"' || c === "'") q = c;
                else if (c === ";") { out.push(cur); cur = ""; continue; }
                cur += c;
            }
            out.push(cur);
            return out;
        };
        const collapse = ([t, r, b, l]) => r === l ? (t === b ? (t === r ? t : `${t} ${r}`) : `${t} ${r} ${b}`) : `${t} ${r} ${b} ${l}`;
        const url = (w, L) => {
            const m = /^url\(\s*(["']?)([\s\S]*?)\1\s*\)$/i.exec(w);
            if (!m)
                return w;
            if (L)
                return `url(${m[2].replace(/\(/g, "%28")})`;
            return m[1] || /^(?:[^\s"'()\\]|\\[\s\S])*$/.test(m[2]) ? `url("${m[2]}")` : BAD;
        };

        const KW = {
            "font-weight": "normal bold bolder lighter 100 200 300 400 500 600 700 800 900",
            "font-variant": "normal small-caps",
            "font-style": "normal italic oblique",
            overflow: "visible scroll hidden auto",
            "text-decoration": "none underline overline line-through blink",
            "background-repeat": "repeat no-repeat repeat-x repeat-y",
        };
        for (const s of SIDES)
            KW[`border-${s}-style`] = "none hidden dotted dashed solid double groove ridge inset outset window-inset";
        const kwSet = {};
        for (const k in KW)
            kwSet[k] = new Set((KW[k] + " inherit").split(" "));
        const STYLES = kwSet["border-top-style"];

        const spec = {};
        const def = (kind, list) => {
            for (const item of list.trim().split(/\s+/)) {
                const [name, css] = item.split("=");
                spec[name.toLowerCase()] = { kind, css: css || kebab(name) };
            }
        };
        def("b", `position direction tableLayout borderCollapse wordWrap boxSizing borderSpacing content backgroundClip backgroundSize
                  backgroundOrigin transform transformOrigin transformStyle perspectiveOrigin backfaceVisibility animationName
                  animationDuration animationTimingFunction animationDelay animationIterationCount animationDirection animationPlayState
                  animationFillMode transition transitionProperty transitionDuration transitionTimingFunction transitionDelay columnFill
                  columnSpan columnRuleStyle columns fontFamily font display visibility cursor textAlign textTransform backgroundAttachment
                  backgroundImage clear clip filter outline outlineStyle pageBreakAfter pageBreakBefore pageBreakInside whiteSpace
                  listStyleType listStylePosition listStyleImage overflowX overflowY behavior unicodeBidi imeMode wordBreak lineBreak
                  textJustify textOverflow layoutFlow writingMode textAlignLast textUnderlinePosition emptyCells quotes counterIncrement
                  counterReset captionSide msInterpolationMode=-ms-interpolation-mode textAutospace boxShadow borderRadius
                  styleFloat=float cssFloat=float`);
        def("k", "fontWeight fontVariant fontStyle overflow textDecoration backgroundRepeat borderTopStyle borderRightStyle borderBottomStyle borderLeftStyle");
        def("L", `fontSize backgroundPositionX backgroundPositionY wordSpacing letterSpacing verticalAlign textIndent marginTop marginRight
                  marginBottom marginLeft paddingTop paddingRight paddingBottom paddingLeft borderTopWidth borderRightWidth
                  borderBottomWidth borderLeftWidth width height top left right bottom minHeight minWidth maxHeight maxWidth columnWidth
                  columnGap columnRuleWidth perspective outlineWidth textKashidaSpace zIndex`);
        def("C", "color backgroundColor borderTopColor borderRightColor borderBottomColor borderLeftColor columnRuleColor outlineColor");
        def("N", "lineHeight opacity zoom columnCount orphans widows");

        const prop = (get, put) => (o, kind, args, L) =>
            kind === 1 ? get(o, L) : kind === 2 || kind === 3 ? (put(o, args[0] ?? null, L), undefined) : NONE;
        const special = {};
        const member = (o, lname, kind, args, L) => {
            const sp = special[lname];
            if (sp)
                return sp(o, kind, args, L);
            const s = spec[lname];
            if (!s || kind === 0)
                return NONE;
            if (kind === 1) {
                const v = sget(o, s.css);
                return s.kind === "b" || s.kind === "k" ? v || null : vbstr(v);
            }
            if (kind !== 2 && kind !== 3)
                return NONE;
            const x = args[0] ?? null;
            let v;
            switch (s.kind) {
                case "L": v = len(x, L); break;
                case "C": v = color(x); break;
                case "N": v = x == null ? "" : String(x).trim(); break;
                case "k":
                    v = x == null ? "" : String(x).trim();
                    if (v && !v.toLowerCase().split(/\s+/).every(t => kwSet[s.css].has(t)))
                        v = BAD;
                    break;
                default: v = x == null ? "" : String(x);
            }
            if (v === BAD) {
                if (!L)
                    return undefined;
                sset(o, s.css, "");
                failWith(E_INVALIDARG);
            }
            sset(o, s.css, v);
            return undefined;
        };

        const byCss = {};
        const apply = (o, css, v, L) => {
            const lname = byCss[css];
            if (!lname)
                return void (v && sset(o, css, v));
            try { member(o, lname, 2, [v], L); } catch (e) {}
        };
        special.csstext = prop(
            (o, L) => {
                const ks = skeys(o);
                return ks.length ? ks.map(k => L ? `${k.toUpperCase()}: ${sget(o, k)}` : `${k}: ${sget(o, k)};`).join(L ? "; " : " ") : null;
            },
            (o, x, L) => {
                for (const k of skeys(o))
                    rawStyle(o).removeProperty(k);
                if (x == null)
                    return;
                for (const d of decls(x)) {
                    const i = d.indexOf(":");
                    if (i > 0)
                        apply(o, d.slice(0, i).trim().toLowerCase(), d.slice(i + 1).trim(), L);
                }
            });

        special.zindex = prop(
            (o, L) => {
                const v = sget(o, "z-index");
                return v === "" ? (L ? typed(3, 0) : typed(8, null)) : /^[-+]?\d+$/.test(v) ? typed(3, parseInt(v, 10)) : typed(8, v);
            },
            (o, x, L) => {
                if (x == null || x === "")
                    return sset(o, "z-index", "");
                const v = typeof x === "number" ? String(Math.trunc(x)) : String(x).trim();
                if (/^[-+]?\d+$/.test(v) || /^(auto|inherit)$/i.test(v))
                    sset(o, "z-index", v);
                else if (L)
                    failWith(E_INVALIDARG);
            });

        const lead = v => { const m = /^[-+]?(?:\d+(?:\.\d*)?|\.\d+)/.exec(v); return m ? parseFloat(m[0]) : 0; };
        const putPx = side => (o, x) => sset(o, side, x == null ? "" : `${Math.trunc(+x || 0)}px`);
        for (const side of ["left", "top", "width", "height", "right", "bottom"]) {
            special["pos" + side] = prop(o => lead(sget(o, side)), putPx(side));
            special["pixel" + side] = prop(o => {
                const v = sget(o, side);
                return /^[-+]?(?:\d+(?:\.\d*)?|\.\d+)(px)?$/i.test(v) ? Math.trunc(parseFloat(v)) : 0;
            }, putPx(side));
        }

        for (const flag of ["none", "underline", "overline", "line-through", "blink"]) {
            const words = o => sget(o, "text-decoration").toLowerCase().split(/\s+/).filter(Boolean);
            special["textdecoration" + flag.replace("-", "")] = prop(o => words(o).includes(flag), (o, x) => {
                let t = words(o).filter(w => w !== flag);
                if (x)
                    t = flag === "none" ? ["none"] : t.filter(w => w !== "none").concat(flag);
                sset(o, "text-decoration", t.join(" "));
            });
        }

        const quad = (keys, tok) => prop(
            o => { const v = keys.map(k => sget(o, k)); return v.every(Boolean) ? collapse(v) : null; },
            (o, x, L) => {
                const t = x == null ? [] : split(x);
                if (!t.length)
                    return keys.forEach(k => sset(o, k, ""));
                const v = t.slice(0, 4).map(w => tok(w, L));
                if ((t.length > 4 && !L) || v.includes(BAD)) {
                    if (!L)
                        return;
                    keys.forEach(k => sset(o, k, ""));
                    failWith(E_INVALIDARG);
                }
                const [a, b = a, c = a, d = b] = v;
                [a, b, c, d].forEach((w, i) => sset(o, keys[i], w));
            });
        special.margin = quad(SIDES.map(s => `margin-${s}`), len);
        special.padding = quad(SIDES.map(s => `padding-${s}`), len);
        special.borderwidth = quad(SIDES.map(s => `border-${s}-width`), len);
        special.borderstyle = quad(SIDES.map(s => `border-${s}-style`), w => STYLES.has(w.toLowerCase()) ? w : BAD);
        special.bordercolor = quad(SIDES.map(s => `border-${s}-color`), w => w);

        const parts = (x, L) => {
            const r = { width: "", style: "", color: "" };
            for (const w of split(x)) {
                if (STYLES.has(w.toLowerCase()))
                    r.style = w;
                else if (/^(thin|medium|thick)$/i.test(w) || isLen(w) || NUM.test(w)) {
                    const v = len(w, L);
                    if (v === BAD)
                        return BAD;
                    r.width = v;
                } else
                    r.color = w;
            }
            return r;
        };
        const EMPTY_PARTS = { width: "", style: "", color: "" };
        const sideGet = (o, s) => ["width", "style", "color"].map(p => sget(o, `border-${s}-${p}`)).filter(Boolean).join(" ");
        const borderProp = sides => prop(
            o => { const v = sides.map(s => sideGet(o, s)); return v[0] && v.every(w => w === v[0]) ? v[0] : null; },
            (o, x, L) => {
                const r = x == null || x === "" ? EMPTY_PARTS : parts(x, L);
                if (r === BAD)
                    return;
                for (const s of sides)
                    for (const p of ["width", "style", "color"])
                        sset(o, `border-${s}-${p}`, r[p]);
            });
        special.border = borderProp(SIDES);
        for (const s of SIDES)
            special["border" + s] = borderProp([s]);

        const BG = ["background-color", "background-image", "background-repeat", "background-attachment", "background-position-x", "background-position-y"];
        special.background = prop(
            o => {
                const v = BG.map(k => sget(o, k));
                return [v[0], v[1], v[2], v[3], [v[4], v[5]].filter(Boolean).join(" ")].filter(Boolean).join(" ") || null;
            },
            (o, x, L) => {
                const r = ["", "", "", "", "", ""], pos = [];
                for (const w of x == null ? [] : split(x)) {
                    if (/^url\(/i.test(w) || /^none$/i.test(w)) {
                        const u = url(w, L);
                        if (u === BAD)
                            return;
                        r[1] = u;
                    } else if (REPEAT.test(w)) r[2] = w;
                    else if (ATTACH.test(w)) r[3] = w;
                    else if (POS.test(w) || isLen(w)) pos.push(w);
                    else r[0] = w;
                }
                if (pos.length) {
                    r[4] = pos[0];
                    r[5] = pos[1] || "center";
                }
                BG.forEach((k, i) => sset(o, k, r[i]));
            });
        special.backgroundimage = prop(o => sget(o, "background-image") || null, (o, x, L) => {
            const u = x == null ? "" : url(String(x).trim(), L);
            if (u !== BAD)
                sset(o, "background-image", u);
        });
        special.backgroundposition = prop(
            o => [sget(o, "background-position-x"), sget(o, "background-position-y")].filter(Boolean).join(" ") || null,
            (o, x) => {
                const t = x == null ? [] : split(x);
                sset(o, "background-position-x", t[0] || "");
                sset(o, "background-position-y", t[0] ? t[1] || "center" : "");
            });

        const LS = ["list-style-type", "list-style-image", "list-style-position"];
        special.liststyle = prop(
            (o, L) => {
                const [t, i, p] = LS.map(k => sget(o, k));
                return [t, L || !/^none$/i.test(i) ? i : "", p].filter(Boolean).join(" ") || null;
            },
            (o, x, L) => {
                const r = ["", "", ""];
                for (const w of x == null ? [] : split(x)) {
                    if (/^(inside|outside)$/i.test(w)) r[2] = w;
                    else if (/^url\(/i.test(w)) {
                        const u = url(w, L);
                        if (u === BAD)
                            return;
                        r[1] = u;
                    } else if (/^none$/i.test(w) && !r[1]) r[1] = w;
                    else r[0] = w;
                }
                LS.forEach((k, i) => sset(o, k, r[i]));
            });

        const CR = ["column-rule-width", "column-rule-style", "column-rule-color"];
        special.columnrule = prop(o => CR.map(k => sget(o, k)).filter(Boolean).join(" ") || null, (o, x, L) => {
            const r = x == null || x === "" ? EMPTY_PARTS : parts(x, L);
            if (r !== BAD)
                ["width", "style", "color"].forEach((p, i) => sset(o, CR[i], r[p]));
        });
        special.animation = prop(o => sget(o, "animation") || null, (o, x) => {
            const s = x == null ? "" : String(x).trim();
            sset(o, "animation", s);
            sset(o, "animation-name", s ? split(s).filter(w => !ANIM_KW.test(w)).pop() || "none" : "");
        });
        special.outline = prop((o, L) => sget(o, "outline") || (L ? "" : null), (o, x) => sset(o, "outline", x == null ? "" : String(x)));
        special.clip = prop(o => sget(o, "clip") || null, (o, x, L) => {
            let s = x == null ? "" : String(x).trim();
            const m = /^rect\((.*)\)$/i.exec(s);
            if (m && !L)
                s = `rect(${m[1].split(/[\s,]+/).filter(Boolean).join(", ")})`;
            sset(o, "clip", s);
        });

        special.getattribute = (o, kind, args, L) => {
            if (kind !== 0)
                return NONE;
            if (args[0] == null || args[0] === "")
                failWith(E_INVALIDARG);
            const r = member(o, String(args[0]).toLowerCase(), 1, [], L);
            return r === NONE || r == null ? typed(8, null) : r;
        };
        special.setattribute = (o, kind, args, L) => {
            if (kind !== 0)
                return NONE;
            if (args[0] == null || args[0] === "")
                failWith(E_INVALIDARG);
            member(o, String(args[0]).toLowerCase(), 2, [args[1] ?? null], L);
            return undefined;
        };
        special.removeattribute = (o, kind, args, L) => {
            if (kind !== 0)
                return NONE;
            if (args[0] == null)
                failWith(E_INVALIDARG);
            const before = snapshot(o);
            if (member(o, String(args[0]).toLowerCase(), 2, [null], L) === NONE)
                return false;
            return snapshot(o) !== before;
        };

        for (const [lname, s] of Object.entries(spec))
            if (!(s.css in byCss))
                byCss[s.css] = lname;
        Object.assign(byCss, {
            background: "background", "background-position": "backgroundposition", margin: "margin", padding: "padding",
            border: "border", "border-width": "borderwidth", "border-style": "borderstyle", "border-color": "bordercolor",
            "list-style": "liststyle", "column-rule": "columnrule", animation: "animation",
        });
        for (const s of SIDES)
            byCss["border-" + s] = "border" + s;

        class CurrentStyle { constructor(el) { this.el = el; } }
        class RuntimeStyle {
            constructor() { this.map = new Map(); }
            getPropertyValue(k) { return this.map.get(String(k).toLowerCase()) || ""; }
            setProperty(k, v) {
                k = String(k).toLowerCase();
                if (v == null || v === "") this.map.delete(k); else this.map.set(k, String(v));
            }
            removeProperty(k) { const v = this.getPropertyValue(k); this.map.delete(String(k).toLowerCase()); return v; }
            get length() { return this.map.size; }
            item(i) { return [...this.map.keys()][i] || ""; }
            [Symbol.iterator]() { return this.map.keys(); }
        }
        const runtimes = new WeakMap(), currents = new WeakMap();

        const BLOCK = new Set(`html body div p h1 h2 h3 h4 h5 h6 form blockquote pre address center dl dt dd fieldset hr noframes
                               frameset menu dir ul ol article section nav aside header footer main figure figcaption legend`.split(/\s+/));
        const DISPLAY = { li: "list-item", table: "table", caption: "table-caption", tr: "table-row", td: "table-cell", th: "table-cell",
                          thead: "table-header-group", tbody: "table-row-group", tfoot: "table-footer-group", col: "table-column",
                          colgroup: "table-column-group", head: "none", script: "none", style: "none", title: "none", meta: "none",
                          link: "none", base: "none" };
        const pageDisplay = el => ({ dialog: el.hasAttribute("open") ? "block" : "none", details: "block", summary: "list-item" })[tag(el)];
        const LAYOUT = new Set("html body table td th tr img input button select textarea iframe frame frameset hr marquee object embed applet fieldset legend".split(" "));
        const INIT = {
            position: "static", float: "none", color: "#000000", "background-color": "transparent", "font-family": "Times New Roman",
            "font-style": "normal", "font-variant": "normal", "font-weight": "400", "font-size": "12pt", "background-image": "none",
            "background-position-x": "0%", "background-position-y": "0%", "background-repeat": "repeat", "background-attachment": "scroll",
            "text-align": "left", "text-decoration": "none", visibility: "inherit", "z-index": "auto", "letter-spacing": "normal",
            "word-spacing": "normal", "line-height": "normal", "text-indent": "0pt", "vertical-align": "baseline", clear: "none",
            "list-style-type": "disc", "list-style-position": "outside", "list-style-image": "none", overflow: "visible",
            "overflow-x": "visible", "overflow-y": "visible", "page-break-before": "auto", "page-break-after": "auto", cursor: "auto",
            "table-layout": "auto", "border-collapse": "separate", direction: "ltr", "text-transform": "none", "white-space": "normal",
            "min-width": "auto", "min-height": "auto", "max-width": "none", "max-height": "none", zoom: "normal", "word-wrap": "normal",
            "word-break": "normal", "text-overflow": "clip", "unicode-bidi": "normal", "writing-mode": "lr-tb", "layout-flow": "horizontal",
            "ime-mode": "auto", opacity: "1", width: "auto", height: "auto",
        };
        for (const s of SIDES)
            Object.assign(INIT, { [s]: "auto", [`margin-${s}`]: "0px", [`padding-${s}`]: "0px", [`border-${s}-width`]: "medium",
                                  [`border-${s}-style`]: "none", [`border-${s}-color`]: "#000000" });
        const tag = el => String(el.localName || "").toLowerCase();
        const INHERITED = new Set(`color cursor direction font-family font-size font-style font-variant font-weight letter-spacing line-height
                                   list-style-image list-style-position list-style-type text-align text-indent text-transform visibility
                                   white-space word-break word-spacing word-wrap writing-mode border-collapse`.split(/\s+/));
        /* the rules of a sheet in order: the sheets that @import names are not read */
        const parsedSheets = new Map();
        const parseRules = text => {
            const rules = [];
            let at = 0;
            const block = () => {
                let depth = 1, quote = "", start = at;
                for (; at < text.length && depth; at++) {
                    const c = text[at];
                    if (quote) { if (c === quote) quote = ""; }
                    else if (c === '"' || c === "'") quote = c;
                    else if (c === "{") depth++;
                    else if (c === "}") depth--;
                }
                return text.slice(start, depth ? at : at - 1);
            };
            while (at < text.length) {
                const next = text.slice(at).search(/[;{]/);
                if (next < 0)
                    break;
                const head = text.slice(at, at + next).trim(), open = text[at + next] === "{";
                at += next + 1;
                if (!open)
                    continue;
                const body = block(), media = /^@media\b(.*)$/is.exec(head);
                if (media)
                    rules.push(...parseRules(body).map(rule => ({ ...rule, media: [media[1].trim(), ...(rule.media || [])] })));
                else if (head && head[0] !== "@")
                    for (const selector of head.split(/,(?![^(\[]*[)\]])/))
                        rules.push({ selector: selector.trim(), body });
            }
            return rules;
        };
        const declared = new Map();
        const declarations = body => {
            if (!declared.has(body)) {
                const plain = new RuntimeStyle(), important = new RuntimeStyle();
                for (const d of decls(body)) {
                    const i = d.indexOf(":"), v = d.slice(i + 1).replace(/!\s*important\s*$/i, "");
                    if (i > 0)
                        apply(v.length === d.length - i - 1 ? plain : important, d.slice(0, i).trim().toLowerCase(), v.trim(), documentMode(doc()) < 9);
                }
                declared.set(body, { plain, important });
            }
            return declared.get(body);
        };
        const weight = selector => {
            const bare = selector.replace(/\[[^\]]*\]/g, ".x").replace(/::[\w-]+/g, " x ").replace(/:not\(|\)/g, " ");
            const count = pattern => (bare.match(pattern) || []).length;
            return count(/#[\w-]+/g) * 1e6 + count(/[.:][\w-]+/g) * 1e3 + count(/(^|[\s>+~])[a-z][\w-]*/gi);
        };
        const parsedSheet = text => {
            if (!parsedSheets.has(text))
                parsedSheets.set(text, { rules: parseRules(text.replace(/\/\*[^]*?\*\/|<!--|-->/g, "")), byName: new Map() });
            return parsedSheets.get(text);
        };
        const rulesFor = (sheet, k) => {
            let list = sheet.byName.get(k);
            if (!list) {
                list = [];
                for (const rule of sheet.rules) {
                    const own = declarations(rule.body), which = own.important.getPropertyValue(k) ? "important" : "plain", v = own[which].getPropertyValue(k);
                    if (v)
                        list.push({ rule, which, v });
                }
                sheet.byName.set(k, list);
            }
            return list;
        };
        /* what the tree alone decides, until the tree or the address of the page changes */
        const treeStyles = new WeakMap();
        const treeStyle = d => {
            const watch = renderWatch(d);
            if (watch.observer)
                noteRecords(watch, watch.observer.takeRecords());
            let style = treeStyles.get(d);
            if (!style || !watch.observer || style.version !== watch.version || style.url !== pageUrl.href) {
                const owners = [...d.querySelectorAll("style,link")].filter(owner =>
                    tag(owner) !== "link" || /(^|\s)stylesheet(\s|$)/i.test(rawAttribute(owner, "rel") || ""));
                style = { version: watch.version, url: pageUrl.href, matches: new WeakMap(),
                          sheets: owners.map(owner => ({ owner, media: rawAttribute(owner, "media"), sheet: null })) };
                treeStyles.set(d, style);
            }
            return style;
        };
        const ruleMatches = (style, el, selector) => {
            const test = () => { try { return el.matches(selector); } catch (e) { return false; } };
            if (selector.includes(":"))
                return test();
            let known = style.matches.get(el);
            if (!known)
                style.matches.set(el, known = new Map());
            if (!known.has(selector))
                known.set(selector, test());
            return known.get(selector);
        };
        const ruled = (el, k) => {
            const d = el.ownerDocument, found = { plain: "", important: "" }, at = { plain: -1, important: -1 };
            if (!d || !d.querySelectorAll || !el.isConnected)
                return found;
            const style = treeStyle(d);
            for (const entry of style.sheets) {
                if (entry.owner.disabled === true || entry.media && !mediaHolds(entry.media))
                    continue;
                entry.sheet ??= parsedSheet(sheetSource(entry.owner));
                for (const { rule, which, v } of rulesFor(entry.sheet, k)) {
                    if (rule.media && !rule.media.every(mediaHolds))
                        continue;
                    if (ruleMatches(style, el, rule.selector) && (rule.weight ??= weight(rule.selector)) >= at[which]) {
                        at[which] = rule.weight;
                        found[which] = v;
                    }
                }
            }
            return found;
        };
        const declaredValue = (el, k) => {
            const rt = runtimes.get(el), over = rt && rt.getPropertyValue(k);
            if (over)
                return over;
            const rules = ruled(el, k);
            return rules.important || (el.style ? sget(el.style, k) : "") || rules.plain;
        };
        const inl = (el, k) => {
            let v = declaredValue(el, k);
            for (let up = el.parentNode; (v === "inherit" || !v && INHERITED.has(k)) && up && up.nodeType === 1; up = up.parentNode)
                v = declaredValue(up, k);
            return v === "inherit" ? "" : v;
        };
        const cv = (el, k) => inl(el, k) || (k === "display" ? browserPage && pageDisplay(el) || DISPLAY[tag(el)] || (BLOCK.has(tag(el)) ? "block" : "inline") : INIT[k] || "");
        const cquad = keys => el => collapse(keys.map(k => cv(el, k)));
        const cspecial = {
            fontweight: el => {
                const v = cv(el, "font-weight").toLowerCase();
                return typed(3, { normal: 400, bold: 700, bolder: 700, lighter: 100 }[v] || parseInt(v, 10) || 400);
            },
            zindex: el => { const v = cv(el, "z-index"); return /^[-+]?\d+$/.test(v) ? typed(3, parseInt(v, 10)) : typed(8, v); },
            stylefloat: el => /^(absolute|fixed)$/i.test(cv(el, "position")) ? "none" : cv(el, "float"),
            overflowx: el => inl(el, "overflow-x") || inl(el, "overflow") || "visible",
            overflowy: el => inl(el, "overflow-y") || inl(el, "overflow") || "visible",
            filter: el => inl(el, "filter") || null,
            clip: el => cv(el, "clip") || "auto",
            haslayout: el => LAYOUT.has(tag(el)) || /^(absolute|fixed)$/i.test(cv(el, "position")) || cv(el, "float") !== "none" ||
                             cv(el, "width") !== "auto" || cv(el, "height") !== "auto" || inl(el, "zoom") !== "" || cv(el, "display") === "inline-block",
            isblock: el => /^(block|list-item|table)/i.test(cv(el, "display")),
            margin: cquad(SIDES.map(s => `margin-${s}`)),
            padding: cquad(SIDES.map(s => `padding-${s}`)),
            borderwidth: cquad(SIDES.map(s => `border-${s}-width`)),
            borderstyle: cquad(SIDES.map(s => `border-${s}-style`)),
            bordercolor: cquad(SIDES.map(s => `border-${s}-color`)),
        };
        cspecial.cssfloat = cspecial.stylefloat;
        for (const s of SIDES)
            cspecial["clip" + s] = () => typed(8, "auto");
        const current = (c, lname, kind, args, L) => {
            if (lname === "getattribute" && kind === 0) {
                if (args[0] == null)
                    failWith(E_INVALIDARG);
                const r = current(c, String(args[0]).toLowerCase(), 1, [], L);
                return r === NONE || r == null ? typed(8, null) : r;
            }
            if (kind !== 1)
                return NONE;
            const f = cspecial[lname];
            if (f)
                return f(c.el, L);
            const s = spec[lname];
            if (!s)
                return NONE;
            const v = cv(c.el, s.css);
            return s.kind === "b" || s.kind === "k" ? v || null : vbstr(v);
        };

        const fn = (o, iface, name, kind, args) => {
            if (o === null || typeof o !== "object" || !IFACE.test(iface))
                return NONE;
            const lname = String(name).toLowerCase();
            const L = documentMode(doc()) < 9;
            if (o instanceof CurrentStyle)
                return current(o, lname, kind, args, L);
            if (!pageFunction(o.getPropertyValue))
                return NONE;
            return member(o, lname, kind, args, L);
        };
        fn.NONE = NONE;
        fn.valid = (css, v) => {
            const o = new RuntimeStyle();
            apply(o, css, v, false);
            return o.length > 0;
        };
        fn.current = el => {
            let c = currents.get(el);
            if (!c)
                currents.set(el, c = tagged(new CurrentStyle(el), "IHTMLCurrentStyle,IHTMLCurrentStyle2,IHTMLCurrentStyle3,IHTMLCurrentStyle4"));
            return c;
        };
        fn.runtime = el => {
            let r = runtimes.get(el);
            if (!r)
                runtimes.set(el, r = tagged(new RuntimeStyle(), STYLE_IFACES));
            return r;
        };
        const rgbText = text => {
            const hex = /^#([0-9a-f]{3}|[0-9a-f]{6})$/i.test(text) ? text.slice(1) : (NAMED_COLORS.get(text.toLowerCase()) || "").slice(1);
            return hex ? "rgb(" + (hex.length === 3 ? [...hex].map(c => c + c) : hex.match(/../g)).map(c => parseInt(c, 16)).join(", ") + ")" : text;
        };
        fn.covers = css => String(css).toLowerCase() in byCss;
        const computeds = new WeakMap();
        fn.computed = el => {
            let c = el ? computeds.get(el) : null;
            if (!el || c)
                return c;
            const view = fn.current(el);
            const camel = k => String(k).replace(/-([a-z])/g, (m, ch) => ch.toUpperCase());
            const decl = {
                getPropertyValue(name) {
                    const v = styleBridge(view, "IHTMLCurrentStyle", camel(name), 1, []);
                    const text = v === null || v === undefined || v === styleBridge.NONE ? "" : String((typeof v === "object" && "v" in v ? v.v : v) ?? "");
                    return /color$/.test(name) ? rgbText(text) : text;
                },
                setProperty() { failWith(0x80700007); },
                removeProperty() { failWith(0x80700007); },
            };
            computeds.set(el, c = tagged(decl, "IHTMLW3CComputedStyle,IHTMLCSSStyleDeclaration,IHTMLCSSStyleDeclaration2,IHTMLCSSStyleDeclaration3"));
            return c;
        };
        return fn;
    })();

    let uniqueSeed = 0;
    /* a member of the window that the table only reads: a page may replace it, as it may in IE */
    const replaceWindowMember = (name, replacement) => {
        replacedMembers.add(name);
        const own = Object.getOwnPropertyDescriptor(g, name);

        if (own && own.get && own.configurable)
            Object.defineProperty(g, name, { configurable: true, enumerable: own.enumerable, writable: true, value: replacement });
        else
            g[name] = replacement;
    };
    const bridge = (o, iface, name, kind, args) => {
        while (args.length && args[args.length - 1] === undefined)
            args.pop();
        const styled = styleBridge(o, iface, name, kind, args);
        if (styled !== styleBridge.NONE)
            return styled;
        const fix = compat[iface + "." + name];
        if (fix && fix.__lntReadOnly && (kind === 2 || kind === 3) && o === g)
            return replaceWindowMember(name, args[0]);
        if (kind === 1 && o === g && replacedMembers.has(name))
            return g[name];
        if (fix)
            return fix.call(o, kind, args);
        if (/^on[a-z]+$/i.test(name) && name !== "onLine" && kind !== 0)
            return handlerProp(name.toLowerCase()).call(o, kind, args);
        if (o === null || o === undefined)
            missing();
        if (kind === 1) {
            if (!reachable(o, name)) {
                missing();
            }
            return o[name];
        }
        if (kind === 2 || kind === 3) {
            if (!reachable(o, name))
                missing();
            o[name] = args[0];
            return undefined;
        }
        if (!pageFunction(o[name]))
            missing();
        return o[name](...args);
    };
    {
        const wrap = (key, fn) => {
            const base = compat[key];
            if (!base)
                return;
            compat[key] = function (kind, args) { return fn.call(this, base, kind, args); };
        };
        wrap("IHTMLDocument2.createElement", function (base, kind, args) {
            const el = base.call(this.nodeType === 11 ? this.ownerDocument : this, kind, args);
            if (el && el.nodeType === 1)
                createdElements.add(el);
            return el;
        });
        wrap("IHTMLDocument2.location", function (base, kind, args) {
            return this.nodeType === 11 && kind === 1 ? failWith(0x8000FFFF) : base.call(this, kind, args);
        });
        wrap("IHTMLDocument2.body", function (base, kind, args) {
            return this.nodeType === 11 && kind === 1 ? this.querySelector("body") : base.call(this, kind, args);
        });
        wrap("IHTMLWindow2.item", function (base, kind, args) {
            const index = args[0];
            if (kind === 0 && typeof index !== "number" && typeof index !== "string")
                failWith(0x80070057);
            if (kind === 0 && typeof index === "number" && !(index >= 0 && index < frameList().length))
                failWith(0x80020003);
            return base.call(this, kind, args);
        });
        const commentHosts = new WeakMap();
        const attrTarget = node => {
            if (node === null || typeof node !== "object" || node.nodeType !== 8)
                return node;
            let el = commentHosts.get(node);
            if (!el)
                commentHosts.set(node, el = (node.ownerDocument || doc()).createElement("comment"));
            return el;
        };
        for (const key of ["IHTMLElement.setAttribute", "IHTMLElement.getAttribute", "IHTMLElement.removeAttribute",
                           "IHTMLElement4.getAttributeNode", "IHTMLElement.title"])
            wrap(key, function (base, kind, args) { return base.call(attrTarget(this), kind, args); });
        const byIdOrName = (d, id, names) => [...d.querySelectorAll("*")].find(e => e.getAttribute("id") === id || (names && e.getAttribute("name") === id)) || null;
        const perfJSON = method(function () { return documentMode(doc()) < 9 ? failWith(0x8000FFFF) : JSON.parse(JSON.stringify(this)); });
        Object.assign(compat, {
            "IHTMLElement.sourceIndex": value(function () {
                let root = this;
                while (root.parentNode)
                    root = root.parentNode;
                return root.nodeType === 9 || root.nodeType === 11 ? allNodes(root).indexOf(this) : -1;
            }),
            "IHTMLCommentElement.atomic": value(function () { failWith(0x80004001); }), /* FIXME: the value of a comment's atomic flag is not known */
            "IHTMLCommentElement.text": value(function () { return this.nodeType === 10 ? "<!DOCTYPE " + this.name + ">" : "<!--" + this.data + "-->"; }),
            "IHTMLElement.outerHTML": value(function () {
                return this.nodeType === 8 || this.nodeType === 10 ? compat["IHTMLCommentElement.text"].call(this, 1, []) : memberOf(this, "outerHTML");
            }, function (v) { memberOf(this, "outerHTML"); this.outerHTML = v; }),
            "IHTMLCommentElement2.data": value(function () { return this.nodeType === 10 ? "DOCTYPE " + this.name : this.data; },
                                               function (v) { if (this.nodeType === 8) this.data = String(v); }),
            "IHTMLDOMNode.nodeType": value(function () { return this.nodeType === 10 && documentMode(this.ownerDocument || doc()) < 9 ? 8 : this.nodeType; }),
            "IHTMLDOMNode.replaceChild": method(function (n, o) {
                if (!n || !o)
                    failWith(0x80070057);
                return this.replaceChild(n, o);
            }),
            "IHTMLFrameBase.name": nullableAttr("name"),
            "IHTMLDocument3.getElementById": method(function (id) { return byIdOrName(this, String(id), documentMode(this) < 8); }),
            "IHTMLDocument6.getElementById": method(function (id) { return byIdOrName(this, String(id), false); }),
            "IHTMLPerformance.toJSON": perfJSON,
            "IHTMLPerformanceNavigation.toJSON": perfJSON,
            "IHTMLPerformanceTiming.toJSON": perfJSON,
        });
        Object.defineProperty(g, "CollectGarbage", { configurable: true, writable: true, value: () => {} });
        g.__lntFoldName = (o, name) => {
            const lower = String(name).toLowerCase();
            for (let p = o; p; p = Object.getPrototypeOf(p)) {
                const found = Object.getOwnPropertyNames(p).find(k => k.toLowerCase() === lower);
                if (found !== undefined)
                    return found;
            }
            return null;
        };
    }
    const windowFactories = { IHTMLImageElementFactory: ["IHTMLWindow2", "Image"], IHTMLOptionElementFactory: ["IHTMLWindow2", "Option"],
                              IHTMLXMLHttpRequestFactory: ["IHTMLWindow5", "XMLHttpRequest"] };
    g.__lntBridge = (o, iface, name, kind, args) => {
        /* FIXME: a factory kept across a navigation creates in the current document, not in its detached one */
        if (o === undefined && windowFactories[iface])
            o = bridge(g, ...windowFactories[iface], 1, []);
        const result = bridge(o, iface, name, kind, args);
        if (o !== null && typeof o === "object" && o.nodeType === 1 && !/^on[a-z]+$/i.test(name)) {
            if (kind === 2 || kind === 3)
                propertyChanged(o, name);
            else if (kind === 0 && (name === "setAttribute" || name === "removeAttribute") && args.length)
                propertyChanged(o, String(args[0]));
        }
        return result;
    };

    let nextId = 1;
    const renderWatches = new WeakMap();
    /* the rules of a sheet that a script has changed: they are drawn, but are not in the text of the element */
    const changedRules = new WeakMap(), followedSheets = new WeakSet();
    const followRules = (el, sheet) => {
        if (!sheet || followedSheets.has(sheet))
            return sheet;
        followedSheets.add(sheet);
        const follow = (name, change) => {
            const run = sheet[name];
            Object.defineProperty(sheet, name, { configurable: true, writable: true, value: function (...args) {
                const known = changedRules.get(el), rules = known && known.sheet === sheet ? known.rules : [...sheet.cssRules].map(rule => rule.cssText);
                const result = run.apply(sheet, args);
                change(rules, ...args);
                changedRules.set(el, { sheet, rules });
                renderWatch(el.ownerDocument).version++;
                return result;
            } });
        };
        follow("insertRule", (rules, text, at = 0) => rules.splice(at, 0, String(text)));
        follow("deleteRule", (rules, at) => rules.splice(at, 1));
        return sheet;
    };
    const drawnRules = (el, html) => {
        const changed = changedRules.get(el);
        if (!changed || changed.sheet !== el.sheet)
            return html;
        const start = html.indexOf("data-lntid=\"" + lntIds.get(el) + "\""), tag = /^(?:[^>"]|"[^"]*")*>/.exec(html.slice(start));
        const from = start + tag[0].length;
        return html.slice(0, from) + changed.rules.join("\n").replace(/<\/style/gi, "<\\/style") + html.slice(html.indexOf("</style>", from));
    };
    const noteRecords = (watch, records) => {
        if (watch.names)
            for (const record of records)
                for (const node of record.type === "childList" ? record.addedNodes : [record.target])
                    noteNames(watch.names, node, record.type === "childList");
        watch.version += records.length;
        for (const record of records) {
            if (record.type === "childList")
                watch.fields = watch.sheets = null;
            else if (/^(link|style)$/.test((record.target.nodeType === 3 ? record.target.parentNode || {} : record.target).localName))
                watch.sheets = null;
        }
    };
    const renderWatch = doc => {
        let watch = renderWatches.get(doc);
        if (!watch) {
            watch = { observer: null, version: 0, seen: {}, fields: null, sheets: null, names: null };
            try {
                watch.observer = new renderObserverClass(records => noteRecords(watch, records));
                watch.observer.observe(doc, { attributes: true, childList: true, subtree: true, characterData: true });
            } catch (e) {
                watch.observer = null;
            }
            renderWatches.set(doc, watch);
        }
        return watch;
    };
    const renderState = (doc, watch) => {
        const parts = [];
        if (!watch.fields)
            watch.fields = [...doc.querySelectorAll("input,select,textarea")];
        for (const el of watch.fields)
            parts.push(el.localName === "select" ? String(el.selectedIndex) : (el.checked ? "1" : "0") + String(el.value));
        try {
            if (!watch.sheets)
                watch.sheets = [...(doc.styleSheets || [])];
            for (const sheet of watch.sheets)
                parts.push(String((sheet.cssRules || sheet.rules || []).length));
        } catch (e) {
            parts.push("?");
        }
        for (const el of doc.querySelectorAll("style"))
            parts.push(String(sheetEditCount(el)));
        return parts.join("");
    };
    const drawnPage = () => {
        if (!document.documentElement)
            return "";
        for (const el of frameList())
            frameWindow(el);
        let fragment = "";
        try { fragment = pageUrl.hash.length > 1 ? decodeURIComponent(pageUrl.hash.slice(1)) : ""; } catch (e) {}
        const watch = renderWatch(document);
        if (watch.observer)
            noteRecords(watch, watch.observer.takeRecords());
        const target = fragment && (document.getElementById(fragment) ||
                                    [...document.querySelectorAll("a[name]")].find(a => a.getAttribute("name") === fragment));
        const elements = [...document.querySelectorAll("*")];
        if (target)
            target.setAttribute("data-lnt-target", "");
        const rawSet = (el, name, v) => (attributeSet || el.setAttribute).call(el, name, v);
        const rawRemove = (el, name) => (attributeRemove || el.removeAttribute).call(el, name);
        const rawGet = (el, name) => (attributeGet || el.getAttribute).call(el, name);
        const restore = [];
        const stateAttr = (el, name, v) => {
            const old = rawGet(el, name);
            if (old === v)
                return;
            restore.push([el, name, old]);
            if (v === null)
                rawRemove(el, name);
            else
                rawSet(el, name, v);
        };
        /* TODO: text that stands in closed details without an element of its own */
        const boxOf = el => {
            if (foldedAway(el))
                return "shut";
            if (el.localName === "dialog")
                return !el.hasAttribute("open") ? "closed" : modalDialogs.has(el) ? "modal" : "open";
            return el.localName === "details" || el.localName === "summary" ? "block" : null;
        };
        rendered = new Map();
        for (const el of elements) {
            if (!lntIds.has(el)) lntIds.set(el, String(nextId++));
            if (browserPage)
                stateAttr(el, "data-lnt-box", boxOf(el));
            if (browserPage && imagesStarted && !imageStates.has(el) && imageElement(el) && rawAttribute(el, "src"))
                loadImage(el);
            rendered.set(lntIds.get(el), el);
            rawSet(el, "data-lntid", lntIds.get(el));
            if (el.localName === "input") {
                const type = (rawGet(el, "type") || "text").toLowerCase();
                if (type === "checkbox" || type === "radio")
                    stateAttr(el, "checked", el.checked ? "" : null);
                else if (el.value !== undefined)
                    stateAttr(el, "value", String(el.value));
            }
        }
        let html = "<!DOCTYPE html>" + document.documentElement.outerHTML;
        html = html.replace(/(<noscript\b[^>]*>)[^<]*(?=<\/noscript>)/gi, "$1");
        if (browserPage)
            for (const el of elements)
                if (el.localName === "style")
                    html = drawnRules(el, html);
        for (const el of elements)
            rawRemove(el, "data-lntid");
        for (const [el, name, old] of restore.reverse()) {
            if (old === null)
                rawRemove(el, name);
            else
                rawSet(el, name, old);
        }
        if (target)
            target.removeAttribute("data-lnt-target");
        if (watch.observer)
            watch.observer.takeRecords();
        return html;
    };
    /* the observers of a page must not see how it is drawn */
    g.__lntSerialize = () => {
        const watch = browserPage && document.documentElement ? renderWatch(document) : null;
        const observing = watch && Object.getOwnPropertySymbols(document).map(key => document[key]).find(o => o && o.active && o.observers instanceof Set);
        if (!observing)
            return drawnPage();
        for (const el of frameList())
            frameWindow(el);
        observing.active = false;
        try {
            return drawnPage();
        } finally {
            observing.active = true;
        }
    };
    const changedSince = name => {
        if (!document.documentElement)
            return true;
        const watch = renderWatch(document);
        if (!watch.observer)
            return true;
        noteRecords(watch, watch.observer.takeRecords());
        let fragment = "";
        try { fragment = pageUrl.hash; } catch (e) {}
        const state = fragment + "" + renderState(document, watch);
        const last = watch.seen[name];
        watch.seen[name] = { version: watch.version, state };
        return !last || last.version !== watch.version || last.state !== state;
    };
    g.__lntRenderCheck = () => changedSince("render");
    g.__lntMeasureCheck = () => changedSince("measure");
})();
