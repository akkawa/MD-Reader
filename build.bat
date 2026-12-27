@echo off
setlocal
cd /d "%~dp0"
if not exist build mkdir build
windres -Ires res/app.rc -O coff -o build/app.res || exit /b 1
gcc -O2 -s -municode -mwindows -static -Wall -o MDReader.exe src/main.c build/app.res -lcomdlg32 -lcomctl32 -lshell32 -lgdi32 -luser32 -ladvapi32 -ldwmapi -luxtheme || exit /b 1
echo Built MDReader.exe
