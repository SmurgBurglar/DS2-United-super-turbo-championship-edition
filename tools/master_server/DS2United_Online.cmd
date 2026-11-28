@echo off
cd /d "%~dp0"
py -3 server_browser_gui.py
if errorlevel 1 pause
