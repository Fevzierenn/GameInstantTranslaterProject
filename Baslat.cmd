@echo off
if not exist "%~dp0build\release\oyun_ceviri.exe" (
  echo Program derlenmemis: build\release\oyun_ceviri.exe bulunamadi.
  pause
  exit /b 1
)
start "" "%~dp0build\release\oyun_ceviri.exe"
