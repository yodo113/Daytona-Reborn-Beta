@echo off
rem Runs setup.ps1 whatever the PowerShell execution policy of this PC is
rem (Windows blocks .ps1 scripts by default). Same options as setup.ps1.
set DAYTONA_SETUP_PAUSE=1
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup.ps1" %*
exit /b %ERRORLEVEL%
