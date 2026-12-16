/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the members of IE that Wine's documentmode lists and lntweb had nowhere, with the
 *              values measured on Windows 11 on 2026-12-13: the entities and notations of a doctype, Script of a
 *              document, the anchor, image, embed and object members and a recordset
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

function checks() {
    var a, im, em, ob, un, form, r;
    ok(own(DocumentType.prototype, "entities") && own(DocumentType.prototype, "notations")
       && document.doctype.entities === null && document.doctype.notations === null, "a doctype has no entities and no notations");
    ok(own(Document.prototype, "Script") && document.Script === window, "Script of a document is the window");
    a = document.createElement("a");
    r = a.mimeType + "|" + a.nameProp + "|" + a.protocolLong;
    a.href = "http://winetest.example.org/dir/page.html?x#y";
    ok(own(HTMLAnchorElement.prototype, "mimeType") && own(HTMLAnchorElement.prototype, "nameProp") && own(HTMLAnchorElement.prototype, "protocolLong"),
       "mimeType, nameProp and protocolLong are members of HTMLAnchorElement.prototype");
    ok(r === "||", "an anchor without href: " + r);
    ok(a.mimeType === "" && a.nameProp === "page.html?x#y" && a.protocolLong === "HyperText Transfer Protocol",
       "an anchor with an http href: " + a.mimeType + "|" + a.nameProp + "|" + a.protocolLong);
    a.href = "https://winetest.example.org/dir/other.html#frag";
    ok(a.protocolLong === "HyperText Transfer Protocol with Privacy" && a.nameProp === "other.html#frag",
       "an anchor with an https href and a fragment: " + a.protocolLong + "|" + a.nameProp);
    a.href = "file:///C:/dir/file.htm";
    ok(a.protocolLong === "File Protocol" && a.nameProp === "file.htm", "an anchor with a file href: " + a.protocolLong + "|" + a.nameProp);
    im = document.createElement("img");
    r = im.mimeType + "|" + im.fileUpdatedDate + "|" + im.href + "|" + im.nameProp + "|" + im.protocol;
    im.setAttribute("src", "http://winetest.example.org/dir/pic.png");
    ok(own(HTMLImageElement.prototype, "mimeType") && own(HTMLImageElement.prototype, "fileUpdatedDate") && own(HTMLImageElement.prototype, "href")
       && own(HTMLImageElement.prototype, "nameProp") && own(HTMLImageElement.prototype, "protocol"),
       "mimeType, fileUpdatedDate, href, nameProp and protocol are members of HTMLImageElement.prototype");
    ok(r === "||||", "an image without src: " + r);
    ok(im.mimeType === "" && im.fileUpdatedDate === "" && im.href === im.src && im.nameProp === "pic.png" && im.protocol === "HyperText Transfer Protocol",
       "an image with an http src: " + im.mimeType + "|" + im.fileUpdatedDate + "|" + im.href + "|" + im.nameProp + "|" + im.protocol);
    im.setAttribute("src", "data:image/png;base64,AAAA");
    ok(im.protocol === "Unknown Protocol", "the protocol of a data: image: " + im.protocol);
    em = document.createElement("embed");
    r = em.palette + "|" + em.pluginspage;
    em.setAttribute("palette", "foreground");
    em.setAttribute("pluginspage", "http://example.org/plug");
    ok(own(HTMLEmbedElement.prototype, "palette") && own(HTMLEmbedElement.prototype, "pluginspage"), "palette and pluginspage are members of HTMLEmbedElement.prototype");
    ok(r === "|" && em.palette === "foreground" && em.pluginspage === "http://example.org/plug", "palette and pluginspage of an embed: " + r);
    form = document.createElement("form");
    ob = document.createElement("object");
    form.appendChild(ob);
    document.body.appendChild(form);
    ok(own(HTMLObjectElement.prototype, "BaseHref") && own(HTMLObjectElement.prototype, "form") && own(HTMLObjectElement.prototype, "recordset"),
       "BaseHref, form and recordset are members of HTMLObjectElement.prototype");
    ok(ob.BaseHref === document.URL && ob.form === form && ob.recordset === null,
       "BaseHref, form and recordset of an object: " + ob.BaseHref + "|" + ob.form + "|" + ob.recordset);
    un = document.createElement("winetest");
    ok(own(HTMLUnknownElement.prototype, "recordset") && un.recordset === null, "a recordset of an unknown element is null");
    ok(own(HTMLObjectElement.prototype, "namedRecordset") && own(HTMLUnknownElement.prototype, "namedRecordset")
       && ob.namedRecordset("x") === null && un.namedRecordset("x") === null, "namedRecordset with an argument answers null");
    try {
        ob.namedRecordset();
        r = "no exception";
    } catch (e) {
        r = String(e.number);
    }
    ok(r === String(0x8000ffff | 0), "namedRecordset without an argument throws 0x8000ffff: " + r);
}
