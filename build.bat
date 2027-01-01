@echo off
setlocal
cd /d "%~dp0"
gcc -c third_party\sqlite3\sqlite3.c -Ithird_party\sqlite3 -o sqlite3.o
if errorlevel 1 exit /b 1
g++ -std=c++20 -O2 -mwindows -s ^
  src\main.cpp src\apps.cpp src\search.cpp src\launch.cpp src\calculator.cpp src\scan_cache.cpp ^
  sqlite3.o -Ithird_party\sqlite3 ^
  -o CFG-Bar.exe ^
  -ld2d1 -ldwrite -ldxgi -ldwmapi -lole32 -lshell32 -luser32 -lgdi32 -luuid ^
  -static-libgcc -static-libstdc++
if errorlevel 1 exit /b 1
if not exist dist mkdir dist
copy /y CFG-Bar.exe dist\CFG-Bar.exe >nul
if not exist dist\config mkdir dist\config
copy /y config\apps.txt dist\config\apps.txt >nul
copy /y config\settings.txt dist\config\settings.txt >nul
if exist config\disk_scan.sqlite copy /y config\disk_scan.sqlite dist\config\disk_scan.sqlite >nul
echo Build OK: CFG-Bar.exe
