<!--
 PROJECT:     LiberNT
 LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 PURPOSE:     Document the Windows PowerShell launcher
 COPYRIGHT:   Copyright 2026 LiberNT
-->

# PowerShell on LiberNT

LiberNT runs PowerShell scripts with PowerShell 7, the open-source .NET
edition. It has no Windows PowerShell 5.1: that edition needs the .NET
Framework 4.x, which LiberNT does not ship. Three pieces make PowerShell 7
work in the places Windows 11 programs expect Windows PowerShell, and a fourth
lets it check signed scripts.

## Installing PowerShell 7

The first-boot component list offers *PowerShell 7*, the 7.6 LTS release
from the PowerShell project, for the architecture of the system: x64 on
amd64, ARM64 on arm64 and x86 on i386. It is ticked by default and is not
part of an unattended install. The entries are in
`base/setup/libernt/oobeapps.inf`; each one pins the installer by its URL and
SHA-256.

PowerShell 7 uses ICU for its culture data: without ICU it fails as soon as
it formats a date, sorts text or compares strings by culture. Its entry
therefore names the ICU component of the same architecture in `Requires`:

- Ticking PowerShell ticks ICU. Unticking ICU unticks PowerShell. An ICU that
  is already installed is left alone.
- The package queue installs ICU before PowerShell, even when the
  PowerShell download finishes first (`PkgqRequire`).
- If ICU fails or is cancelled, PowerShell is not installed and its row
  reports `ERROR_INSTALL_PREREQUISITE_FAILED`.
- A component whose requirement is not offered on the system is not listed.

The installer runs with these properties:

| Property | Why |
|---|---|
| `PWRSHPLUGIN_VERSION=6.3.9600.16383` | The installer refuses to run unless it finds `pwrshplugin.dll` of Windows PowerShell remoting, which LiberNT does not have. The property passes the version it looks for. |
| `USE_MU=0 ENABLE_MU=0` | Do not opt the system into Microsoft Update for PowerShell updates. |

`ADD_PATH` and `REGISTER_MANIFEST` keep their defaults, so `pwsh` is on the
system Path and its event log manifest is registered.

## Windows PowerShell launcher

`%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe` is a small
launcher (this folder). Programs and installers that run `powershell.exe`
get PowerShell 7 with their command line translated:

- It runs the PowerShell 7 of its own bitness, found under
  `HKLM\SOFTWARE\Microsoft\PowerShellCore\InstalledVersions` in its own
  registry view. Without one it takes `pwsh.exe` from the App Paths key, which
  both views share, then from the folders of the Path, never from the current
  folder: a 32-bit `powershell.exe` runs the
  64-bit PowerShell 7 only when no 32-bit one is installed. With no PowerShell
  7 at all, it prints that PowerShell 7 is needed and exits with 1.
- The Windows PowerShell 5.1 parameters and their abbreviations are mapped to
  the PowerShell 7 ones. `-Version` and `-WorkingDirectory` are ignored. `-PSConsoleFile` is refused,
  as are a `-File` without a `.ps1` file, an `-EncodedCommand` or
  `-EncodedArguments` that is not Base64 and an unknown `-ExecutionPolicy`,
  with the exit code Windows PowerShell uses. PowerShell 7 itself refuses other
  bad values, such as an unknown `-WindowStyle`, and exits with 64 instead of
  -196608.
- `-File -` reads the commands from the standard input, like Windows PowerShell.
- PowerShell 7 ends with `powershell.exe`, except when the console is closed:
  it then runs its exit handlers first. The programs it started keep running.
- The machine execution policy is the one Windows PowerShell keeps under
  `HKLM\SOFTWARE\Microsoft\PowerShell\1\ShellIds\Microsoft.PowerShell`,
  which PowerShell 7 does not read. The launcher copies the
  `powershell.config.json` PowerShell 7 was installed with to a temporary
  file, puts that policy in it, or none when none is set, and passes it with
  `-SettingsFile`. Scripts are then `Restricted` by default and `LocalMachine`
  and `Process` are `Undefined`, as on Windows 11.
