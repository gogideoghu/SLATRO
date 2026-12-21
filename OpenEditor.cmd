@echo off
setlocal
cd /d "%~dp0"
if not defined UE_ROOT set "UE_ROOT=C:\Program Files\Epic Games\UE_5.9"
if exist "%~dp0.SDK\HostWin64\Win64\VS2026" set "UE_SDKS_ROOT=%~dp0.SDK"
if not exist "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe" (
    echo Set UE_ROOT to the Unreal Engine 5.9 installation directory.
    pause
    exit /b 1
)
if not exist "%~dp0Binaries\Win64\UnrealEditor-SLATRO.dll" (
    call "%~dp0Scripts\Build.cmd" editor
    if errorlevel 1 exit /b 1
)
start "" "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0SLATRO.uproject" -NoLiveCoding
