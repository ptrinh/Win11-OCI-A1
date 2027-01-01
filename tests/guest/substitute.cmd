@echo off
rem A language with the keys of another layout (src\substitute.cpp); test_device.sh gives the kernel the two layouts.
C:\t\substitute.exe
echo exit code %errorlevel%
