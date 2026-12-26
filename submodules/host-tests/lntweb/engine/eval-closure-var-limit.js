import {assert} from "./assert.js"

// A direct eval sees the parameters, the local variables and the closure
// variables of the function it is called from, and gets one closure variable
// for each. Their number is stored on 16 bits and was not checked.
// The names differ because a parameter hidden by a later one is not counted.

const n = 32768
const names = (prefix) => Array.from({length: n}, (_, i) => prefix + i.toString(36))
const inner = Function(names("a_").join(","),
    "return function(" + names("b_").join(",") + ") { return eval('b_1') }")()
let threw
try {
    inner(1, 2)
} catch (e) {
    threw = e
}
assert(threw instanceof SyntaxError, true)

assert((function(z) { return eval("z") })(42), 42)
