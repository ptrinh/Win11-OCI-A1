@echo off
rem A Vulkan driver that was chosen in place of the phone's own (test_device.sh) is given up after two programs that crash or hang before
rem it has drawn anything. Programs that end in order are not counted, and nothing is once it has drawn something (src\vk_draw.cpp).
for /l %%i in (1,1,3) do (
    C:\t\vk_smoke.exe >nul
    call :left "asked %%i"
)
C:\t\vk_objects.exe >nul
call :left "objects"
C:\t\vk_draw.exe >nul
call :left "drawn"
exit /b 0
:left
rem The program with the driver ends a little after the one that asked it.
for /l %%i in (1,1,12) do if exist C:\t\vkdriver\tries for %%f in (C:\t\vkdriver\tries) do if %%~zf gtr 0 ping -n 2 127.0.0.1 >nul
set tries=0
if exist C:\t\vkdriver\tries for %%f in (C:\t\vkdriver\tries) do set tries=%%~zf
set works=no
if exist C:\t\vkdriver\works set works=yes
echo %~1: counted %tries%, works: %works%
exit /b 0
