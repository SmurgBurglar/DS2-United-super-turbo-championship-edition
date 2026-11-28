@echo off
cd /d "%~dp0"
rem Local test directory: loopback only, accepts LAN/loopback addresses. See README.md for public deployment.
py -3 master_server.py --host 127.0.0.1 --port 8787 --allow-private-addresses
pause
