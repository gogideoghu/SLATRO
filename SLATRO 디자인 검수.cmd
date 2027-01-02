@echo off
setlocal
cd /d "%~dp0"
if not defined UE_ROOT set "UE_ROOT=%ProgramFiles%\Epic Games\UE_5.9"
set "EDITOR=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%EDITOR%" goto missing
if not exist "Builds\ReviewData\Targets.json" goto missing
if not exist "Plugins\SlatroReview\Binaries\Win64\UnrealEditor-SlatroReview.dll" goto missing
set "WAITFLAG="
if /i "%~1"=="--verify" set "WAITFLAG=/wait"
set "QA="
if /i "%~1"=="--verify" set "QA=-ReviewAutomation -RenderOffscreen -unattended -nosound -NoSplash -NoCrashDialog -LogCmds="LogAutomationTest Log""
start "" %WAITFLAG% "%EDITOR%" "%CD%\SLATRO.uproject" -SlatroReviewHub -nop4 -NoLiveCoding -DisablePlugins=AndroidFileServer -d3d11 "-UserDir=%CD%\Builds\ReviewData\Hub" "-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False" %QA%
exit /b %errorlevel%
:missing
echo Check UE_ROOT and run Scripts\Prepare-Review.ps1 from this checkout first.
pause
exit /b 1
