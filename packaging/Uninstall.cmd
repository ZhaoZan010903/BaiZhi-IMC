@echo off
setlocal DisableDelayedExpansion
set "PSHOST=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if exist "%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe" set "PSHOST=%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe"
set "SETUP=%~dp0Setup.ps1"
cd /d "%SystemRoot%\System32"
rem The installed copy of this wrapper can be deleted while PowerShell runs.
(
  "%PSHOST%" -NoLogo -NoProfile -ExecutionPolicy RemoteSigned -File "%SETUP%" -Action Uninstall
  if errorlevel 1 (
    pause
    exit /b 1
  )
  pause
  exit /b 0
)
