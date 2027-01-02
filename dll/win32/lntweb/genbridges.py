#!/usr/bin/env python3
# PROJECT:     LiberNT HTML document
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate the script bridges and the interface layout of the mshtml dual interfaces
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

import json
import os
import re
import sys

STRING_TYPES = {'BSTR'}
SCALARS = {
    'LONG': 'VT_I4', 'long': 'VT_I4', 'int': 'VT_I4', 'BOOL': 'VT_I4', 'short': 'VT_I2', 'USHORT': 'VT_UI2',
    'ULONG': 'VT_UI4', 'DWORD': 'VT_UI4', 'float': 'VT_R4', 'double': 'VT_R8', 'ULONGLONG': 'VT_UI8',
    'LONGLONG': 'VT_I8', 'LONG_PTR': 'VT_I8', 'VARIANT_BOOL': 'VT_BOOL', 'BYTE': 'VT_UI1', 'DATE': 'VT_DATE',
}


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def split_top(text, sep):
    parts, depth, cur = [], 0, ''
    for ch in text:
        if ch in '([':
            depth += 1
        elif ch in ')]':
            depth -= 1
        if ch == sep and depth == 0:
            parts.append(cur)
            cur = ''
        else:
            cur += ch
    if cur.strip():
        parts.append(cur)
    return parts


def parse(path):
    text = strip_comments(open(path, encoding='latin-1').read())
    text = re.sub(r'\\\n', ' ', text)
    interfaces = {}
    for m in re.finditer(r'\[([^\[\]]*(?:\[[^\]]*\][^\[\]]*)*)\]\s*interface\s+(\w+)\s*:\s*(\w+)\s*\{', text):
        attrs, name, base = m.group(1), m.group(2), m.group(3)
        start = m.end()
        depth, i = 1, start
        while depth:
            if text[i] == '{':
                depth += 1
            elif text[i] == '}':
                depth -= 1
            i += 1
        body = text[start:i - 1]
        methods = []
        for mm in re.finditer(r'(?:\[([^;\]]*?)\]\s*)?HRESULT\s+(\w+)\s*\(([^;]*?)\)\s*;', body, flags=re.S):
            mattrs = [a.strip() for a in split_top(mm.group(1) or '', ',')]
            kind = 'Call'
            if 'propget' in mattrs:
                kind = 'Get'
            elif 'propput' in mattrs:
                kind = 'Put'
            elif 'propputref' in mattrs:
                kind = 'PutRef'
            params = []
            bad = False
            raw = mm.group(3).strip()
            if raw and raw != 'void':
                for p in split_top(raw, ','):
                    p = p.strip()
                    array = p.endswith('[]')
                    if array:
                        p = p[:-2].rstrip()
                    if p.endswith('*'):
                        p += ' p%d' % len(params)
                    pm = re.match(r'(?:\[([^\]]*)\])?\s*(.*?)\s*(\w+)\s*$', p, flags=re.S)
                    if not pm:
                        print('BAD', mm.group(2), repr(p), file=sys.stderr)
                        bad = True
                        continue
                    pattrs = [a.strip().split('(')[0] for a in (pm.group(1) or '').split(',')]
                    ctype = re.sub(r'\s+', ' ', pm.group(2)).replace(' *', '*').strip() + ('*' if array else '')
                    ctype = re.sub(r'^SAFEARRAY\(\w+\)', 'SAFEARRAY*', ctype)
                    ptype = re.sub(r'^const ', '', ctype)
                    params.append({'attrs': pattrs, 'type': ptype, 'ctype': ctype, 'name': pm.group(3)})
            remote = any(a.startswith('call_as') for a in mattrs)
            methods.append({'kind': kind, 'name': mm.group(2), 'params': params, 'bad': bad, 'remote': remote, 'restricted': 'restricted' in mattrs})
        interfaces[name] = {'base': base, 'attrs': attrs, 'methods': methods}
    return interfaces


def chain(interfaces, name):
    out = []
    while name in interfaces:
        out.insert(0, name)
        name = interfaces[name]['base']
    return out if name == 'IDispatch' else None


def delegate_chain(interfaces, name):
    out = []
    while name in interfaces:
        out.insert(0, name)
        name = interfaces[name]['base']
    if name != 'IUnknown':
        sys.exit('%s does not derive from IUnknown through the parsed IDLs' % (out[0] if out else name))
    return out


