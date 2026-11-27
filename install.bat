@echo off
setlocal
rem Installs OBS Send (VST3 for Ableton Live) and Ableton Send (OBS Studio plugin).
rem Asks for administrator rights because both folders are inside Program Files.

net session >nul 2>&1
if errorlevel 1 (
  echo Asking Windows for administrator permission. Answer Yes in the prompt, Alt plus Y.
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)

set "HERE=%~dp0"
set "VST3DIR=%CommonProgramFiles%\VST3"
set "OBSDIR=%ProgramFiles%\obs-studio"

echo.
echo Step 1 of 2: installing the OBS Send VST3 plugin for Ableton Live.
if not exist "%VST3DIR%" mkdir "%VST3DIR%"
xcopy /e /i /y /q "%HERE%vst3\OBS Send.vst3" "%VST3DIR%\OBS Send.vst3" >nul
if errorlevel 1 (
  echo Failed. Could not copy to "%VST3DIR%". Close Ableton Live and run this again.
  goto :fail
)
echo Done. Installed to "%VST3DIR%\OBS Send.vst3".

echo.
echo Step 2 of 2: installing the Ableton Send plugin for OBS Studio.
if not exist "%OBSDIR%\bin\64bit\obs64.exe" (
  echo Failed. OBS Studio was not found in "%OBSDIR%".
  echo Copy obs\ableton-send.dll into the obs-plugins\64bit folder of your OBS install yourself.
  goto :fail
)
copy /y "%HERE%obs\ableton-send.dll" "%OBSDIR%\obs-plugins\64bit\ableton-send.dll" >nul
if errorlevel 1 (
  echo Failed. Could not copy into OBS. Close OBS Studio and run this again.
  goto :fail
)
echo Done. Installed to "%OBSDIR%\obs-plugins\64bit\ableton-send.dll".

echo.
echo Installation finished. Restart Ableton Live and OBS Studio if they are open.
echo Read README.txt for the next steps.
echo Press any key to close this window.
pause >nul
exit /b 0

:fail
echo.
echo Installation did not finish. Press any key to close this window.
pause >nul
exit /b 1
