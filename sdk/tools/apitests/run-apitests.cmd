@echo off
rem PROJECT:     LiberNT API tests
rem LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
rem PURPOSE:     Run every test of an API test executable
rem COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
rem Runs every test of an apitest executable (one test per invocation, like the
rem ReactOS test runner) and appends all output to a text file for compare.py.
rem
rem Usage: run-apitests.cmd <apitest.exe> [output.txt]   (default output: <exe>.run.txt)
rem Set APITEST_UNC_SHARE, APITEST_UNC_USER and WINETEST_REPORT_SUCCESS=1 before.
setlocal EnableDelayedExpansion
set EXE=%~1
if "%EXE%"=="" (
    echo Usage: run-apitests.cmd ^<apitest.exe^> [output.txt]
    exit /b 2
)
set OUT=%~2
if "%OUT%"=="" set OUT=%~n1.run.txt
if exist "%OUT%" del "%OUT%"
for /f "usebackq tokens=* delims=" %%t in (`"%EXE%" ^| findstr /r /c:"^    [A-Za-z]"`) do (
    echo ==== %%t>>"%OUT%"
    "%EXE%" %%t>>"%OUT%" 2>&1
    echo ==== exit !errorlevel!>>"%OUT%"
)
type "%OUT%" | findstr /r /c:"tests executed"
exit /b 0
