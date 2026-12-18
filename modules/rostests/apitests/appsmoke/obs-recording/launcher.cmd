@rem PROJECT:     LiberNT API tests
@rem LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
@rem PURPOSE:     Install OBS and record the parity scene.
@rem COPYRIGHT:   Copyright 2026 LiberNT

@echo off
setlocal EnableExtensions EnableDelayedExpansion
set "OUT=%~dp0obs-result"
if exist "%OUT%" exit /b 1
mkdir "%OUT%" || exit /b 1
if exist "%ProgramFiles%\obs-studio\bin\64bit\obs64.exe" goto failed
start "" /wait "%~dp0obs.exe" /S
set "RC=%errorlevel%"
echo installer_exit=%RC% > "%OUT%\install.txt"
if not "%RC%"=="0" goto failed
set "PROFILE=%APPDATA%\obs-studio\basic\profiles\RecordingParity"
set "SCENES=%APPDATA%\obs-studio\basic\scenes"
if exist "%PROFILE%" goto failed
if exist "%SCENES%\RecordingParity.json" goto failed
mkdir "%PROFILE%" || goto failed
if not exist "%SCENES%" mkdir "%SCENES%" || goto failed
set "DRIVE=%~d0"
(
echo [General]
echo Name=RecordingParity
echo [Output]
echo Mode=Simple
echo FilenameFormatting=RecordingParity
echo [SimpleOutput]
echo FilePath=%DRIVE%/obs-result
echo RecFormat2=mkv
echo RecEncoder=x264
echo RecQuality=Small
echo [Video]
echo BaseCX=640
echo BaseCY=360
echo OutputCX=640
echo OutputCY=360
echo FPSType=0
echo FPSCommon=10
) > "%PROFILE%\basic.ini"
(
for /f "usebackq delims=" %%L in ("%~dp0scene.json") do (
    set "LINE=%%L"
    echo !LINE:PAYLOAD=%DRIVE%!
)
) > "%SCENES%\RecordingParity.json"
cd /d "%ProgramFiles%\obs-studio\bin\64bit" || goto failed
start "" /wait obs64.exe --profile RecordingParity --collection RecordingParity --startrecording --disable-shutdown-check
if not exist "%OUT%\finished.txt" goto failed
exit /b 0
:failed
echo Failed > "%OUT%\failed.txt"
exit /b 1
