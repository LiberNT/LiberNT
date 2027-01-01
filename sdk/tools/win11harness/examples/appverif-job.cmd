@echo off
rem Example job: validate a LiberNT ANYHOST binary under Microsoft Application Verifier
rem on genuine Windows 11. Runs inside the guest through the xshell channel.
rem Expected layout: the harness uploaded this script, the target binary and
rem appverif.msi into the payload drive or the user profile kit directory.
setlocal EnableExtensions
set "P=%~d0"
set "R=%P%\RESULTS"
if not exist "%R%" mkdir "%R%"
rem 1. Install Application Verifier. Overlays are throwaway, so this runs at every boot.
rem    appverif.msi comes from the Windows SDK and is not redistributable: copy it into the kit yourself.
if not exist "%windir%\System32\appverif.exe" msiexec /i "%P%\appverif.msi" /qn /norestart > "%R%\av-msi.txt" 2>&1
echo msi-rc=%ERRORLEVEL% >> "%R%\av-msi.txt"
ping -n 5 127.0.0.1 >nul 2>&1
if exist "%windir%\System32\appverif.exe" (echo AV-PRESENT > "%R%\av.txt") else echo AV-MISSING > "%R%\av.txt"
rem 2. Arm the verifier layers for the target binary. Names match the binary file name, not the path.
set "AV=%windir%\System32\appverif.exe"
set "LAYERS=Exceptions Handles Heaps Leak Memory SRWLock Threadpool TLS"
"%AV%" -enable %LAYERS% -for target.exe > "%R%\av-arm.txt" 2>&1
echo arm-rc=%ERRORLEVEL% >> "%R%\av-arm.txt"
rem 3. Run the real workload. Replace with the actual task of the binary under test.
start "" cmd /c "%P%\target.exe /c %P%\workload.bat > %P%\out.txt 2> %P%\err.txt & echo rc=%%ERRORLEVEL%% > %P%\rc.txt"
ping -n 6 127.0.0.1 >nul 2>&1
rem 4. Prove the engine is attached inside the live process: verifier.dll, vrfcore.dll, vfbasics.dll must appear.
tasklist /m verifier.dll > "%R%\av-modules.txt" 2>&1
ping -n 9 127.0.0.1 >nul 2>&1
copy /y "%P%\out.txt" "%R%\out.txt" >nul 2>&1
copy /y "%P%\rc.txt" "%R%\rc.txt" >nul 2>&1
rem 5. Export the verifier log. A run with no violation entries is only meaningful together
rem    with a positive control: arm a known-bad binary once and confirm a violation record appears.
"%AV%" -export log -for target.exe -with To="%P%\target-verif.xml" > "%R%\av-export.txt" 2>&1
echo export-rc=%ERRORLEVEL% >> "%R%\av-export.txt"
copy /y "%P%\target-verif.xml" "%R%\target-verif.xml" >nul 2>&1
shutdown /s /t 2
exit /b 0
