@rem PROJECT:     LiberNT API tests
@rem LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
@rem PURPOSE:     Verify a fresh Claude Desktop installation and launch.
@rem COPYRIGHT:   Copyright 2026 LiberNT
@echo off
setlocal
set "HOMEAPP=%LOCALAPPDATA%\AnthropicClaude"
set "KEY=HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\AnthropicClaude"
set "SHA=8dc26a3418d84959a831255ebbfb0fbb5ddaf2d908021a9433ae46f1222a6057"
if exist "%HOMEAPP%" exit /b 1
reg query "%KEY%" >nul 2>&1 && exit /b 1
set "MATCH="
for /f "delims=" %%H in ('certutil -hashfile "%~dp0ClaudeSetup.exe" SHA256') do if /i "%%H"=="%SHA%" set "MATCH=1"
if not defined MATCH exit /b 1
start "" /wait "%~dp0ClaudeSetup.exe" --silent
if not "%errorlevel%"=="0" exit /b 1
set "VERSION="
for /f "tokens=1,2,3" %%A in ('reg query "%KEY%" /v DisplayVersion') do if /i "%%A"=="DisplayVersion" set "VERSION=%%C"
if not "%VERSION%"=="6.28899.6" exit /b 1
if not exist "%HOMEAPP%\Claude.exe" exit /b 1
"%~dp0launch-window.exe" "%HOMEAPP%\app-%VERSION%\Claude.exe" Claude
exit /b %errorlevel%
