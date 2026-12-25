@echo off
setlocal
powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0scripts\Build.ps1" %*
exit /b %ERRORLEVEL%
