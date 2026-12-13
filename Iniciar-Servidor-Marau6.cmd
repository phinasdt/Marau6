@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\Start-Marau6Dedicated.ps1"
if errorlevel 1 pause
