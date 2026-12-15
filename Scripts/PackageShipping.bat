@echo off
rem NULL-ACTION: FINAL RELEASE build (Shipping) into Packaged\Windows.
rem NOTE: Shipping has no console (~), so console chat and owner commands (NAGod, NASpawn...)
rem do not work in it yet. Use PackageWindows.bat (Development) for playtests until the
rem in-game chat/admin box replaces the console.
rem Run it with the editor CLOSED. First package takes a long time (shaders compile).
rem If Unreal is installed somewhere else, change UE_ROOT below.
set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set PROJECT=%~dp0..\NullAction.uproject
set OUT=%~dp0..\Packaged

if not exist "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" (
  echo Could not find Unreal at "%UE_ROOT%". Edit UE_ROOT at the top of this file.
  pause
  exit /b 1
)

echo Packaging NULL-ACTION for Windows (Shipping)...
call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJECT%" -noP4 -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -iostore -archive -archivedirectory="%OUT%" -utf8output
if errorlevel 1 (
  echo.
  echo PACKAGING FAILED. Scroll up for the first red "Error" line and send it.
  pause
  exit /b 1
)
echo.
echo Done. The game is in "%OUT%\Windows". Run NullAction.exe there.
pause
