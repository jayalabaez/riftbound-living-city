@echo off
title Riftbound Voyager - latest build
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Scripts\Play-Latest.ps1" %*
if errorlevel 1 (
    echo.
    echo The game could not be started. The messages above say why.
    pause
)
