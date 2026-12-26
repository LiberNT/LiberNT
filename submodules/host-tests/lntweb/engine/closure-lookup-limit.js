import {assert} from "./assert.js"

// A function nested in two functions with a direct eval captures the variables
// of both. Each function is below the limit of 65535, their sum is not, and a
// lookup that no longer fits in the closure must fail the compilation.

function nest(outer, inner, body) {
    const names = (prefix, count) =>
        Array.from({length: count}, (_, i) => prefix + i.toString(36)).join(",")
    try {
        return (0, eval)(`(function (${names("a_", outer)}) {
            return function (${names("b_", inner)}) {
                ${body}
            }
        })`)
    } catch (e) {
        return e
    }
}

for (const body of ["return () => () => { eval(''); return missing }"]) {
    assert(typeof nest(10, 10, body), "function", body)
    assert(nest(33000, 33000, body) instanceof SyntaxError, true, body)
}

// A name of the code around a direct eval, looked up from a nested function
// whose closure is full.
function enclosing(count, own, body) {
    const names = (prefix, count) =>
        Array.from({length: count}, (_, i) => prefix + i.toString(36)).join(",")
    try {
        return Function(names("c_", count), "return eval(arguments[0])")(
            `(function (${names("d_", own)}) { return function () { eval(''); ${body} } })`)
    } catch (e) {
        return e
    }
}
const last = "c_" + (32999).toString(36)
for (const body of [`return ${last}`, `${last} = 1`]) {
    assert(typeof enclosing(10, 10, body), "function", body)
    assert(enclosing(33000, 33000, body) instanceof SyntaxError, true, body)
}