def cxx_type(ptype):
    return ptype.replace('*', ' *').replace('  ', ' ')


def method_name(method):
    prefix = {'Get': 'get_', 'Put': 'put_', 'PutRef': 'putref_', 'Call': ''}[method['kind']]
    return prefix + method['name']


NULL_OUT_INVALIDARG = {'get_fontVariant', 'get_overflow', 'getAttribute'}
XDR_NULL_OUT_INVALIDARG = {'get_timeout'}
MEMBER_NULL_OUT_INVALIDARG = {('IHTMLOptionElement', 'get_index'), ('IHTMLSelectElement', 'get_size'), ('IHTMLImgElement', 'get_isMap'), ('IHTMLInputElement', 'get_size'), ('IHTMLFormElement', 'item'),
                              ('IOmNavigator', 'toString'), ('IHTMLElement2', 'get_scrollLeft'), ('IHTMLDocument2', 'get_images'),
                              ('IHTMLDocument2', 'get_applets'), ('IHTMLDocument2', 'get_links'), ('IHTMLDocument2', 'get_forms'),
                              ('IHTMLDocument2', 'get_anchors')}
FAILURE_KEEPS_OUT = {('IHTMLDocument2', 'get_location')}


def emit_method(iface, method, known):
    params = method['params']
    decl = ', '.join(cxx_type(p['type']) + ' ' + p['name'] for p in params)
    lines = ['    STDMETHODIMP %s(%s) override' % (method_name(method), decl), '    {']
    ins, out = [], None
    for p in params:
        if 'out' in p['attrs']:
            if 'retval' not in p['attrs'] or out is not None:
                lines += ['        return BridgeUnsupported("%s", "%s");' % (iface, method_name(method)), '    }']
                return lines
            out = p
        else:
            ins.append(p)
    lines.append('        VARIANT Args[%d];' % max(len(ins), 1))
    for i, p in enumerate(ins):
        t = p['type']
        if t == 'VARIANT_BOOL':
            lines.append('        BridgeInBool(Args[%d], %s);' % (i, p['name']))
        elif t.endswith('*') and t[:-1] in known:
            lines.append('        BridgeObject Object%d(Args[%d], %s);' % (i, i, p['name']))
        else:
            lines.append('        BridgeIn(Args[%d], %s);' % (i, p['name']))
    lines.append('        VARIANT Result;')
    lines.append('        VariantInit(&Result);')
    if out and out['type'].endswith('*'):
        lines.append('        if (!%s)' % out['name'])
        style = iface.startswith('IHTMLStyle') or iface.startswith('IHTMLCSSStyleDeclaration')
        invalid = (style and method_name(method) in NULL_OUT_INVALIDARG) or                   (iface == 'IHTMLXDomainRequest' and method_name(method) in XDR_NULL_OUT_INVALIDARG) or (iface, method_name(method)) in MEMBER_NULL_OUT_INVALIDARG
        lines.append('            return %s;' % ('E_INVALIDARG' if invalid else 'E_POINTER'))
    lines.append('        HRESULT Status = m_BridgeOwner->Bridge("%s", "%s", BridgeKind::%s, Args, %d, &Result);'
                 % (iface, method['name'], method['kind'], len(ins)))
    if (iface, method_name(method)) in FAILURE_KEEPS_OUT:
        lines.append('        if (FAILED(Status))')
        lines.append('            return Status;')
    if out is None:
        lines.append('        VariantClear(&Result);')
        lines.append('        return Status;')
    else:
        t = out['type'][:-1]
        if t == 'VARIANT_BOOL':
            lines.append('        return BridgeOutBool(Status, Result, %s);' % out['name'])
        elif t.endswith('*') and t[:-1] in known:
            lines.append('        return BridgeOutObject(Status, Result, __uuidof(%s), (void **)%s);' % (t[:-1], out['name']))
        else:
            lines.append('        return BridgeOut(Status, Result, %s);' % out['name'])
    lines.append('    }')
    return lines


