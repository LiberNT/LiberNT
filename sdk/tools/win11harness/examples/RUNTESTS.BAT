@echo off
setlocal EnableExtensions
set "P=%~d0"
if not exist "%P%\RESULTS" mkdir "%P%\RESULTS"
echo HARNESS_MARKER %DATE% %TIME% > "%P%\RESULTS\MARKER.TXT"
ver >> "%P%\RESULTS\MARKER.TXT" 2>&1
whoami >> "%P%\RESULTS\MARKER.TXT" 2>&1
echo VALIDATION_RC=0 >> "%P%\RESULTS\MARKER.TXT"
shutdown /s /t 2
exit /b 0
