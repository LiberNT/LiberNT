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
from xml.parsers import expat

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


class _FastToken:
    __slots__ = ('str', 'next', 'previous', 'scope', 'isName', 'isNumber', 'link', 'varId',
                 'variable', 'function', 'astParent', 'astOperand1', 'astOperand2', 'file',
                 'linenr', 'column', 'isSplittedVarDeclEq', 'macroName', '_known_int')

    def __init__(self, attrs):
        self.str = attrs.get('str')
        self.next = None
        kind = attrs.get('type')
        self.isName = kind == 'name'
        self.isNumber = kind == 'number'
        self.varId = int(attrs['varId']) if 'varId' in attrs else None
        # Keep IDs in the reference slots only until finish_configuration links them.
        self.scope = attrs.get('scope')
        self.link = attrs.get('link')
        self.variable = attrs.get('variable')
        self.function = attrs.get('function')
        self.astParent = attrs.get('astParent')
        self.astOperand1 = attrs.get('astOperand1')
        self.astOperand2 = attrs.get('astOperand2')
        self.file = sys.intern(attrs['file']) if attrs.get('file') else None
        self.linenr = int(attrs.get('linenr', '0'))
        self.column = int(attrs.get('column', '0'))
        self.isSplittedVarDeclEq = attrs.get('isSplittedVarDeclEq') == 'true'
        self.macroName = attrs.get('macroName')
        self._known_int = attrs.get('values')

    def getKnownIntValue(self):
        return self._known_int


class _FastScope:
    __slots__ = ('Id', 'className', 'functionId', 'function', 'bodyStartId', 'bodyStart',
                 'bodyEndId', 'bodyEnd', 'nestedInId', 'nestedIn', 'type')

    def __init__(self, attrs):
        self.Id = attrs.get('id')
        self.className = attrs.get('className')
        self.functionId = attrs.get('function')
        self.function = None
        self.bodyStartId = attrs.get('bodyStart')
        self.bodyStart = None
        self.bodyEndId = attrs.get('bodyEnd')
        self.bodyEnd = None
        self.nestedInId = attrs.get('nestedIn')
        self.nestedIn = None
        self.type = attrs.get('type')


class _FastFunction:
    __slots__ = ('Id', 'argumentId', 'argument')

    def __init__(self, attrs):
        self.Id = attrs.get('id')
        self.argumentId = []
        self.argument = {}


class _FastVariable:
    __slots__ = ('Id', 'nameToken', 'scope', 'isArgument', 'isLocal', 'isArray')

    def __init__(self, attrs):
        self.Id = attrs.get('id')
        self.nameToken = attrs.get('nameToken')
        self.scope = attrs.get('scope')
        access = attrs.get('access')
        self.isArgument = access == 'Argument'
        self.isLocal = access == 'Local'
        self.isArray = attrs.get('isArray') == 'true'


class _FastConfiguration:
    __slots__ = ('tokenlist', 'scopes', 'functions', 'variables')

    def __init__(self):
        self.tokenlist = []
        self.scopes = []
        self.functions = []
        self.variables = []


