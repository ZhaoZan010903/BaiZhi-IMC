@echo off
setlocal DisableDelayedExpansion
set "PSHOST=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if exist "%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe" set "PSHOST=%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe"
set "SETUP=%~dp0Setup.ps1"
cd /d "%SystemRoot%\System32"
"%PSHOST%" -NoLogo -NoProfile -ExecutionPolicy RemoteSigned -File "%SETUP%" -Action Install
set "RC=%ERRORLEVEL%"
pause
exit /b %RC%
