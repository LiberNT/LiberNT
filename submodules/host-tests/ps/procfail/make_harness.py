import sys

process_source, exit_source, prelude, postlude, output = sys.argv[1:]


def between(path, first, last):
    text = open(path, encoding='utf-8').read().replace('\r\n', '\n')
    if text.count(first) != 1:
        sys.exit('%s: %r is not unique' % (path, first))
    start = text.index(first)
    end = text.index(last, start)
    return text[start:end]


create = between(process_source,
                 '    if (!MmCreateProcessAddressSpace(0, Process, DirectoryTableBase))\n',
                 '#ifdef _M_AMD64\n    if (Clone != NULL)\n')
delete = between(exit_source, '    if (Process->HasAddressSpace)\n', '    KeUninitializeProcess(&Process->Pcb);\n')

with open(output, 'w', encoding='utf-8') as out:
    out.write(open(prelude, encoding='utf-8').read())
    out.write('\nstatic VOID DeleteProcess(PEPROCESS Process)\n{\n' + delete + '}\n')
    out.write('\nstatic NTSTATUS CreateProcess(PEPROCESS Process, PEPROCESS Parent, PVOID Section)\n{\n')
    out.write('    PROCESS_LOCALS;\n' + create + '    return STATUS_SUCCESS;\n}\n')
    out.write(open(postlude, encoding='utf-8').read())