- `Set-ExecutionPolicy` for `LocalMachine` changes the temporary file; the
  launcher stores the result in the registry when PowerShell exits. A user who
  may not write that key gets a read-only file and the same access error.
- An administrator's temporary file is in `%SystemRoot%\Temp` and belongs to
  Administrators, with rights for SYSTEM and Administrators only, because its
  settings (`PSModulePath` for example) decide what PowerShell runs.
- A policy under the same key of `HKCU` is passed as `-ExecutionPolicy`, unless
  the command line or `PSExecutionPolicyPreference` sets one. `Get-ExecutionPolicy
  -List` shows it as `Process`.

## Signed scripts

`pwrshsip.dll` (`dll/win32/pwrshsip`) is the subject interface package that
lets `WinVerifyTrust` and PowerShell read the signature block at the end of
`.ps1`, `.psm1`, `.psd1`, `.ps1xml`, `.psc1`, `.cdxml` and `.mof` files.
`AllSigned`, `Get-AuthenticodeSignature` and `Set-AuthenticodeSignature` need
it. The signature covers the text in UTF-16, a byte order mark included, up to
the line break in front of the block.

Without a byte order mark, Windows takes the encoding of a file from its first
32 bytes. A UTF-8 file with only ASCII characters there is hashed as ANSI text,
and `Microsoft.PowerShell.Archive.psm1` is signed that way.

With `AllSigned`, PowerShell 7 asks before it runs a file from a publisher that
is not in the *Trusted Publishers* store, its own files signed by Microsoft
included. With `-NonInteractive` it refuses instead. That is what PowerShell 7
does on Windows too.

## Terminal

Terminal adds a *PowerShell* profile when it finds `pwsh.exe` under
`PowerShell\<major>` in `%ProgramW6432%`, `%ProgramFiles%`,
`%ProgramFiles(x86)%` or `%ProgramFiles(Arm)%`: the newest release, or the
newest preview when no release is installed. It does the same for *Windows
PowerShell* and *Ubuntu*. Profiles are added to an existing `settings.json`
too, and the names Terminal added are kept in `generatedProfiles`, so a
profile the user deleted does not come back; a hidden one stays hidden. When
PowerShell moves to another folder, a *PowerShell* profile that runs a
`pwsh.exe` that no longer exists is pointed at the new one, keeping its
arguments. The *Campbell* and *Campbell Powershell* color schemes have the
values of Windows Terminal.

Terminal and the console host speak win32-input-mode (private mode 9001),
as Windows Terminal and ConPTY do. The console host requests it at startup
and after a reset; Terminal then sends every key as a key-down and a key-up
record with its virtual key, scan code, character, modifier state and repeat
count. PowerShell 7's line editor reads those records, so keys such as
Ctrl+Space, Shift+Enter and the key-up events reach it. A program that reads
in virtual terminal input mode still gets the VT sequences, and a terminal
that does not know the mode keeps sending text as before.

## Limits

- A policy set for `LocalMachine` reaches other `powershell.exe` processes
  only after the one that set it exits.
- Windows PowerShell 5.1 itself, its .NET Framework modules and the
  `powershell_ise.exe` editor are not available.
- PowerShell remoting over WinRM is not available.
- Updates of PowerShell 7 come from new LiberNT component entries, not from
  Microsoft Update.

## Tests

| What | Test |
|---|---|
| Launcher command lines | `submodules/host-tests/powershell`, `powershell_apitest` |
| Component requirements and PowerShell entries | `submodules/host-tests/setup/t_component_requires.c`, `submodules/host-tests/oobeapps` |
| Install order in the package queue | `pkgqueue_unittest` (`PkgqCore`, `PkgqRun`) |
| Machine policy in the settings file | `submodules/host-tests/powershell`, `powershell_apitest` |
| Script signatures | `wintrust_apitest PowerShellSip` |
| Terminal profiles and schemes | `terminal_unittest Profiles` |
| win32-input-mode | `submodules/host-tests/conhost`, `terminal_unittest Win32Input`, `kernel32_apitest PseudoConsoleWin32Input` |
