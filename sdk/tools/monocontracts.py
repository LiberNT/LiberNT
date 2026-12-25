#!/usr/bin/env python3
# PROJECT:     LiberNT build tools
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Compile the Windows Runtime contract assemblies for programs run with Wine Mono
# COPYRIGHT:   Copyright 2026 LiberNT

import os
import subprocess
import sys

ECMA_PUBLIC_KEY = bytes([0] * 8 + [4] + [0] * 7)


def main():
    compiler, sources, output = sys.argv[1:4]
    windows_tool = os.name != 'nt' and compiler.lower().endswith('.exe')

    def path(name):
        if not windows_tool:
            return name
        return subprocess.check_output(['wslpath', '-w', name], text=True).strip()

    def build(name, files, references=(), key=None):
        command = [compiler, '-nologo', '-noconfig', '-target:library', '-optimize+',
                   '-out:' + path(os.path.join(output, name + '.dll'))]
        if key:
            command += ['-delaysign+', '-keyfile:' + path(key)]
        command += ['-r:' + path(os.path.join(output, reference + '.dll')) for reference in references]
        command += [path(os.path.join(sources, file)) for file in files]
        subprocess.run(command, check=True)

    key = os.path.join(output, 'ecma.pub')
    with open(key, 'wb') as file:
        file.write(ECMA_PUBLIC_KEY)

    build('System.Runtime.WindowsRuntime', ['WindowsRuntime.cs'], key=key)
    build('Windows.Foundation.FoundationContract', ['FoundationContract.cs', 'WinRT.cs'])
    build('Windows.Foundation.UniversalApiContract', ['UniversalApiContract.cs', 'WinRT.cs'],
          references=['System.Runtime.WindowsRuntime', 'Windows.Foundation.FoundationContract'])


if __name__ == '__main__':
    main()