def emit_delegate(interfaces, name):
    impl = 'DelegateImpl' + name
    out = ['class %s : public %s' % (impl, name), '{', 'public:',
           '    explicit %s(DelegateOwner *Owner) : m_DelegateOwner(Owner) {}' % impl]
    for link in delegate_chain(interfaces, name):
        for method in interfaces[link]['methods']:
            if method['remote']:
                continue
            if method['bad']:
                sys.exit('%s::%s has a parameter genbridges.py cannot parse' % (link, method['name']))
            params = method['params']
            decl = ', '.join(cxx_type(p['ctype']) + ' ' + p['name'] for p in params)
            args = ', '.join(p['name'] for p in params)
            out += ['    STDMETHODIMP %s(%s) override' % (method_name(method), decl),
                    '    {',
                    '        %s *Target = nullptr;' % name,
                    '        HRESULT Status = m_DelegateOwner->DelegateTarget(__uuidof(%s), (void **)&Target);' % name,
                    '        if (FAILED(Status))',
                    '            return Status;',
                    '        Status = Target->%s(%s);' % (method_name(method), args),
                    '        Target->Release();',
                    '        return Status;',
                    '    }']
    out += ['', 'protected:', '    DelegateOwner *m_DelegateOwner;', '};', '']
    cls = 'Delegate' + name
    out += ['class %s : public %s, public BridgeBase' % (cls, impl), '{', 'public:',
            '    explicit %s(DelegateOwner *Owner) : %s(Owner) {}' % (cls, impl),
            '    IUnknown *Unknown() override { return static_cast<%s *>(this); }' % name,
            '    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override { return m_DelegateOwner->DelegateQueryInterface(Iid, Object); }',
            '    STDMETHODIMP_(ULONG) AddRef() override { return m_DelegateOwner->DelegateAddRef(); }',
            '    STDMETHODIMP_(ULONG) Release() override { return m_DelegateOwner->DelegateRelease(); }',
            '};', '']
    return out


def delegates(argv):
    output = argv[0]
    split = argv.index('--')
    interfaces = {}
    for idl in argv[1:split]:
        interfaces.update(parse(idl))
    names = argv[split + 1:]
    out = ['/* Generated by genbridges.py from the SDK IDLs: do not edit. */', '']
    for name in names:
        if name not in interfaces:
            sys.exit('%s is not declared in the given IDLs' % name)
        out += emit_delegate(interfaces, name)
    out.append('#define LNTWEB_DELEGATES(X) \\')
    out += ['    X(%s) \\' % n for n in names[:-1]]
    out.append('    X(%s)' % names[-1])
    out.append('')
    open(output, 'w', newline='\n').write('\n'.join(out))
    print(len(names), 'delegates')


COMPAT_MODES = {'COMPAT_MODE_IE7': 7, 'COMPAT_MODE_IE8': 8, 'COMPAT_MODE_IE9': 9, 'COMPAT_MODE_IE10': 10, 'COMPAT_MODE_IE11': 11}
IDISPATCH_MEMBERS = {'QueryInterface', 'AddRef', 'Release', 'GetTypeInfoCount', 'GetTypeInfo', 'GetIDsOfNames', 'Invoke'}


def block_end(text, start):
    depth, i = 1, start
    while depth:
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
        i += 1
    return i


