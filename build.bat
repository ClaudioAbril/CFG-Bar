@echo off
setlocal
g++ -std=c++20 -O2 -mwindows -s ^
  src\main.cpp src\apps.cpp src\search.cpp src\launch.cpp src\calculator.cpp ^
  -o CFG-Bar.exe ^
  -ld2d1 -ldwrite -ldxgi -ldwmapi -lole32 -lshell32 -luser32 -lgdi32 -luuid ^
  -static-libgcc -static-libstdc++
if errorlevel 1 exit /b 1
if not exist dist mkdir dist
copy /y CFG-Bar.exe dist\CFG-Bar.exe >nul
if not exist dist\config mkdir dist\config
copy /y config\apps.txt dist\config\apps.txt >nul
copy /y config\settings.txt dist\config\settings.txt >nul
echo Build OK: CFG-Bar.exe
