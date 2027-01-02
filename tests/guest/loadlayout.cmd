@echo off
rem A layout that a program loads while Windows runs (src\loadlayout.cpp); test_device.sh gives the kernel the US layout alone.
C:\t\loadlayout.exe
echo exit code %errorlevel%