class Layout:
    def __init__(self, sources, idls):
        self.idl = {}
        self.dispname = {}
        for path in idls:
            for k, v in parse(path).items():
                self.idl.setdefault(k, v)
            text = strip_comments(open(path, encoding='latin-1').read())
            for m in re.finditer(r'\[([^\]]*?id\((\w+)\)[^\]]*)\]\s*HRESULT\s+(\w+)\s*\(', text):
                self.dispname.setdefault(m.group(2), m.group(3))
            for m in re.finditer(r'\[([^\]]*?id\((\w+)\)[^\]]*)\]\s*[\w\s\*]+?(\w+)\s*\(', text):
                self.dispname.setdefault(m.group(2), m.group(3))
        self.tids, self.objects, self.funcs, self.hook_funcs = {}, {}, {}, {}
        self.sdk = {}
        for path in sources:
            text = strip_comments(open(path, encoding='latin-1').read())
            for m in re.finditer(r'tid_t\s+(\w+)\[\]\s*=\s*\{([^}]*)\}', text):
                self.tids[m.group(1)] = [x.strip()[:-4] for x in m.group(2).split(',') if x.strip().endswith('_tid')]
            for m in re.finditer(r'dispex_static_data_t\s+(\w+)\s*=\s*\{(.*?)\n\};', text, re.S):
                body = m.group(2)
                field = lambda k: (re.search(r'\.' + k + r'\s*=\s*([^,\n]+)', body) or [None, ''])[1].strip()
                if field('id'):
                    self.objects[field('id')] = {'proto': field('prototype_id'), 'tids': field('iface_tids'), 'init': field('init_info'),
                                                 'disp': field('disp_tid')[:-4] if field('disp_tid').endswith('_tid') else None}
            for m in re.finditer(r'\nstatic\s+const\s+dispex_hook_t\s*\*\s*(\w+)\s*\(\s*compat_mode_t\s+\w+\s*\)\s*\{', text):
                self.hook_funcs[m.group(1)] = text[m.end():block_end(text, m.end()) - 1]
            for m in re.finditer(r'\n(?:static\s+)?void\s+(\w*init_dispex_info\w*)\s*\(\s*dispex_data_t\s*\*\s*\w+\s*,\s*compat_mode_t\s+\w+\s*\)\s*\{', text):
                self.funcs[m.group(1)] = text[m.end():block_end(text, m.end()) - 1]

    def members(self, iface):
        out = set()
        while iface in self.idl:
            out |= {m['name'] for m in self.idl[iface]['methods'] if not m['restricted']}
            iface = self.idl[iface]['base']
        return out

    def declarations(self, iface, names):
        out = {}
        while iface in self.idl:
            for m in self.idl[iface]['methods']:
                if m['name'] in names and not m['restricted']:
                    ifaces, kinds = out.setdefault(m['name'], ([], set()))
                    if iface not in ifaces:
                        ifaces.append(iface)
                    kinds.add({'Call': 'f', 'Get': 'g'}.get(m['kind'], 'p'))
                    if m['kind'] == 'Get' and m['params'] and m['params'][-1]['type'].replace(' ', '') == 'BSTR*':
                        kinds.add('s')
            iface = self.idl[iface]['base']
        return out

    def cond(self, text, mode):
        val, op = None, None
        for part in re.split(r'\s*(&&|\|\|)\s*', text.strip()):
            if part in ('&&', '||'):
                op = part
                continue
            m = re.fullmatch(r'\(?\s*(?:\w+\s*)?mode\s*(>=|<=|<|>|==|!=)\s*(\w+)\s*\)?', part)
            if not m:
                return None
            ref = COMPAT_MODES.get(m.group(2), 0)
            v = {'>=': mode >= ref, '<=': mode <= ref, '<': mode < ref, '>': mode > ref, '==': mode == ref, '!=': mode != ref}[m.group(1)]
            val = v if val is None else (val and v if op == '&&' else val or v)
        return val

    def pick(self, text, mode):
        text = re.sub(r'\s+', ' ', text.strip()).strip('() ')
        if '?' not in text:
            return text
        cond, rest = text.split('?', 1)
        a, b = rest.split(':', 1)
        ok = self.cond(cond, mode)
        return a.strip() if ok or ok is None else self.pick(b, mode)

    def hidden(self, entries):
        out = set()
        for e in entries:
            parts = [x.strip() for x in e.split(',') if x.strip()]
            if not parts or not parts[0].startswith('DISPID_') or parts[0] == 'DISPID_UNKNOWN':
                continue
            name = self.dispname.get(parts[0])
            if len(parts) <= 2 and (len(parts) == 1 or parts[1] == 'NULL') and name:
                out.add(name)
            if len(parts) >= 3 and parts[1] == 'NULL':
                renamed = re.search(r'L"(\w+)"', parts[2])
                if name and renamed:
                    out |= {name, '+' + renamed.group(1)}
        return out

    def hook_arrays(self, body):
        hooks = {}
        for m in re.finditer(r'dispex_hook_t\s+(\w+)\[\]\s*=\s*\{(.*?)\};', body, re.S):
            hooks[m.group(1)] = re.findall(r'\{([^{}]*)\}', m.group(2))
        for m in re.finditer(r'dispex_hook_t\s*\*\s*const\s+(\w+)\s*=\s*(\w+)\s*\+\s*(\d+)\s*;', body):
            if m.group(2) in hooks:
                hooks[m.group(1)] = hooks[m.group(2)][int(m.group(3)):]
        return hooks

    def hook_entries(self, hooks, expr, mode):
        expr = self.pick(expr, mode)
        m = re.fullmatch(r'(\w+)\s*\+\s*(\d+)', expr)
        if m:
            return self.hook_entries(hooks, m.group(1), mode)[int(m.group(2)):]
        if expr in hooks:
            return hooks[expr]
        m = re.fullmatch(r'(\w+)\s*\(\s*mode\s*\)?', expr)
        body = self.hook_funcs.get(m.group(1)) if m else None
        if body is None:
            return []
        local = self.hook_arrays(body)
        for r in re.finditer(r'(?:if\s*\((?P<c>[^{};]*?)\)\s*)?return\s+(?P<e>[^;]+);', body):
            ok = self.cond(r.group('c'), mode) if r.group('c') is not None else True
            if ok or ok is None:
                return self.hook_entries(local, r.group('e'), mode)
        return []

    def run(self, func, mode, out, depth=0):
        body = self.funcs.get(func)
        if body is None or depth > 10:
            return
        hooks, dispids = self.hook_arrays(body), {}
        for m in re.finditer(r'DISPID\s+(\w+)\[\]\s*=\s*\{(.*?)\};', body, re.S):
            dispids[m.group(1)] = [x.strip() for x in m.group(2).split(',') if x.strip() and x.strip() != 'DISPID_UNKNOWN']
        tokens = r'if\s*\((?P<c>[^{};]*?)\)\s*(?P<b>\{)?|else\s*(?P<eb>\{)?|(?P<call>\w+)\s*\(\s*info\s*,\s*(?P<arg>[^;]*?)\)\s*;|(?P<close>\})'
        stack, pending, last = [True], None, None
        for m in re.finditer(tokens, body):
            if m.group('c') is not None:
                ok = self.cond(m.group('c'), mode)
                last = True if ok is None else ok
                if m.group('b'):
                    stack.append(last)
                else:
                    pending = last
            elif m.group(0).startswith('else'):
                ok = not last if last is not None else True
                if m.group('eb'):
                    stack.append(ok)
                else:
                    pending = ok
            elif m.group('close'):
                if len(stack) > 1:
                    stack.pop()
            elif m.group('call'):
                here = all(stack) and (pending if pending is not None else True)
                pending = None
                if not here:
                    continue
                call, args = m.group('call'), split_top(m.group('arg'), ',')
                args[0] = self.pick(args[0], mode)
                if call == 'dispex_info_add_interface' and args[0].strip().endswith('_tid'):
                    hid = self.hidden(self.hook_entries(hooks, args[1], mode) if len(args) > 1 else [])
                    out.append((args[0].strip()[:-4], None, hid))
                elif call == 'dispex_info_add_dispids':
                    names = {self.dispname.get(x) for x in dispids.get(args[1].strip(), [])} - {None}
                    out.append((args[0].strip()[:-4], names, set()))
                elif call in self.funcs:
                    self.run(call, mode, out, depth + 1)

    def entries(self, objid, mode):
        d = self.objects.get(objid)
        if not d:
            return []
        entries = [(x, None, set()) for x in self.tids.get(d['tids'], [])]
        if d['init']:
            self.run(d['init'], mode, entries)
        return entries

    def interface_members(self, objid, mode):
        out = set()
        for tid, only, hid in self.entries(objid, mode):
            out |= {x[1:] for x in hid if x.startswith('+')}
            out |= (self.members(tid) if only is None else only) - hid
        return out

    def kinds(self, objid, mode, names):
        out = {}
        for tid, only, hid in self.entries(objid, mode):
            for name, (ifaces, kinds) in self.declarations(tid, (names if only is None else names & only) - hid).items():
                cur = out.setdefault(name, ([], set()))
                cur[0].extend(i for i in ifaces if i not in cur[0])
                cur[1].update(kinds)
        return {k: ','.join(v[0]) + ':' + ''.join(sorted(v[1])) for k, v in out.items()}

    def inherited(self, objid, mode):
        mem = set()
        proto = self.objects[objid]['proto']
        while proto in self.objects:
            mem |= self.interface_members(proto, mode) | self.sdk_members(proto, mode)
            proto = self.objects[proto]['proto']
        return mem

    def sdk_members(self, objid, mode):
        extra = self.sdk.get(objid[len('OBJID_'):], {})
        return {n for n, v in extra.items() if v[2] <= mode <= v[3]}

    def own(self, objid, mode):
        mem = self.interface_members(objid, mode) | self.sdk_members(objid, mode)
        return mem - self.inherited(objid, mode) - IDISPATCH_MEMBERS

    def table(self, mode):
        out = {}
        for objid, d in self.objects.items():
            if not d['init'] and not d['tids']:
                continue
            parent = d['proto'][len('OBJID_'):] or None
            own = self.own(objid, mode)
            kinds = self.kinds(objid, mode, own)
            for n, v in self.sdk.get(objid[len('OBJID_'):], {}).items():
                if n in own and n not in kinds:
                    kinds[n] = v[0] + ':' + v[1]
            out[objid[len('OBJID_'):]] = [parent, sorted(own), kinds]
        return out


