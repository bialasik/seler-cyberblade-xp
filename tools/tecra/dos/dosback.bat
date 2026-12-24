@ECHO OFF
REM Z pierwszej linii DOSSTART.BAT, gdy dos.py wychodzi z Windows bez restartu. Oddaje oryginalny DOSSTART.BAT
REM i konczy: program ze skrotu (DAGENT.COM) uruchamia zaraz potem sam Windows.
DEL C:\TRIDTEST\DOS\PIF.FLG
IF EXIST C:\TRIDTEST\DOS\DOSSTART.SAV COPY C:\TRIDTEST\DOS\DOSSTART.SAV C:\WINDOWS\DOSSTART.BAT > NUL
