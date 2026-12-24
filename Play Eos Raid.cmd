@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\Play.ps1" -EosRaid
if errorlevel 1 pause