EXTRA_MEMBERS = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ielayout_extra.txt')


def extra_members(path):
    out = {}
    for line in open(path, encoding='utf-8'):
        if line.strip() and not line.startswith('#'):
            obj, name, iface, kinds, first, last = line.split()
            out.setdefault(obj, {})[name] = [iface, kinds, int(first), int(last)]
    return out


def layout(argv):
    output = argv[0]
    split = argv.index('--')
    data = Layout(argv[1:split], argv[split + 1:])
    data.sdk = extra_members(EXTRA_MEMBERS)
    tables = {str(mode): data.table(mode) for mode in (9, 10, 11)}
    open(output, 'w', newline='\n').write(json.dumps(tables, sort_keys=True, separators=(',', ':')))
    print(len(tables['11']), 'layout objects')


def main():
    if sys.argv[1] == '--delegates':
        delegates(sys.argv[2:])
        return
    if sys.argv[1] == '--layout':
        layout(sys.argv[2:])
        return
    idl, output = sys.argv[1], sys.argv[2]
    skip = set(sys.argv[3:])
    interfaces = parse(idl)
    known = set(interfaces) | {'IDispatch', 'IUnknown'}
    out = ['/* Generated by genbridges.py from mshtml.idl: do not edit. */', '']
    table = []
    for name in sorted(interfaces):
        if name in skip:
            continue
        links = chain(interfaces, name)
        if not links:
            continue
        impl = 'BridgeImpl' + name
        out.append('class %s : public %s' % (impl, name))
        out.append('{')
        out.append('public:')
        out.append('    explicit %s(BridgeOwner *Owner) : m_BridgeOwner(Owner) {}' % impl)
        for link in links:
            for method in interfaces[link]['methods']:
                out += emit_method(name, method, known)
        out.append('')
        out.append('protected:')
        out.append('    BridgeOwner *m_BridgeOwner;')
        out.append('};')
        out.append('')
        cls = 'Bridge' + name
        out.append('class %s : public %s, public BridgeBase' % (cls, impl))
        out.append('{')
        out.append('public:')
        out.append('    explicit %s(BridgeOwner *Owner) : %s(Owner), m_Owner(Owner) {}' % (cls, impl))
        out.append('    IUnknown *Unknown() override { return static_cast<%s *>(this); }' % name)
        out.append('    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override { return m_Owner->BridgeQueryInterface(Iid, Object); }')
        out.append('    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_BridgeRefs); }')
        out.append('    STDMETHODIMP_(ULONG) Release() override { return ReleaseBridge(m_Owner); }')
        out.append('    STDMETHODIMP GetTypeInfoCount(UINT *Count) override { return BridgeTypeInfoCount(Count); }')
        out.append('    STDMETHODIMP GetTypeInfo(UINT Index, LCID, ITypeInfo **Info) override { return m_Owner->BridgeObjectTypeInfo(__uuidof(%s), Index, Info); }' % name)
        out.append('    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *Names, UINT Count, LCID, DISPID *Ids) override { return m_Owner->BridgeNames(__uuidof(%s), Names, Count, Ids); }' % name)
        out.append('    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD Flags, DISPPARAMS *Params, VARIANT *Result, EXCEPINFO *Exception, UINT *ArgError) override')
        out.append('    {')
        out.append('        return m_Owner->BridgeDispatch(static_cast<%s *>(this), __uuidof(%s), Id, Flags, Params, Result, Exception, ArgError);' % (name, name))
        out.append('    }')
        out.append('')
        out.append('private:')
        out.append('    BridgeOwner *m_Owner;')
        out.append('};')
        out.append('')
        table.append(name)
    out.append('#define LNTWEB_BRIDGES(X) \\')
    out += ['    X(%s) \\' % n for n in table[:-1]]
    out.append('    X(%s)' % table[-1])
    out.append('')
    open(output, 'w', newline='\n').write('\n'.join(out))
    print(len(table), 'bridges')


main()
