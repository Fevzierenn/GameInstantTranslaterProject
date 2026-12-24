@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\start-live-ocr.ps1" -Live
if errorlevel 1 pause
