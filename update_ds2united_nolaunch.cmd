@echo off
:: DS2 United: the same update as update_ds2united.cmd, but the game is not started afterwards.
:: Keep it in the same folder as update_ds2united.cmd (C:\claude); options pass on (keepzip, merge, a zips path).
call "%~dp0update_ds2united.cmd" nolaunch %*
