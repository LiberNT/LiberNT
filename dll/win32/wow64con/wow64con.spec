# Windows 11 build 26300 amd64 wow64con.dll exports exactly one named
# ordinal (read-only dumpbin //EXPORTS of C:\Windows\System32\wow64con.dll,
# x64 machine, evidence/host-dumps/wow64con-exports.txt). The entry point is
# undocumented in every SDK; shipped as a stub so the module can serve its
# KnownDll mapping role until its purpose is studied.
1 stub sdwhcon
