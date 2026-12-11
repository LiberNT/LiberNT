# PROJECT:     LiberNT cppcheck addon
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Lifetimes checks for NT cleanup idioms cppcheck's valueflow misses
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
#
# Checks over the cppcheck dump interface for the cleanup idioms of NT code:
#  uninitGotoCleanup - local read behind a cleanup label a forward goto
#      reaches before any write (LiberNT PR #2349 seclogon ProfileInfo)
#  danglingOutParam  - allocation stored through *out is freed inside the
#      function without *out being reset (LiberNT PR #2344 nfsd acl.c)
#  loopIteratorUaf   - loop iterator deallocated in the body and read in the
#      increment (LiberNT PR #2349 input CPL list deletion)
# Run as a cppcheck addon: cppcheck --addon=libernt_checks.py ...

import os
import sys
import traceback

# cppcheck does not put its addons directory on sys.path for the addon
try:
    import cppcheckdata
except ImportError:
    _candidates = [
        os.environ.get('CPPCHECKDATA_DIR', ''),
        '/usr/lib/x86_64-linux-gnu/cppcheck/addons',
        '/usr/lib64/cppcheck/addons',
        '/usr/lib/cppcheck/addons',
        '/usr/share/cppcheck/addons',
        '/usr/local/share/cppcheck/addons',
        '/usr/local/lib/cppcheck/addons',
    ]
    for _cand in _candidates:
        if _cand and os.path.isfile(os.path.join(_cand, 'cppcheckdata.py')):
            sys.path.insert(0, _cand)
            break
    import cppcheckdata

# the addon cannot read the library deallocator configuration back from the dump
DEALLOC_FUNCTIONS = {
    'free', 'cfree', 'LocalFree', 'GlobalFree', 'HeapFree', 'RtlFreeHeap',
    'CoTaskMemFree', 'ExFreePool', 'ExFreePoolWithTag', 'ExFreePool2',
    'IoFreeMdl', 'IoFreeIrp', 'IoFreeWorkItem', 'MmFreeContiguousMemory',
    'MmFreeContiguousMemorySpecifyCache', 'MmUnmapIoSpace',
    'MmFreeNonCachedMemory', 'ExDeleteTimer', 'fclose', 'RxFreePool',
    'FreeHeap', 'RtlFreeUnicodeStringBuffer',
}

ALLOC_FUNCTIONS = {
    'malloc', 'calloc', 'realloc', 'LocalAlloc', 'GlobalAlloc', 'HeapAlloc',
    'RtlAllocateHeap', 'CoTaskMemAlloc', 'ExAllocatePool',
    'ExAllocatePoolWithTag', 'ExAllocatePoolWithQuota',
    'ExAllocatePoolWithQuotaTag', 'ExAllocatePoolWithTagPriority',
    'ExAllocatePool2', 'ExAllocatePool3', 'ExAllocatePoolZero',
    'ExAllocatePoolUninitialized', 'ExAllocatePoolQuotaZero',
    'ExAllocatePoolQuotaUninitialized', 'ExAllocatePoolPriorityZero',
    'ExAllocatePoolPriorityUninitialized', 'RxAllocatePoolWithTag',
    'RxAllocatePoolWithTag2',
}