class _FastDumpParser:
    def __init__(self):
        self.configurations = []
        self.idmap = {}
        self.cfg = None
        self.tokens = []
        self.scopes = []
        self.functions = []
        self.variables = []
        self.value_id = None
        self.wait_seen = False
        self.known_ints = {}
        self.current_function = None
        self.in_tokenlist = False
        self.in_scopes = False
        self.in_variables = False
        self.parser = expat.ParserCreate()
        self.parser.StartElementHandler = self.start_element
        self.parser.EndElementHandler = self.end_element

    def start_element(self, name, attrs):
        if name == 'token' and self.in_tokenlist:
            if 'id' in attrs:
                token = _FastToken(attrs)
                self.idmap[attrs['id']] = token
                self.tokens.append(token)
                if not self.wait_seen and token.str in WAIT_APIS:
                    self.wait_seen = True
            return
        if name == 'dump':
            if self.cfg is not None:
                raise ValueError('nested dump configuration')
            self.cfg = _FastConfiguration()
            return
        if self.cfg is None:
            return
        if name == 'tokenlist':
            self.in_tokenlist = True
        elif name == 'scopes':
            self.in_scopes = True
        elif name == 'variables':
            self.in_variables = True
        elif name == 'values' and self.wait_seen:
            self.value_id = attrs.get('id')
        elif name == 'value' and self.value_id and attrs.get('known') == 'true' and 'intvalue' in attrs:
            self.known_ints[self.value_id] = int(attrs['intvalue'])
        elif name == 'scope' and self.in_scopes:
            self.scopes.append(_FastScope(attrs))
        elif name == 'function' and self.in_scopes:
            self.current_function = _FastFunction(attrs)
            self.functions.append(self.current_function)
        elif name == 'arg' and self.current_function is not None:
            self.current_function.argumentId.append((attrs.get('nr'), attrs.get('variable')))
        elif name == 'var' and self.in_variables and attrs.get('nameToken') is not None:
            self.variables.append(_FastVariable(attrs))

    def end_element(self, name):
        if name == 'tokenlist':
            self.in_tokenlist = False
        elif name == 'scopes':
            self.in_scopes = False
        elif name == 'variables':
            self.in_variables = False
        elif name == 'values':
            self.value_id = None
        elif name == 'function':
            self.current_function = None
        elif name == 'dump' and self.cfg is not None:
            self.finish_configuration()

    def finish_configuration(self):
        idmap = self.idmap
        self.idmap = {}
        for objects in (self.scopes, self.functions, self.variables):
            for obj in objects:
                idmap[obj.Id] = obj

        previous = None
        for token in self.tokens:
            token.previous = previous
            if previous is not None:
                previous.next = token
            previous = token
            token.scope = idmap.get(token.scope)
            if token._known_int is not None:
                token._known_int = self.known_ints.get(token._known_int)
            if token.link is not None:
                token.link = idmap.get(token.link)
            if token.variable is not None:
                token.variable = idmap.get(token.variable)
            if token.function is not None:
                token.function = idmap.get(token.function)
            if token.astParent is not None:
                token.astParent = idmap.get(token.astParent)
            if token.astOperand1 is not None:
                token.astOperand1 = idmap.get(token.astOperand1)
            if token.astOperand2 is not None:
                token.astOperand2 = idmap.get(token.astOperand2)

        for scope in self.scopes:
            scope.bodyStart = idmap.get(scope.bodyStartId)
            scope.bodyEnd = idmap.get(scope.bodyEndId)
            scope.nestedIn = idmap.get(scope.nestedInId)
            scope.function = idmap.get(scope.functionId)
        for function in self.functions:
            for number, variable_id in function.argumentId:
                try:
                    function.argument[int(number)] = idmap.get(variable_id)
                except (TypeError, ValueError):
                    continue
        for variable in self.variables:
            variable.nameToken = idmap.get(variable.nameToken)
            variable.scope = idmap.get(variable.scope)

        self.wait_seen = False
        self.known_ints.clear()
        self.cfg.tokenlist = self.tokens
        self.cfg.scopes = self.scopes
        self.cfg.functions = self.functions
        self.cfg.variables = self.variables
        self.configurations.append(self.cfg)
        self.cfg = None
        self.tokens = []
        self.scopes = []
        self.functions = []
        self.variables = []

    def parse(self, filename):
        marker = b'<tokenlist>'
        carry = b''
        started = False
        with open(filename, 'rb') as dump:
            while True:
                chunk = dump.read(1024 * 1024)
                if not chunk:
                    break
                if started:
                    self.parser.Parse(chunk, False)
                    continue
                data = carry + chunk
                position = data.find(marker)
                if position < 0:
                    carry = data[-(len(marker) - 1):] if len(data) >= len(marker) else data
                    continue
                self.parser.Parse(b'<dumps><dump>', False)
                self.parser.Parse(data[position:], False)
                started = True
        if not started:
            raise ValueError('cppcheck dump has no tokenlist')
        self.parser.Parse(b'', True)
        if not self.configurations:
            raise ValueError('cppcheck dump has no completed configuration')
        return self.configurations


def _fast_configurations(filename):
    return _FastDumpParser().parse(filename)


def _reference_configurations(filename):
    return cppcheckdata.CppcheckData(filename).configurations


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


def _is_call(tok):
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
        if cur.str in DEALLOC_FUNCTIONS and cur.scope is scope and _is_call(cur):
            target = _released_argument(cur)
            if target and target.varId == vid:
                return True
        cur = cur.next
    if not cur or cur.str not in DEALLOC_FUNCTIONS or not _is_call(cur):
        return False
    target = _released_argument(cur)
    return bool(target and target.varId == vid)


