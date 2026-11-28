@echo off
cd /d "%~dp0"
rem LAN/VPN directory: listens on every network interface of this PC, accepts LAN/VPN addresses.
rem Players set [Browser] MasterUrl=http://<this PC's LAN IP>:8787. Allow TCP 8787 in the Windows firewall.
rem Plain HTTP: use it only on a network you trust. See README.md for public deployment.
py -3 master_server.py --host 0.0.0.0 --port 8787 --allow-private-addresses
pause
