@echo off
rem The drive of a card (--drive): in the list while the folder that it stands for is there. "ren" stands for the hand that takes it out.
setlocal
set /p at=<C:\t\cards.txt
set at=Z:%at:/=\%
call :list
echo on the card>F:\one.txt
md F:\folder
copy F:\one.txt F:\folder\two.txt >nul
type F:\folder\two.txt
type %at%\card\one.txt
vol F: | find "Card" >nul && echo its label
ren %at%\card card.out
call :list
type F:\one.txt >nul 2>nul || echo nothing to read
ren %at%\card.out card
call :list
type F:\one.txt
move F:\one.txt C:\t\cards.tmp >nul && type C:\t\cards.tmp
del C:\t\cards.tmp
dir /b F:\
exit /b 0
:list
fsutil fsinfo drives | find "F:\" >nul && (echo F: is there) || echo no F:
exit /b 0
