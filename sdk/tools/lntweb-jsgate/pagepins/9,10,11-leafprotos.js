/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the leaf prototypes as Wine's documentmode reads them from the mode 9 on: the
 *              members outside the lists of IE are no own members of them, while the chain of the prototypes, the
 *              members of IE, the markup of the serializer and the node methods linkedom calls stay
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function own(object, name) {
    return Object.prototype.hasOwnProperty.call(object, name);
}

function outside(name, members) {
    var proto = window[name] && window[name].prototype, i, member, text = "";
    for (i = 0; i < members.length; i++) {
        member = members[i];
        if (typeof member !== "string" && document.documentMode !== member[1])
            continue;
        member = typeof member === "string" ? member : member[0];
        if (own(proto, member))
            text += " " + member;
    }
    return text;
}

function checks() {
    var mode = document.documentMode, table, i, r, d, b, st, t, at, fr, fw, text = "";
    table = [
        ["Attr", ["isDefaultNamespace", "lookupNamespaceURI", "lookupPrefix", "namespaceURI", "toJSON", "toString"]],
        ["CharacterData", ["after", "before", "remove", "replaceWith", "toJSON"]],
        ["Comment", ["toJSON", "toString"]],
        ["DocumentType", ["toJSON", "toString"]],
        ["Event", ["NONE"]],
        ["HTMLAnchorElement", ["download"]],
        ["HTMLButtonElement", ["disabled"]],
        ["HTMLFrameElement", [["onreadystatechange", 11]]],
        ["HTMLIFrameElement", ["allow", "allowFullscreen", "loading", "referrerPolicy", "srcdoc", ["onreadystatechange", 11]]],
        ["HTMLImageElement", ["sizes", "srcset"]],
        ["HTMLInputElement", ["disabled", ["autofocus", 9], ["placeholder", 9]]],
        ["HTMLLinkElement", ["disabled"]],
        ["HTMLMetaElement", ["media"]],
        ["HTMLScriptElement", ["nomodule", "referrerPolicy", ["async", 9]]],
        ["HTMLSelectElement", ["disabled"]],
        ["HTMLStyleElement", ["disabled", "innerHTML", "innerText"]],
        ["HTMLTextAreaElement", ["disabled", ["placeholder", 9]]]
    ];
    if (window.XMLDocument)
        table.push(["XMLDocument", ["toString"]]);
    for (i = 0; i < table.length; i++) {
        r = outside(table[i][0], table[i][1]);
        ok(r === "", "members outside IE on " + table[i][0] + ".prototype in the mode " + mode + ":" + r);
    }
    if (mode > 9) {
        ok(own(HTMLScriptElement.prototype, "async") && own(HTMLInputElement.prototype, "placeholder") && own(HTMLInputElement.prototype, "autofocus"),
           "async, placeholder and autofocus are members of IE from the mode 10 on");
    }
    ok(own(Attr.prototype, "value") && own(CharacterData.prototype, "data") && own(Comment.prototype, "text") && own(DocumentType.prototype, "name"),
       "the members of IE stay on the node prototypes");
    ok(own(HTMLImageElement.prototype, "src") && own(HTMLAnchorElement.prototype, "href") && own(HTMLButtonElement.prototype, "name")
       && own(HTMLScriptElement.prototype, "src") && own(HTMLIFrameElement.prototype, "src") && own(HTMLMetaElement.prototype, "content"),
       "the members of IE stay on the element prototypes");
    ok(Object.getPrototypeOf(CharacterData.prototype) === Node.prototype && Object.getPrototypeOf(Text.prototype) === CharacterData.prototype
       && Object.getPrototypeOf(Comment.prototype) === CharacterData.prototype && Object.getPrototypeOf(Attr.prototype) === Node.prototype
       && Object.getPrototypeOf(DocumentType.prototype) === Node.prototype && Object.getPrototypeOf(HTMLImageElement.prototype) === HTMLElement.prototype,
       "the chain of the prototypes is as it was");
    t = document.createTextNode("a");
    ok(typeof t.remove === "function" && typeof t.replaceWith === "function", "a text node still has the node methods of linkedom");
    document.body.appendChild(t);
    document.body.removeChild(t);
    ok(!t.isConnected, "removeChild of a text node works");
    document.body.appendChild(t);
    t.remove();
    ok(!t.isConnected, "remove of a text node works");
    d = document.createElement("div");
    d.setAttribute("title", "a\"b");
    d.innerHTML = "x<!--c-->";
    r = d.outerHTML;
    ok(r === "<div title=\"a&quot;b\">x<!--c--></div>", "the markup of an element keeps its attributes: " + r);
    r = document.createComment("c").toString();
    ok(r === "[object Comment]", "toString of a comment: " + r);
    r = document.doctype.toString();
    ok(r === "[object DocumentType]", "toString of a doctype: " + r);
    at = document.createAttribute("k");
    ok(at.toString() === "[object Attr]" && at.value === "", "a created attribute: " + at + " " + at.value);
    b = document.createElement("button");
    document.body.appendChild(b);
    b.disabled = true;
    ok(b.disabled === true && b.hasAttribute("disabled"), "disabled of a button is reflected");
    b.disabled = false;
    ok(b.disabled === false && !b.hasAttribute("disabled"), "disabled of a button is taken off");
    st = document.createElement("style");
    st.innerHTML = "a{color:red}";
    ok(st.textContent === "a{color:red}", "the innerHTML of a style element is its text");
    st.innerText = "b{}";
    ok(st.textContent === "b{}", "the innerText of a style element is its text");
    fr = document.createElement("iframe");
    fw = document.createElement("frame");
    if (mode > 10)
        ok(!("onreadystatechange" in fr) && !("onreadystatechange" in fw), "an iframe and a frame have no onreadystatechange in the mode 11");
    else
        ok("onreadystatechange" in fr && "onreadystatechange" in fw, "an iframe and a frame keep onreadystatechange below the mode 11");
    try {
        namespaceChecks();
    } catch (e2) {
        ok(false, "exception in the namespace checks: " + e2);
    }
}

