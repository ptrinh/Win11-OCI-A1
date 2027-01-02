@echo off
rem The Task Scheduler. Installers register tasks with it.
schtasks /create /tn PntTask /tr notepad.exe /sc onlogon /f
schtasks /query /tn PntTask /fo csv /nh
schtasks /delete /tn PntTask /f
schtasks /query /tn PntTask 2>&1
sc.exe query schedule | find "STATE"
rem A task of the user runs when it is asked to: the service asks the User Manager who is logged on.
del C:\t\tasks-ran.txt 2>nul
schtasks /create /tn PntRun /tr "cmd.exe /c echo it ran>C:\t\tasks-ran.txt" /sc once /st 00:00 /f >nul 2>&1
schtasks /run /tn PntRun >nul 2>&1
for /l %%i in (1,1,30) do if not exist C:\t\tasks-ran.txt ping -n 2 127.0.0.1 >nul
if exist C:\t\tasks-ran.txt (type C:\t\tasks-ran.txt) else echo it did not run
schtasks /delete /tn PntRun /f >nul 2>&1
