@echo off
setlocal
"%~dp0python.exe" -B -u "%~dp0runner.py" %*
exit /b %errorlevel%
