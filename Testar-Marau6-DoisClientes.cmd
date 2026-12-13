@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Test-Marau6Standalone.ps1" -Render -KeepRunning
if errorlevel 1 pause
