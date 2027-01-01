@echo off
rem The processors and the memory of a container with limits (src\limits.cpp); test_device.sh gives the kernel the limits.
echo environment: %NUMBER_OF_PROCESSORS%
C:\t\limits.exe
echo exit code %errorlevel%
