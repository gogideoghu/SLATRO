@echo off
setlocal
call "%~dp0Scripts\Build.cmd" open
if errorlevel 1 (
    pause
    exit /b 1
)
exit /b 0
