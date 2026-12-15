@echo off
rem NULL-ACTION: playtest build (Development) into Packaged_Dev\Windows. Console (~), chat and owner
rem commands work. Run it with the editor CLOSED; the first package takes a long time.
set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set PROJECT=%~dp0..\NullAction.uproject
set OUT=%~dp0..\Packaged_Dev
call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJECT%" -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="%OUT%" -utf8output
if errorlevel 1 ( echo PACKAGING FAILED - send the first red Error line. & pause & exit /b 1 )
echo Done: "%OUT%\Windows\NullAction.exe"
pause