def _calls_by_function(cfg):
    calls = {}
    for token in cfg.tokenlist:
        if token.function is not None and _is_call(token) and token.next.link:
            calls.setdefault(token.function, []).append(token)
    return calls


def _caller_finding(calls, function, param):
    position = next((int(i) - 1 for i, var in function.argument.items() if var is param), None)
    if position is None:
        return None
    for call in calls.get(function, ()):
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
        if after.str in DEALLOC_FUNCTIONS and _is_call(after):
            target = _released_argument(after)
            if target and value.varId and target.varId == value.varId:
                return 'danglingOutParam'
        assignment = call.next.astParent
        if not assignment or assignment.str != '=' or not assignment.astOperand1:
            continue
        status = assignment.astOperand1.varId
        following = _asserted_status(after, status) if status and value.varId else None
        if (following and following.varId == status and following.next.str == '='
                and _is_call(following.next.next)):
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


class _VariableIndex:
    """Group named variables once per dump configuration, preserving declaration order."""

    def __init__(self, variables):
        self.by_id = {}
        self.arguments = {}
        self.locals = {}
        for var in variables:
            if var.nameToken is None:
                continue
            vid = var.nameToken.varId
            if vid is not None:
                self.by_id[vid] = var
            if var.scope is None:
                continue
            if var.isArgument:
                self.arguments.setdefault(var.scope.Id, {})[vid] = var
            elif var.isLocal:
                self.locals.setdefault(var.scope.Id, {})[vid] = var.nameToken.str


def check_dangling_outparam(cfg, addon, report=None, record_resets=False, *, index=None):
    if index is None:
        index = _VariableIndex(cfg.variables)
    calls = None
    for scope in _function_scopes(cfg):
        if scope.function is None:
            continue
        params = index.arguments.get(scope.Id)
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
                        if node.str in ALLOC_FUNCTIONS and _is_call(node):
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
            if tok.str not in DEALLOC_FUNCTIONS or not _is_call(tok):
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
            # Only unresolved releases need caller analysis. Share one scan across them.
            if calls is None:
                calls = _calls_by_function(cfg)
            rule = _caller_finding(calls, scope.function, var)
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
        if not _is_call(tok) or tok.next is None or tok.next.str != '(':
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


def _writes_and_reads(toks, variables, overwrite_writes):
    """Classify tokens by varId into write positions and read positions.

    A token with varId is a write position when it is part of the left hand
    side of an assignment (possibly through member access, indexing or a
    dereference), or when its address is taken explicitly with '&'.
    """
    writes = {}
    reads = {}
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


def check_uninit_goto_cleanup(cfg, addon, report=None, *, index=None):
    if index is None:
        index = _VariableIndex(cfg.variables)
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

        varnames = index.locals.get(scope.Id)
        if not varnames:
            continue
        local_varids = set(varnames)
        zeroed = _overwrite_write_positions(toks)
        writes, reads = _writes_and_reads(toks, index.by_id, zeroed)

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

        reported = set()
        ends = {}
        for gidx, lidx, lname in forward:
            if lidx not in ends:
                ends[lidx] = window_end(lidx)
            end = ends[lidx]
            for vid in local_varids:
                if vid in reported:
                    continue
                wpos = writes.get(vid, [])
                # a write at or before the goto means the variable may be
                # initialised on the goto path already
                if any(p <= gidx for p in wpos):
                    continue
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


def _helper_free_functions(cfg, index):
    """Names of file-local functions that deallocate their argument."""
    result = {}
    for scope in _function_scopes(cfg):
        if scope.function is None:
            continue
        arg_varids = index.arguments.get(scope.Id)
        local_varids = index.locals.get(scope.Id, ())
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
            if tok.str in DEALLOC_FUNCTIONS and _is_call(tok):
                lparen = tok.next
                if lparen is None or lparen.str != '(':
                    continue
                root = _released_argument(tok)
                if root is not None and root.varId is not None:
                    first = scope.function.argument.get(1)
                    if first and first.nameToken and alias_of.get(root.varId, root.varId) == first.nameToken.varId:
                        result[scope.className] = True
    return result


