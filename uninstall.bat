@echo off
net session >nul 2>&1
if errorlevel 1 (
  echo Asking Windows for administrator permission. Answer Yes in the prompt, Alt plus Y.
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)
rmdir /s /q "%CommonProgramFiles%\VST3\OBS Send.vst3" 2>nul
del /q "%ProgramFiles%\obs-studio\obs-plugins\64bit\ableton-send.dll" 2>nul
echo OBS Send and Ableton Send have been removed. Press any key to close this window.
pause >nul
