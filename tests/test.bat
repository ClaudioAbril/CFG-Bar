@echo off
setlocal
cd /d "%~dp0\.."

if not exist third_party\sqlite3\sqlite3.c (
    echo sqlite3 vendored source missing
    exit /b 1
)

gcc -O2 -c third_party\sqlite3\sqlite3.c -Ithird_party\sqlite3 -o sqlite3.o
if errorlevel 1 exit /b 1

g++ -std=c++20 -O2 tests\test_search.cpp src\search.cpp -o tests\test_search.exe
if errorlevel 1 exit /b 1
tests\test_search.exe
if errorlevel 1 exit /b 1

g++ -std=c++20 -O2 tests\test_cache_meta.cpp src\scan_cache.cpp sqlite3.o -Ithird_party\sqlite3 -o tests\test_cache_meta.exe
if errorlevel 1 exit /b 1
tests\test_cache_meta.exe
if errorlevel 1 exit /b 1

g++ -std=c++20 -O2 -Isrc tests\test_incremental.cpp src\apps.cpp src\calculator.cpp src\launch.cpp -o tests\test_incremental.exe -lshell32 -luser32 -lgdi32 -lole32
if errorlevel 1 exit /b 1
tests\test_incremental.exe
if errorlevel 1 exit /b 1

echo ALL TESTS OK
