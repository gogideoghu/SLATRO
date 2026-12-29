@echo off
setlocal
cd /d "%~dp0.."
if not defined UE_ROOT set "UE_ROOT=C:\Program Files\Epic Games\UE_5.9"
if exist "%CD%\.SDK\HostWin64\Win64\VS2026" set "UE_SDKS_ROOT=%CD%\.SDK"
set "BUILD=%UE_ROOT%\Engine\Build\BatchFiles\Build.bat"
set "EDITOR=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "PROJECT=%CD%\SLATRO.uproject"
call "%BUILD%" SLATROEditor Win64 Development "-Project=%PROJECT%" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=4
if errorlevel 1 exit /b 1
if /i "%~1"=="editor" exit /b 0
if /i "%~1"=="keywords" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -Keywords -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="ui" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -OnlyMaterials -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="balance" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -Balance -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="bosses" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -Bosses -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="facilities" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -Facilities -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="encounters" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -Encounters -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="v8" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -V8 -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="v146" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -V146 -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="v122" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -V122 -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="v90" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -V90 -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="v60" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -V60 -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="v6" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -V6 -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="media" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -MediaOnly -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
    if errorlevel 1 exit /b 1
)
if /i "%~1"=="assets" (
    "%EDITOR%" "%PROJECT%" -run=SlatroBake -nullrhi -nosound -unattended -nop4 -NoLiveCoding
    if errorlevel 1 exit /b 1
    "%EDITOR%" "%PROJECT%" -run=SlatroAuthor -Level -Audio -VFX -nullrhi -nosound -unattended -nop4 -NoLiveCoding
    if errorlevel 1 exit /b 1
)
"%EDITOR%" "%PROJECT%" -run=SlatroCheck -nullrhi -nosound -unattended -nop4 -NoLiveCoding -stdout
if errorlevel 1 exit /b 1
if /i "%~1"=="screens" (
    "%EDITOR%" "%PROJECT%" -game -windowed -ResX=1440 -ResY=810 -ForceRes -RenderOffscreen -d3d11 -SlatroTest -SlatroScreens -nosound "-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False" -unattended -nop4 -nosplash -NoLiveCoding
    if errorlevel 1 exit /b 1
)
if /i not "%~1"=="package" exit /b 0
call "%BUILD%" SLATRO Win64 Shipping "-Project=%PROJECT%" -WaitMutex -MaxParallelActions=4
if errorlevel 1 exit /b 1
call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=%PROJECT%" -nop4 -utf8output -nocompileeditor -skipbuildeditor -nocompile -installed -unattended -platform=Win64 -clientconfig=Shipping -skipbuild -cook -stage -package -pak -iostore -compressed -archive "-archivedirectory=%CD%\Builds" -nodebuginfo
if errorlevel 1 exit /b 1
copy /Y "%CD%\Scripts\PlayGuide.txt" "%CD%\Builds\Windows\PlayGuide.txt" >nul
copy /Y "%CD%\Content\SLATRO\Fonts\Galmuri-OFL.txt" "%CD%\Builds\Windows\Galmuri-OFL.txt" >nul
copy /Y "%CD%\Content\SLATRO\Fonts\Silkscreen-OFL.txt" "%CD%\Builds\Windows\Silkscreen-OFL.txt" >nul
copy /Y "%CD%\Content\SLATRO\Fonts\Pretendard-OFL.txt" "%CD%\Builds\Windows\Pretendard-OFL.txt" >nul
exit /b 0

