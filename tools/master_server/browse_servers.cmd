@echo off
cd /d "%~dp0"
py -3 directory_client.py --master https://ds2-master.duckdns.org list
pause
