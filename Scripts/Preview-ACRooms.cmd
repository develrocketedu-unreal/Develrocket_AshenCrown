@echo off
setlocal
rem Two local UE game windows. No EOS credentials or PowerShell required.
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "PROJECT=%ROOT%\Project_AshenCrown.uproject"
set "UE=%UE_5_9_ROOT%"
if not defined UE for /f "tokens=2,*" %%A in ('reg.exe query "HKLM\SOFTWARE\EpicGames\Unreal Engine\5.9" /v InstalledDirectory 2^>nul') do if /i "%%A"=="REG_SZ" set "UE=%%B"
if not defined UE if exist "%ProgramFiles%\Epic Games\UE_5.9\Engine" set "UE=%ProgramFiles%\Epic Games\UE_5.9"
if not defined UE set "UE=%USERPROFILE%\Epic Games\UE_5.9"
set "EDITOR=%UE%\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%EDITOR%" (
    echo Set UE_5_9_ROOT to the UE 5.9 folder containing Engine.
    goto failed
)
call "%UE%\Engine\Build\BatchFiles\Build.bat" Project_AshenCrownEditor Win64 Development -Project="%PROJECT%" -WaitMutex -NoHotReloadFromIDE
if errorlevel 1 goto failed
if not exist "%ROOT%\Plugins\ACRooms\Binaries\Win64\UnrealEditor-ACRooms.dll" goto failed
if /i "%~1"=="-Check" exit /b 0

set "FLAGS=-game -CustomConfig=ACRoomsLocal -MULTIHOME=127.0.0.1 -Multiprocess -NoLiveCoding -NoSplash -NoLoadingScreen -NoScreenMessages -nop4 -windowed -ResX=1100 -ResY=650"
set "LOG=%ROOT%\Saved\ACRooms\Preview-%RANDOM%"
if not exist "%ROOT%\Saved\ACRooms" mkdir "%ROOT%\Saved\ACRooms"
start "" /D "%ROOT%" "%EDITOR%" "%PROJECT%" %FLAGS% -ExecCmds="t.MaxFPS 45" -port=17977 -ModelContextProtocolPort=18077 -WinX=30 -WinY=40 -abslog="%LOG%-1.log"
start "" /D "%ROOT%" "%EDITOR%" "%PROJECT%" %FLAGS% -ExecCmds="t.MaxFPS 45" -port=17978 -ModelContextProtocolPort=18078 -WinX=240 -WinY=110 -abslog="%LOG%-2.log"
exit /b 0

:failed
echo ACRooms preview could not start. Check the engine path and the editor build.
if /i not "%~1"=="-Check" pause
exit /b 1