def check_loop_iterator_uaf(cfg, addon, report=None, *, index=None):
    if not any(scope.type == 'For' for scope in cfg.scopes):
        return
    if index is None:
        index = _VariableIndex(cfg.variables)
    freeing_helpers = _helper_free_functions(cfg, index)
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
            if tok.str in dealloc_names and _is_call(tok):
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


WAIT_ARGUMENTS = {'KeWaitForSingleObject': 4, 'KeWaitForMultipleObjects': 6, 'KeDelayExecutionThread': 2,
                  'NtWaitForSingleObject': 2, 'ZwWaitForSingleObject': 2,
                  'NtDelayExecution': 1, 'ZwDelayExecution': 1}


HANDLE_WAITS = {'WaitForSingleObject': 2, 'WaitForSingleObjectEx': 3}
_LOCK_PAIRS = {
    'EnterCriticalSection': 'LeaveCriticalSection',
    'AcquireSRWLockExclusive': 'ReleaseSRWLockExclusive',
    'AcquireSRWLockShared': 'ReleaseSRWLockShared',
}


def _win_call(tok):
    if not tok or not _is_call(tok) or tok.astParent is not tok.next or not tok.next.link:
        return False
    return not tok.previous or tok.previous.str != '.'


def _next_statement(call):
    end = call.next.link.next
    if end and end.str == ';' and not call.next.astParent:
        return end.next
    return None


def _constant(token, spelling, number):
    return token and (token.str == spelling or token.macroName == spelling or token.getKnownIntValue() == number)


def _wake_advisory(call, args):
    if len(args) == 1:
        return 'pulseEventWakeup', 'PulseEvent can miss a waiting thread during a kernel APC. Review the wakeup protocol.'


def _nt_wait_advisory(call, args):
    index = WAIT_ARGUMENTS[call.str]
    if index >= len(args) or _is_zero(_without_cast(args[index])):
        return None
    parent = call.next.astParent
    while parent and parent.str == '(' and parent.macroName == 'NT_SUCCESS':
        parent = parent.astParent
    if parent and parent.str == '>=' and parent.macroName == 'NT_SUCCESS':
        return 'ntWaitSuccess', 'NT_SUCCESS includes STATUS_TIMEOUT. Check the wait status before assuming a signal.'
    return None


def _wait_advisory(call, args):
    comparison = call.next.astParent
    if len(args) != HANDLE_WAITS[call.str] or not comparison or comparison.str not in ('==', '!='):
        return None
    other = comparison.astOperand2 if comparison.astOperand1 is call.next else comparison.astOperand1
    if _constant(other, 'TRUE', 1):
        return 'waitComparedToTrue', f'{call.str} returns a wait status. Compare with WAIT_OBJECT_0 for success.'
    loop = comparison.astParent
    if (comparison.str != '==' or not _constant(other, 'WAIT_TIMEOUT', 258)
            or not _constant(args[1], 'NULL', 0) or not loop or loop.str != '('
            or not loop.astOperand1 or loop.astOperand1.str != 'while' or not loop.link):
        return None
    body = loop.link.next
    if body and body.str == '{':
        body = body.next
        while body and body.str == ';':
            body = body.next
        if not body or body.str != '}':
            return None
    elif not body or body.str != ';':
        return None
    return 'zeroTimeoutSpin', f'Empty loop polls {call.str} without blocking. Consider a blocking wait.'


def _sleep_advisory(call, args):
    if len(args) != 1:
        return None
    sleep = _next_statement(call)
    if not _win_call(sleep) or sleep.str not in ('Sleep', 'SleepEx'):
        return None
    release = _next_statement(sleep)
    if not _win_call(release) or release.str != _LOCK_PAIRS[call.str]:
        return None
    unlock = _call_args(release.next)
    delay = _call_args(sleep.next)
    if len(unlock) != 1 or not delay:
        return None
    lock = args[0]
    if lock.str == '&' and unlock[0].str == '&':
        lock, target = lock.astOperand1, unlock[0].astOperand1
    else:
        target = unlock[0]
    if not lock or not lock.varId or not target or lock.varId != target.varId:
        return None
    if (delay[0].getKnownIntValue() or 0) > 0:
        return 'sleepWithLock', f'{sleep.str} keeps the lock held during the delay. Check whether the delay can move outside.'
    return None


