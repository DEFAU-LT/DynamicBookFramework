@echo off
rem Double-click to build book.swf (JPEXS compile + splice into vanilla) and deploy it to MO2.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0swf\build-swf.ps1" %*
pause
