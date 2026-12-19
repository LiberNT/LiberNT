# PROJECT:     LiberNT cppcheck addon
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check NT lifetimes, wait intervals and byte-copy direction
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
import re
import sys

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
    'FreeHeap', 'FreePool', 'RtlFreeUnicodeStringBuffer',
}

ALLOC_FUNCTIONS = {
    'malloc', 'calloc', 'realloc', 'LocalAlloc', 'GlobalAlloc', 'HeapAlloc',
    'RtlAllocateHeap', 'CoTaskMemAlloc', 'AllocatePool', 'ExAllocatePool',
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



def _released_argument(tok):
    args = _call_args(tok.next)
    index = 2 if tok.str in ("HeapFree", "RtlFreeHeap") else 0
    return args[index] if len(args) > index else None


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


def _retry_replaces_output(store, release):
    loop = release.scope
    if not loop or loop.type != 'For' or store.scope is not loop:
        return False
    end = loop.bodyStart.previous
    if not end.link or end.link.next.str != ';' or end.link.next.next.str != ';' or end.previous.str != ';':
        return False
    first = loop.bodyStart.next
    if first is not store.astOperand1 or first.next.next is not store:
        return False
    cur = release.next.link.next
    while cur and cur != loop.bodyEnd:
        if cur.str in ('return', 'break', 'goto', 'throw', '{', '*') or cur.isName and cur.next.str == '(':
            return False
        cur = cur.next
    return cur is loop.bodyEnd


def _returned_count(toks, store, release, pid):
    for ret in toks[release + 1:]:
        if ret.str in ('goto', 'break', 'continue', 'throw'):
            return None
        if ret.str != 'return':
            continue
        count = ret.next
        if not count.varId or count.next.str != ';' or not count.variable or not count.variable.isLocal:
            return None
        if not re.search(r'(?:^|_)count$|Count$|^[Nn]um(?:[A-Z]|_)', count.str):
            return None
        if any(t.varId == count.varId for t in toks[release:toks.index(ret)]):
            return None
        for tok in reversed(toks[store:release]):
            if tok.varId != count.varId:
                continue
            if tok.previous.str == 'return':
                continue
            if tok.previous.str != '&':
                return None
            arg = tok.previous
            call = arg.astParent
            while call and call.str == ',':
                call = call.astParent
            if not call or call.str != '(' or arg not in _call_args(call):
                return None
            for other in _call_args(call):
                while other and other.str == '(' and other.astOperand2 is None:
                    other = other.astOperand1
                if (other and other.str == '*' and other.previous.str == ')' and other.previous.link
                        and other.previous.link.next.next is other.previous and other.astOperand2
                        and other.astOperand2.varId == pid):
                    return count.str
                if _deref_of_param(other, {pid}) == pid:
                    return count.str
            return None
        return None
    return None


def _walks_list_link(toks, pid):
    for token in reversed(toks):
        if token.str != '=' or not token.astOperand1 or token.astOperand1.varId != pid:
            continue
        address = token.astOperand2
        if not address or address.str != '&':
            return False
        field = address.astOperand1
        return bool(field and field.str == '.' and _deref_of_param(field.astOperand1, {pid}) == pid)
    return False


def _without_cast(node):
    while node and node.str == '(' and node.astOperand2 is None and node.astOperand1 is not node.previous:
        node = node.astOperand1
    return node


def _asserted_status(after, status):
    if after.str == 'ASSERT' and after.next.link:
        expr = after.next.astOperand2
        if (expr and expr.str == '(' and expr.astOperand1 and expr.astOperand1.str == 'NT_SUCCESS'
                and expr.astOperand2 and expr.astOperand2.varId == status):
            return after.next.link.next.next
    if after.str != '(':
        return None
    checked = asserted = False
    cur = after
    while cur and cur.str != ';':
        if cur.str in ('{', '}', 'return', 'goto') or cur.str in ASSIGNMENT_OPS:
            return None
        if cur.str == '>=' and _is_zero(cur.astOperand2):
            value = _without_cast(cur.astOperand1)
            checked = bool(value and value.varId == status)
        if cur.str == 'RtlAssert' and cur.next.str == '(':
            asserted = True
        cur = cur.next
    return cur.next if cur and checked and asserted else None


def _cleanup_releases(label, vid):
    scope = label.scope
    while scope and scope.type != 'Function':
        scope = scope.nestedIn
    if not scope or not vid:
        return False
    cur = label.next
    while cur and cur is not scope.bodyEnd and not (cur.str == label.str and cur.next.str == ':'):
        cur = cur.next
    if not cur or cur is scope.bodyEnd:
        return False
    cur = cur.next.next
    while cur and cur is not scope.bodyEnd:
        if cur.str in ('return', 'goto', 'throw'):
            return False
        if cur.str == 'if' and cur.scope is scope and cur.next.link:
            condition = cur.next.astOperand2
            if condition and condition.str == '!=' and _is_zero(_without_cast(condition.astOperand2)):
                condition = condition.astOperand1
            if condition and condition.varId == vid:
                cur = cur.next.link.next
                if cur.str == '{':
                    cur = cur.next
                break
        if cur.varId == vid:
            return False
        if cur.str in DEALLOC_FUNCTIONS and cur.scope is scope and _is_call(None, cur):
            target = _released_argument(cur)
            if target and target.varId == vid:
                return True
        cur = cur.next
    if not cur or cur.str not in DEALLOC_FUNCTIONS or not _is_call(None, cur):
        return False
    target = _released_argument(cur)
    return bool(target and target.varId == vid)


def _caller_finding(cfg, function, param):
    position = next((int(i) - 1 for i, var in function.argument.items() if var is param), None)
    if position is None:
        return None
    for call in cfg.tokenlist:
        if call.function is not function or not _is_call(cfg, call) or not call.next.link:
            continue
        args = _call_args(call.next)
        if position >= len(args):
            continue
        address = args[position]
        while address and address.str == '(' and address.astOperand2 is None:
            address = address.astOperand1
        if not address or address.str != '&' or not address.astOperand1 or call.next.link.next.str != ';':
            continue
        value = address.astOperand1
        after = call.next.link.next.next
        if not after or after.scope is not call.scope:
            continue
        if after.str in DEALLOC_FUNCTIONS and _is_call(cfg, after):
            target = _released_argument(after)
            if target and value.varId and target.varId == value.varId:
                return 'danglingOutParam'
        assignment = call.next.astParent
        if not assignment or assignment.str != '=' or not assignment.astOperand1:
            continue
        status = assignment.astOperand1.varId
        following = _asserted_status(after, status) if status and value.varId else None
        if (following and following.varId == status and following.next.str == '='
                and _is_call(cfg, following.next.next)):
            uses = _call_args(following.next.next.next)
            if any(arg.varId == value.varId for arg in uses):
                return 'assertOnlyOutput'
        if after.str != 'if':
            continue
        condition = after.next.astOperand2
        if not status or not condition or condition.str != '!=' or not condition.astOperand1 or not condition.astOperand2:
            continue
        if condition.astOperand1.varId != status or condition.astOperand2.str not in ('0', 'ERROR_SUCCESS'):
            continue
        action = after.next.link.next
        if action.str == '{':
            action = action.next
        if action.str == 'return' and action.next.varId == status and value.str == '.':
            return 'danglingOutParam'
        if action.str == 'goto' and _cleanup_releases(action.next, value.varId):
            return 'danglingOutParam'
    return None


def check_dangling_outparam(cfg, addon, report=None, record_resets=False):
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
            pid = _deref_of_param(_released_argument(tok), params)
            if pid is None or pid not in stores:
                continue
            if i < stores[pid]:
                continue
            # look for a rewrite of '*p' after the dealloc
            rewritten = False
            returning = False
            for tok2 in toks[i + 1:]:
                if tok2.str == 'return' and tok2.scope is tok.scope and tok2.previous.str == ';':
                    returning = True
                if returning and tok2.str == ';':
                    break
                if tok2.str in ASSIGNMENT_OPS and _deref_of_param(tok2.astOperand1, params) == pid:
                    rewritten = True
                    break
            var = params[pid]
            name = var.nameToken.str
            message = f"Output '*{name}' is freed without a reset. Check caller ownership on failure."
            if rewritten:
                if record_resets and _is_zero(tok2.astOperand2):
                    report(tok, 'information', message, addon, 'outputReset')
                continue
            if _retry_replaces_output(toks[stores[pid]], tok):
                continue
            if _walks_list_link(toks[:stores[pid]], pid):
                (report or cppcheckdata.reportError)(
                    tok, 'error', f"List link '*{name}' still points to the freed node",
                    addon, 'freedListLink')
                continue
            count = _returned_count(toks, stores[pid], i, pid)
            if count:
                (report or cppcheckdata.reportError)(
                    tok, 'error', f"Returning {count} after freeing its output buffer '*{name}'",
                    addon, 'freedOutputCount')
                continue
            rule = _caller_finding(cfg, scope.function, var)
            if rule == 'assertOnlyOutput':
                message = f"Caller checks only ASSERT before passing freed output '*{name}' to another call"
            (report or cppcheckdata.reportError)(
                tok, 'error' if rule else 'warning', message, addon, rule or 'danglingOutParam')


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


def _variable_by_varid(cfg):
    result = {}
    for var in cfg.variables:
        if var.nameToken is not None and var.nameToken.varId is not None:
            result[var.nameToken.varId] = var
    return result


def _in_unevaluated_operand(tok):
    node = tok
    while node.astParent is not None:
        parent = node.astParent
        if parent.str in ('sizeof', 'alignof', '_Alignof', 'typeof', 'decltype'):
            return True
        if (parent.str == '(' and parent.astOperand1 is not None
                and parent.astOperand1.str in ('sizeof', 'alignof', '_Alignof', 'typeof', 'decltype')):
            return True
        node = parent
    return False


def _array_content_use(tok):
    parent = tok.astParent
    return (parent is not None and parent.str == '[' and parent.astOperand1 is tok
            and tok.previous is not None and tok.previous.str not in ('char', 'short', 'int', 'long', 'float', 'double', 'void'))


def _flatten_args(node):
    if node is None:
        return []
    if node.str == ',':
        return _flatten_args(node.astOperand1) + _flatten_args(node.astOperand2)
    return [node]


def _call_args(lparen):
    return _flatten_args(lparen.astOperand2)


def _arg_varid(node):
    while node is not None:
        if node.varId is not None:
            return node.varId
        if node.astOperand1 is not None and node.str in ('&', '*', '(', ')'):
            node = node.astOperand1
            continue
        return None
    return None


def _is_zero(node):
    return node is not None and node.str in ('0', 'NULL', 'nullptr', "'\\0'")


def _is_sizeof_var(node, vid):
    if node is None:
        return False
    if node.str == 'sizeof' and node.astOperand1 is not None:
        return _arg_varid(node.astOperand1) == vid
    if (node.str == '(' and node.astOperand1 is not None and node.astOperand1.str == 'sizeof'
            and node.astOperand2 is not None):
        return _arg_varid(node.astOperand2) == vid
    return False


def _overwrite_write_positions(toks):
    """Indexes where memset or an NT zero-memory helper overwrites a whole local object."""
    positions = {}
    zero_names = {'RtlSecureZeroMemory', 'SecureZeroMemory', 'RtlZeroMemory', 'ZeroMemory'}
    for i, tok in enumerate(toks):
        if tok.str not in zero_names and tok.str != 'memset':
            continue
        if not _is_call(None, tok) or tok.next is None or tok.next.str != '(':
            continue
        args = _call_args(tok.next)
        if tok.str in zero_names:
            if len(args) != 2:
                continue
            dest, size = args
        else:
            if len(args) != 3 or not _is_zero(args[1]):
                continue
            dest, size = args[0], args[2]
        vid = _arg_varid(dest)
        if vid is not None and _is_sizeof_var(size, vid):
            positions.setdefault(vid, []).append(i)
    return positions


def _writes_and_reads(toks, cfg):
    """Classify tokens by varId into write positions and read positions.

    A token with varId is a write position when it is part of the left hand
    side of an assignment (possibly through member access, indexing or a
    dereference), or when its address is taken explicitly with '&'.
    """
    writes = {}
    reads = {}
    variables = _variable_by_varid(cfg)
    overwrite_writes = _overwrite_write_positions(toks)
    for vid, positions in overwrite_writes.items():
        writes.setdefault(vid, []).extend(positions)
    for i, tok in enumerate(toks):
        if tok.varId is None:
            continue
        if tok.next is not None and tok.next.isSplittedVarDeclEq:
            # cppcheck represents an initialized declaration as a declaration plus an assignment.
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
            var = variables.get(vid)
            if _in_unevaluated_operand(tok):
                continue
            if var is not None and var.isArray and not _array_content_use(tok):
                continue
            reads.setdefault(vid, []).append(i)
    return writes, reads


def check_uninit_goto_cleanup(cfg, addon, report=None):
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
        zeroed = _overwrite_write_positions(toks)

        # the window a cleanup label reaches ends at the first return at its depth
        depths = [0] * len(toks)
        depth = 0
        for i, tok in enumerate(toks):
            if tok.str == '}':
                depth -= 1
            depths[i] = depth
            if tok.str == '{':
                depth += 1

        def window_end(lidx, depths=depths, toks=toks):
            ldepth = depths[lidx]
            for j in range(lidx + 1, len(toks)):
                if toks[j].str == 'return' and depths[j] <= ldepth:
                    return j
            return len(toks)

        # variables local to this function (exclude parameters)
        local_varids = set()
        varnames = {}
        for var in cfg.variables:
            if (var.isLocal and not var.isArgument and var.scope is not None
                    and var.scope.Id == scope.Id and var.nameToken is not None):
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
                direct_test = (depths[first_read] == depths[lidx] and
                               [t.str for t in toks[first_read - 2:first_read]] == ['if', '('] and
                               rtok.next and rtok.next.str in ('.', '->'))
                skipped_zero = any(gidx < pos < lidx for pos in zeroed.get(vid, []))
                level = 'error' if direct_test and skipped_zero else 'warning'
                (report or cppcheckdata.reportError)(
                    rtok, level,
                    f"Cleanup reads '{varnames.get(vid, '?')}' after a goto to '{lname}' can skip initialization",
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
                root = _released_argument(tok)
                if root is not None and root.varId is not None:
                    first = scope.function.argument.get(1)
                    if first and first.nameToken and alias_of.get(root.varId, root.varId) == first.nameToken.varId:
                        result[scope.className] = True
    return result


def check_loop_iterator_uaf(cfg, addon, report=None):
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

            def scan_incr(node, written=written, incr_reads=incr_reads):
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
                    root = _released_argument(tok)
                    if root is not None and root.varId is not None and root.varId in incr_reads:
                        found.setdefault(root.varId, []).append(tok)
            if tok == body_end:
                break
            tok = tok.next

        def exits_before_increment(ftok, scope=scope):
            innermost = ftok.scope
            if innermost is None or innermost.bodyEnd is None:
                return False
            released = _released_argument(ftok)
            cur = ftok.next
            while cur is not None and cur != scope.bodyEnd:
                if cur == innermost.bodyEnd:
                    if innermost.type not in ('If', 'Else') or not innermost.nestedIn:
                        return False
                    innermost = innermost.nestedIn
                if cur.str == 'goto':
                    if cur.scope is not innermost:
                        return False
                    label = cur.next
                    function = scope
                    while function and function.type != 'Function':
                        function = function.nestedIn
                    if not function:
                        return False
                    pos = scope.bodyEnd.next
                    while pos and pos is not function.bodyEnd:
                        if pos.str == label.str and pos.next.str == ':':
                            return True
                        pos = pos.next
                    return False
                if cur.str == 'continue':
                    return False
                if (cur.scope is innermost and cur.str == '=' and cur.astParent is None
                        and cur.astOperand1 and cur.astOperand1.varId == released.varId
                        and cur.astOperand2 and cur.astOperand2.varId
                        and cur.astOperand2.varId != released.varId):
                    return True
                if cur.scope is innermost and cur.str == 'return':
                    return True
                if cur.scope is innermost and cur.str == 'break':
                    owner = innermost
                    while owner and owner.type not in ('For', 'While', 'Do', 'Switch'):
                        owner = owner.nestedIn
                    return owner is scope
                cur = cur.next
            return False

        for ftoks in found.values():
            ftok = next((candidate for candidate in ftoks if not exits_before_increment(candidate)), None)
            if ftok is None:
                continue
            (report or cppcheckdata.reportError)(
                ftok, 'error',
                'Loop iterator is deallocated in the loop body but read again in the loop increment; use a next-pointer captured before the removal',
                addon, 'loopIteratorUaf')


ADDON = 'libernt_checks'


def check_absolute_wait_literal(cfg, addon, report=None):
    positions = {'KeWaitForSingleObject': 4, 'KeWaitForMultipleObjects': 6, 'KeDelayExecutionThread': 2,
                 'NtWaitForSingleObject': 2, 'ZwWaitForSingleObject': 2,
                 'NtDelayExecution': 1, 'ZwDelayExecution': 1}
    for call in cfg.tokenlist:
        if call.str not in positions or not _is_call(cfg, call):
            continue
        args = _call_args(call.next)
        index = positions[call.str]
        if index >= len(args) or args[index].str != '&':
            continue
        local = args[index].astOperand1
        if not local or not local.variable or not local.variable.isLocal:
            continue
        cur = call.previous
        while cur and cur.str not in (';', '{', '}'):
            if cur.varId == local.varId:
                break
            cur = cur.previous
        if not cur or cur.str != ';' or cur.scope is not call.scope:
            continue
        literal = cur.previous
        if not literal.isNumber or literal.previous.str != '=':
            continue
        field = literal.previous.astOperand1
        if (not field or field.str != '.' or not field.astOperand2 or field.astOperand2.str != 'QuadPart'
                or not field.astOperand1 or field.astOperand1.varId != local.varId):
            continue
        try:
            ticks = int(literal.str.rstrip('uUlL'), 0)
        except ValueError:
            continue
        if 10000 <= ticks <= 864000000000:
            (report or cppcheckdata.reportError)(
                literal, 'error', f"{call.str} interprets positive {local.str}.QuadPart as an absolute "
                "deadline in January 1601. Use a negative interval for a relative wait.",
                addon, 'absoluteWaitLiteral')


def check_reversed_byte_copy(cfg, addon, report=None):
    macros = ('REVERSE_BYTES', 'REVERSE_BYTES_SHORT', 'REVERSE_BYTES_QUAD')
    for start in cfg.tokenlist:
        if start.str != '{' or start.macroName not in macros or not start.link:
            continue
        end = start.previous
        if not end or end.str != ';' or not _is_zero(end.previous) or end.previous.previous.str != '=':
            continue
        local = end.previous.previous.astOperand1
        if not local or not local.isName:
            continue
        if local.varId:
            if not local.variable or not local.variable.isLocal:
                continue
        elif (local.previous.str != ';' or not local.previous.previous
              or local.previous.previous.str != local.str or local.previous.previous.scope is not local.scope):
            continue
        addresses = []
        cur = start.next
        while cur and cur is not start.link:
            if cur.str == '&' and cur.astOperand1 and not cur.astOperand2:
                addresses.append(cur.astOperand1)
            cur = cur.next
        if len(addresses) != 2 or addresses[1].varId != local.varId or addresses[1].str != local.str:
            continue
        dest = addresses[0]
        if dest.str != '.' or not dest.astOperand2 or dest.astOperand2.str.lower() != local.str.lower():
            continue
        branch = start.link.next
        if branch and branch.str == ';':
            branch = branch.next
        if not branch or branch.str != 'if':
            continue
        test = branch.next.astOperand2
        if not test or test.str not in ('<', '<=', '>', '>=') or not test.astOperand2:
            continue
        if any(arg and arg.varId == local.varId and arg.str == local.str for arg in (test.astOperand1, test.astOperand2)):
            (report or cppcheckdata.reportError)(
                start, 'error', f"{start.macroName} reads zero from '{local.str}' and overwrites "
                f"'{dest.astOperand2.str}'. The following comparison still uses zero. Check argument order.",
                addon, 'reversedByteCopy')


def run_checks(dumpfile, report=None, record_resets=False):
    data = cppcheckdata.CppcheckData(dumpfile)
    configurations = data.configurations
    if not configurations:
        raise ValueError("cppcheck produced no configuration for " + dumpfile)
    for cfg in configurations:
        check_dangling_outparam(cfg, ADDON, report, record_resets)
        for check in (check_uninit_goto_cleanup, check_loop_iterator_uaf,
                      check_absolute_wait_literal, check_reversed_byte_copy):
            check(cfg, ADDON, report)


def main():
    args = cppcheckdata.ArgumentParser().parse_args()
    for dumpfile in args.dumpfile:
        run_checks(dumpfile)
    sys.exit(cppcheckdata.EXIT_CODE)


if __name__ == '__main__':
    main()