def _message_advisory(call, args):
    condition = call.next.astParent
    if condition and condition.str == '=' and condition.astOperand2 is call.next:
        condition = condition.astParent
    if (len(args) == 4 and condition and condition.str == '(' and condition.astOperand1
            and condition.astOperand1.str == 'while'):
        return 'getMessageBoolean', f'{call.str} can return -1. Dispatch only positive results and handle errors separately.'
    return None


def _direct_call_name(expr):
    if expr and expr.str == '(' and expr.astOperand1 and _win_call(expr.astOperand1):
        return expr.astOperand1.str
    return None


def _brush_advisory(call, args):
    if len(args) == 3 and _direct_call_name(args[2]) in ('CreateSolidBrush', 'CreateHatchBrush', 'CreatePatternBrush'):
        return 'temporaryGdiBrush', f'{call.str} does not own the new brush. Keep the handle and delete it after drawing.'
    return None


def _dc_advisory(call, args):
    if len(args) != (1 if call.str == 'DeleteDC' else 2):
        return None
    dc = args[-1]
    if not dc.variable or not dc.variable.isLocal:
        return None
    tok = call.previous
    while tok and tok.scope is call.scope and tok.str not in ('{', '}', ':', 'goto'):
        if tok.varId == dc.varId:
            parent = tok.astParent
            if not parent or parent.str in ('&', '++', '--'):
                return None
            if parent.str in ASSIGNMENT_OPS and parent.astOperand1 is tok:
                acquired = _direct_call_name(parent.astOperand2) if parent.str == '=' else None
                if call.str == 'DeleteDC' and acquired in ('GetDC', 'GetWindowDC', 'GetDCEx'):
                    return 'mismatchedDcRelease', f'Use ReleaseDC for the window DC returned by {acquired}.'
                if call.str == 'ReleaseDC' and acquired == 'CreateCompatibleDC':
                    return 'mismatchedDcRelease', 'Use DeleteDC for the memory DC returned by CreateCompatibleDC.'
                return None
        tok = tok.previous
    return None


def _socket_advisory(call, args):
    if len(args) != 5 or not _constant(args[1], 'SOL_SOCKET', 0xffff):
        return None
    if not (_constant(args[2], 'SO_RCVTIMEO', 0x1006) or _constant(args[2], 'SO_SNDTIMEO', 0x1005)):
        return None
    address = _without_cast(args[3])
    if not address or address.str != '&' or not address.astOperand1:
        return None
    var = address.astOperand1.variable
    if var and var.nameToken and var.nameToken.previous and var.nameToken.previous.str in ('timeval', 'TIMEVAL'):
        return 'socketTimeoutTimeval', 'Winsock send and receive timeouts take a DWORD in milliseconds instead of timeval.'
    return None


def _output_advisory(call, args):
    statement = _next_statement(call)
    if (len(args) == 1 and statement and statement.str == 'return' and statement.next
            and statement.next.str in ('TRUE', 'true', '1') and statement.next.next and statement.next.next.str == ';'):
        return 'ignoredOutputResult', f'{call.str} can fail. Check its result before returning success.'
    return None


_STABILITY_CHECKS = {
    'PulseEvent': _wake_advisory,
    **dict.fromkeys(('KeWaitForSingleObject', 'KeWaitForMultipleObjects',
                     'NtWaitForSingleObject', 'ZwWaitForSingleObject'), _nt_wait_advisory),
    **dict.fromkeys(HANDLE_WAITS, _wait_advisory),
    **dict.fromkeys(_LOCK_PAIRS, _sleep_advisory),
    **dict.fromkeys(('GetMessage', 'GetMessageW', 'GetMessageA'), _message_advisory),
    **dict.fromkeys(('FillRect', 'FrameRect'), _brush_advisory),
    **dict.fromkeys(('DeleteDC', 'ReleaseDC'), _dc_advisory),
    'setsockopt': _socket_advisory,
    **dict.fromkeys(('FlushFileBuffers', 'EndDocPrinter', 'EndPagePrinter'), _output_advisory),
}


def check_stability(cfg, addon, report=None):
    for call in cfg.tokenlist:
        check = _STABILITY_CHECKS.get(call.str)
        if not check or not _win_call(call) or _in_unevaluated_operand(call):
            continue
        finding = check(call, _call_args(call.next))
        if finding:
            rule, message = finding
            (report or cppcheckdata.reportError)(call, 'warning', message, addon, rule)


WAIT_APIS = HANDLE_WAITS.keys() | WAIT_ARGUMENTS.keys() | _LOCK_PAIRS.keys() | {"setsockopt"}