ASSIGNMENT_OPS = {'=', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=', '<<=', '>>='}


def _is_function_scope(scope):
    return scope is not None and scope.type == 'Function'


def _function_scopes(cfg):
    seen = set()
    for scope in cfg.scopes:
        if scope.type == 'Function' and scope.className and scope.Id not in seen:
            seen.add(scope.Id)
            yield scope


def _tokens_in_scope(cfg, scope):
    """Iterate tokens of a function body, from bodyStart to bodyEnd inclusive."""
    if scope.bodyStart is None or scope.bodyEnd is None:
        return
    tok = scope.bodyStart
    while tok is not None:
        yield tok
        if tok == scope.bodyEnd:
            break
        tok = tok.next


def _call_name(tok):
    """If tok is the function-name token of a call, return the name."""
    if tok.isName and tok.next and tok.next.str == '(':
        return tok.str
    return None


def _is_call(cfg, tok):
    """A call (not a declaration or function definition)."""
    name = _call_name(tok)
    if name is None:
        return False
    if tok.function is not None and tok.astParent is None:
        # function definition or declaration name token
        return False
    return tok.astParent is not None or (tok.previous and tok.previous.str in (';', '{', '}', ')', '='))



def _first_arg_root(paren):
    """AST root of the first argument of a call, given its '(' token."""
    root = paren.astOperand2
    while root is not None and root.str == ',' and root.astOperand1 is not None:
        root = root.astOperand1
    return root


def _deref_of_param(tok, param_varids):
    """For a call argument token list start, check for '*p' with p a parameter.
    Returns the parameter varId or None."""
    if tok is None:
        return None
    if tok.str == '*' and tok.astOperand1 is not None:
        inner = tok.astOperand1
        if inner.varId is not None and inner.varId in param_varids:
            return inner.varId
    return None


def check_dangling_outparam(cfg, addon):
    for scope in _function_scopes(cfg):
        if scope.function is None:
            continue
        params = {}
        for var in cfg.variables:
            if var.isArgument and var.scope is not None and var.scope.Id == scope.Id and var.nameToken is not None:
                params[var.nameToken.varId] = var
        if not params:
            continue

        toks = list(_tokens_in_scope(cfg, scope))
        if not toks:
            continue

        # stores of the shape '*p = <expression containing an allocator call>'
        stores = {}  # varId -> index in toks
        for i, tok in enumerate(toks):
            if tok.str in ASSIGNMENT_OPS and tok.astOperand1 is not None:
                lhs = tok.astOperand1
                pid = _deref_of_param(lhs, params)
                if pid is None:
                    continue
                rhs = tok.astOperand2
                # does rhs contain an allocator call?
                contains_alloc = False
                if rhs is not None:
                    stack = [rhs]
                    while stack:
                        node = stack.pop()
                        if node is None:
                            continue
                        if node.str in ALLOC_FUNCTIONS and _is_call(cfg, node):
                            contains_alloc = True
                            break
                        stack.append(node.astOperand1)
                        stack.append(node.astOperand2)
                if contains_alloc:
                    stores.setdefault(pid, i)

        if not stores:
            continue

        # a dealloc of '*p' never rewritten before the end of the function
        for i, tok in enumerate(toks):
            if tok.str not in DEALLOC_FUNCTIONS or not _is_call(cfg, tok):
                continue
            # first argument of the call
            lparen = tok.next
            if lparen is None or lparen.str != '(':
                continue
            argstart = lparen.next
            pid = _deref_of_param(argstart, params)
            if pid is None or pid not in stores:
                continue
            if i < stores[pid]:
                continue
            # look for a rewrite of '*p' after the dealloc
            rewritten = False
            for tok2 in toks[i + 1:]:
                if tok2.str in ASSIGNMENT_OPS and tok2.astOperand1 is not None:
                    if _deref_of_param(tok2.astOperand1, params) == pid:
                        rewritten = True
                        break
            if rewritten:
                continue
            var = params[pid]
            cppcheckdata.reportError(
                tok, 'error',
                "Memory stored to out-parameter '*%s' is freed inside the function without the out-parameter being reset; the caller receives a dangling pointer" % (var.nameToken.str if var.nameToken else '?'),
                addon, 'danglingOutParam')


def _label_definitions(toks):
    """Yield (index, name) for label definitions: a name token directly
    followed by ':' at statement start."""
    labels = {}
    for i, tok in enumerate(toks):
        if not tok.isName or tok.varId is not None:
            continue
        nxt = tok.next
        if nxt is None or nxt.str != ':':
            continue
        prev = tok.previous
        if prev is not None and prev.str in (';', '{', '}', ':'):
            labels.setdefault(tok.str, i)
    return labels


def _writes_and_reads(toks, cfg):
    """Classify tokens by varId into write positions and read positions.

    A token with varId is a write position when it is part of the left hand
    side of an assignment (possibly through member access, indexing or a
    dereference), or when its address is taken explicitly with '&'.
    """
    writes = {}
    reads = {}
    for i, tok in enumerate(toks):
        if tok.varId is None:
            continue
        vid = tok.varId
        is_write = False
        # walk up the ast: if we reach an assignment through '.', '[]', '*'
        # member/deref chains the variable is being written
        node = tok
        while node.astParent is not None:
            parent = node.astParent
            if parent.str in ASSIGNMENT_OPS and parent.astOperand1 is not None:
                # is node in the lhs subtree of the assignment?
                lhs = parent.astOperand1
                cur = node
                while cur is not None and cur != parent:
                    if cur == lhs:
                        is_write = True
                        break
                    cur = cur.astParent
                if is_write:
                    break
            if parent.str in ('++', '--') and parent.astOperand2 is None:
                is_write = True
                break
            if parent.str not in ('.', '[', ']', '*', '->'):
                break
            node = parent
        # address-of: passing &var to anything counts as a potential write
        if not is_write and tok.previous is not None and tok.previous.str == '&' and tok.previous.astOperand2 is None:
            is_write = True
        if is_write:
            writes.setdefault(vid, []).append(i)
        else:
            reads.setdefault(vid, []).append(i)
    return writes, reads


def check_uninit_goto_cleanup(cfg, addon):
    for scope in _function_scopes(cfg):
        toks = list(_tokens_in_scope(cfg, scope))
        if not toks:
            continue
        labels = _label_definitions(toks)
        if not labels:
            continue

        # collect forward gotos: (goto_index, label_index)
        forward = []
        for i, tok in enumerate(toks):
            if tok.str != 'goto' or tok.next is None or not tok.next.isName:
                continue
            lname = tok.next.str
            if lname in labels and i < labels[lname]:
                forward.append((i, labels[lname], lname))
        if not forward:
            continue

        writes, reads = _writes_and_reads(toks, cfg)

        # the window a cleanup label reaches ends at the first return at its depth
        depths = [0] * len(toks)
        depth = 0
        for i, tok in enumerate(toks):
            if tok.str == '}':
                depth -= 1
            depths[i] = depth
            if tok.str == '{':
                depth += 1

        def window_end(lidx):
            ldepth = depths[lidx]
            for j in range(lidx + 1, len(toks)):
                if toks[j].str == 'return' and depths[j] <= ldepth:
                    return j
            return len(toks)

        # variables local to this function (exclude parameters)
        local_varids = set()
        varnames = {}
        for var in cfg.variables:
            if var.isLocal and not var.isArgument and var.scope is not None and var.scope.Id == scope.Id:
                if var.nameToken is not None:
                    local_varids.add(var.nameToken.varId)
                    varnames[var.nameToken.varId] = var.nameToken.str

        reported = set()
        for gidx, lidx, lname in forward:
            for vid in local_varids:
                if vid in reported:
                    continue
                wpos = writes.get(vid, [])
                # a write at or before the goto means the variable may be
                # initialised on the goto path already
                if any(p <= gidx for p in wpos):
                    continue
                end = window_end(lidx)
                rpos = [p for p in reads.get(vid, []) if lidx < p < end]
                if not rpos:
                    continue
                first_read = rpos[0]
                # a write between the label and the read can initialise it
                if any(lidx < p < first_read for p in wpos):
                    continue
                rtok = toks[first_read]
                cppcheckdata.reportError(
                    rtok, 'error',
                    "Variable '%s' is read after label '%s', which a forward goto reaches before any write to the variable; the cleanup path uses it uninitialized" % (varnames.get(vid, '?'), lname),
                    addon, 'uninitGotoCleanup')
                reported.add(vid)


def _helper_free_functions(cfg):
    """Names of file-local functions that deallocate their argument."""
    result = {}
    for scope in _function_scopes(cfg):
        if scope.function is None:
            continue
        arg_varids = set()
        local_varids = set()
        for var in cfg.variables:
            if var.scope is not None and var.scope.Id == scope.Id and var.nameToken is not None:
                if var.isArgument:
                    arg_varids.add(var.nameToken.varId)
                elif var.isLocal:
                    local_varids.add(var.nameToken.varId)
        if not arg_varids:
            continue
        # unlink helpers copy the argument to a local before freeing the node
        alias_of = {}
        for tok in _tokens_in_scope(cfg, scope):
            parent = tok.astParent
            if (tok.varId is not None and tok.varId in local_varids
                    and parent is not None and parent.str == '='
                    and parent.astOperand1 is tok):
                rhs = parent.astOperand2
                if rhs is not None and rhs.varId is not None and rhs.varId in arg_varids:
                    alias_of[tok.varId] = rhs.varId
                elif tok.varId in alias_of:
                    del alias_of[tok.varId]
            if tok.str in DEALLOC_FUNCTIONS and _is_call(cfg, tok):
                lparen = tok.next
                if lparen is None or lparen.str != '(':
                    continue
                root = _first_arg_root(lparen)
                if root is not None and root.varId is not None:
                    if root.varId in arg_varids or root.varId in alias_of:
                        result[scope.className] = True
    return result


def check_loop_iterator_uaf(cfg, addon):
    freeing_helpers = _helper_free_functions(cfg)
    dealloc_names = DEALLOC_FUNCTIONS | set(freeing_helpers)

    for scope in cfg.scopes:
        if scope.type != 'For':
            continue
        if scope.bodyStart is None:
            continue
        # walk backwards from the body to the for keyword
        tok = scope.bodyStart.previous
        depth = 0
        for_tok = None
        while tok is not None:
            if tok.str == ')':
                depth += 1
            elif tok.str == '(':
                depth -= 1
            elif tok.str == 'for' and depth <= 0:
                for_tok = tok
                break
            if tok.str in ('{', '}', ';') and depth <= 0:
                break
            tok = tok.previous
        if for_tok is None or for_tok.next is None or for_tok.next.str != '(':
            continue
        lparen = for_tok.next
        rparen = lparen.link
        if rparen is None:
            continue
        # split header at the two top-level ';'
        semis = []
        t = lparen.next
        while t is not None and t != rparen:
            if t.str == ';' and (t.link is None):
                semis.append(t)
            t = t.next
        if len(semis) < 2:
            continue
        incr_start = semis[1].next
        incr_end = rparen
        # reads using the old iterator value: the increment is walked in
        # evaluation order because destructor-safe iteration macros reassign
        # the iterator before reading it (it = it2, it2 = next(it))
        incr_tokens = []
        t = incr_start
        while t is not None and t != incr_end:
            incr_tokens.append(t)
            t = t.next

        incr_root = None
        if incr_tokens:
            incr_root = incr_tokens[0]
            while incr_root.astParent is not None and incr_root.astParent in incr_tokens:
                incr_root = incr_root.astParent

        incr_reads = set()
        if incr_root is not None:
            written = set()

            def scan_incr(node):
                if node is None:
                    return
                if node.str in ASSIGNMENT_OPS and node.astOperand1 is not None:
                    scan_incr(node.astOperand2)
                    lhs = node.astOperand1
                    if lhs.varId is not None:
                        written.add(lhs.varId)
                        return
                    scan_incr(lhs)
                    return
                if node.varId is not None:
                    if node.varId not in written:
                        incr_reads.add(node.varId)
                    return
                scan_incr(node.astOperand1)
                scan_incr(node.astOperand2)

            scan_incr(incr_root)
        if not incr_reads:
            continue

        # a dealloc of the iterator anywhere in the loop body
        body_end = scope.bodyEnd
        tok = scope.bodyStart
        found = {}
        while tok is not None:
            if tok.str in dealloc_names and _is_call(cfg, tok):
                lparen2 = tok.next
                if lparen2 is not None and lparen2.str == '(':
                    root = _first_arg_root(lparen2)
                    if root is not None and root.varId is not None and root.varId in incr_reads:
                        found[root.varId] = tok
            if tok == body_end:
                break
            tok = tok.next
        for vid, ftok in found.items():
            cppcheckdata.reportError(
                ftok, 'error',
                'Loop iterator is deallocated in the loop body but read again in the loop increment; use a next-pointer captured before the removal',
                addon, 'loopIteratorUaf')


ADDON = 'libernt_checks'


def main():
    parser = cppcheckdata.ArgumentParser()
    args = parser.parse_args()
    for dumpfile in args.dumpfile:
        try:
            data = cppcheckdata.CppcheckData(dumpfile)
        except Exception:
            sys.stderr.write('libernt_checks: cannot load %s:\n%s\n' % (dumpfile, traceback.format_exc()))
            continue
        for cfg in data.configurations:
            for check in (check_dangling_outparam, check_uninit_goto_cleanup, check_loop_iterator_uaf):
                try:
                    check(cfg, ADDON)
                except Exception:
                    sys.stderr.write('libernt_checks: %s failed on %s:\n%s\n' % (check.__name__, dumpfile, traceback.format_exc()))
    sys.exit(cppcheckdata.EXIT_CODE)


if __name__ == '__main__':
    main()