function namespaceChecks() {
    var e = document.createElement("div"), c, a, k;
    e.setAttribute("xmlns", "http://example.org/default");
    e.setAttribute("xmlns:p", "http://example.org/p");
    e.setAttribute("title", "t");
    c = document.createElement("span");
    e.appendChild(c);
    a = e.getAttributeNode("title");
    k = document.createAttribute("k");
    ok(own(Node.prototype, "lookupNamespaceURI") && own(Node.prototype, "lookupPrefix") && own(Node.prototype, "isDefaultNamespace"),
       "the namespace methods are members of Node.prototype");
    ok("lookupNamespaceURI" in a && "lookupPrefix" in a && "isDefaultNamespace" in a, "an attribute has the namespace methods");
    ok(e.lookupNamespaceURI(null) === "http://example.org/default" && e.lookupNamespaceURI("p") === "http://example.org/p"
       && e.lookupNamespaceURI("q") === null, "lookupNamespaceURI of an element: " + e.lookupNamespaceURI(null) + " " + e.lookupNamespaceURI("p") + " " + e.lookupNamespaceURI("q"));
    ok(e.lookupPrefix("http://example.org/p") === "p" && e.lookupPrefix("http://example.org/none") === null,
       "lookupPrefix of an element: " + e.lookupPrefix("http://example.org/p") + " " + e.lookupPrefix("http://example.org/none"));
    ok(e.isDefaultNamespace("http://example.org/default") === true && e.isDefaultNamespace("http://example.org/other") === false,
       "isDefaultNamespace of an element");
    ok(c.lookupNamespaceURI("p") === "http://example.org/p" && c.isDefaultNamespace("http://example.org/default") === true,
       "an element sees the declarations of its ancestors");
    ok(a.lookupNamespaceURI("p") === "http://example.org/p" && a.lookupPrefix("http://example.org/p") === "p" && a.isDefaultNamespace("http://example.org/default") === true,
       "an attribute asks its owner element");
    ok(a.namespaceURI === null && k.namespaceURI === null, "the namespaceURI of an attribute is null: " + a.namespaceURI + " " + k.namespaceURI);
    ok(k.lookupNamespaceURI("p") === null && k.lookupPrefix("http://example.org/p") === null && k.isDefaultNamespace("http://example.org/default") === false,
       "an attribute without an owner element finds nothing");
    ok(document.createTextNode("x").lookupNamespaceURI("p") === null && document.createTextNode("x").isDefaultNamespace("http://example.org/default") === false,
       "a text node finds nothing");
    ok(document.lookupPrefix("http://example.org/none") === null, "lookupPrefix of the document without a declaration");
}