def check_repeated_wait_timeout(cfg, addon, report=None):
    for call in cfg.tokenlist:
        if call.str not in HANDLE_WAITS or not _is_call(call) or (call.previous and call.previous.str == '.'):
            continue
        scope = call.scope
        while scope and scope.type not in ('For', 'While', 'Do', 'Function', 'Lambda'):
            scope = scope.nestedIn
        if not scope or scope.type != 'For' or not scope.bodyStart:
            continue
        args = _call_args(call.next)
        if len(args) != HANDLE_WAITS[call.str] or args[0].str != '[':
            continue
        index = args[0].astOperand2
        timeout = args[1].getKnownIntValue()
        if not index or not index.varId or timeout is None or not 0 < timeout < 0xffffffff:
            continue
        close = scope.bodyStart.previous
        if not close or close.str != ')' or not close.previous:
            continue
        last = close.previous
        op = last.previous if last.varId == index.varId else last
        if op and op.str in ('++', '--') and op.astOperand1 and op.astOperand1.varId == index.varId:
            (report or cppcheckdata.reportError)(
                call, 'warning', f"{call.str} gives each handle the full timeout. "
                "Consider a shared deadline for the batch.", addon, 'repeatedWaitTimeout')


def check_absolute_wait_literal(cfg, addon, report=None):
    for call in cfg.tokenlist:
        if call.str not in WAIT_ARGUMENTS or not _is_call(call):
            continue
        args = _call_args(call.next)
        index = WAIT_ARGUMENTS[call.str]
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
        assign = cur.previous
        while assign and assign.str not in ('=', ';', '{', '}'):
            assign = assign.previous
        if not assign or assign.str != '=' or assign.astParent or assign.scope is not call.scope:
            continue
        field = assign.astOperand1
        literal = assign.astOperand2
        if (not field or field.str != '.' or not field.astOperand2 or field.astOperand2.str != 'QuadPart'
                or not field.astOperand1 or field.astOperand1.varId != local.varId or not literal):
            continue
        if not literal.isNumber or literal.previous is not assign or literal.next is not cur:
            ticks = literal.getKnownIntValue()
            if ticks is not None and 10000 <= ticks <= 864000000000:
                (report or cppcheckdata.reportError)(
                    call, 'warning', f"{call.str} receives a short positive {local.str}.QuadPart "
                    "expression. Check whether the wait should be relative.", addon, 'absoluteWaitExpression')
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


def _run_configurations(configurations, report=None, record_resets=False):
    for cfg in configurations:
        # A helper can only release a loop iterator if a deallocator occurs in this
        # configuration. Byte-copy macros need their own check after preprocessing.
        names = {tok.str for tok in cfg.tokenlist}
        releases = not names.isdisjoint(DEALLOC_FUNCTIONS)
        if releases or 'goto' in names:
            index = _VariableIndex(cfg.variables)
            if releases and not names.isdisjoint(ALLOC_FUNCTIONS):
                check_dangling_outparam(cfg, ADDON, report, record_resets, index=index)
            if 'goto' in names:
                check_uninit_goto_cleanup(cfg, ADDON, report, index=index)
            if releases:
                check_loop_iterator_uaf(cfg, ADDON, report, index=index)
        if not names.isdisjoint(_STABILITY_CHECKS):
            check_stability(cfg, ADDON, report)
        if not names.isdisjoint(WAIT_ARGUMENTS):
            check_absolute_wait_literal(cfg, ADDON, report)
        if not names.isdisjoint(HANDLE_WAITS):
            check_repeated_wait_timeout(cfg, ADDON, report)
        check_reversed_byte_copy(cfg, ADDON, report)


def run_checks(dumpfile, report=None, record_resets=False):
    try:
        configurations = _fast_configurations(dumpfile)
    except (AttributeError, KeyError, OSError, TypeError, ValueError, expat.ExpatError):
        configurations = _reference_configurations(dumpfile)
    if not configurations:
        raise ValueError("cppcheck produced no configuration for " + dumpfile)
    _run_configurations(configurations, report, record_resets)


def main():
    args = cppcheckdata.ArgumentParser().parse_args()
    for dumpfile in args.dumpfile:
        run_checks(dumpfile)
    sys.exit(cppcheckdata.EXIT_CODE)


if __name__ == '__main__':
    main()
