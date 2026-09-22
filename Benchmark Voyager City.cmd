@echo off
powershell -NoProfile -File "%~dp0Scripts\Test-VoyagerProduction.ps1" -Packaged -Benchmark -HomeBase -TrafficStress -Quality 2
pause
