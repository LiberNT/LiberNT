/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the document type of a page, the first child of the document (dom.c
 *              test_doctype): its parent is the document, the next child is its next sibling and it is the
 *              previous sibling of that child, in every document mode (TextareaInForm)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function checks() {
    var type = document.firstChild, next = document.childNodes[1];
    ok(type !== null && type.nodeType === 10, "the first child of the page is its document type: " + type);
    ok(type.parentNode === document, "the parent of the document type is the document: " + type.parentNode);
    ok(next !== undefined && type.nextSibling === next, "the next sibling of the document type is the second child: " + type.nextSibling);
    ok(next !== undefined && next.previousSibling === type, "the previous sibling of the second child is the document type: " + next.previousSibling);
}
