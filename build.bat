@echo off
rem Build chamina-cpp — the standalone C++ engine.
rem
rem Prereqs: MinGW-w64 g++ on PATH (or set GXX to its full path).
rem   Everything else (json / stb_truetype / earcut / stb_image_write) is
rem   vendored in vendor\ — no package manager involved.
rem
rem Output: dist\chamina-cpp.exe (statically linked, no runtime DLLs).

setlocal
cd /d "%~dp0."

rem Prefer the known-good MinGW-w64 on this machine; fall back to PATH g++.
if "%GXX%"=="" (
  if exist D:\mingw64\bin\g++.exe (set GXX=D:\mingw64\bin\g++.exe) else (
    if exist C:\winlibs\bin\g++.exe (set GXX=C:\winlibs\bin\g++.exe) else (set GXX=g++)
  )
)

if not exist dist mkdir dist

rem Assemble chamina.h from the <=1000-line chunks in src/ before compiling.
echo [build] amalgamate src/*.cpp -^> chamina.h
%GXX% -O2 -std=c++17 -static -static-libgcc -static-libstdc++ ^
  tools\amalgamate.cpp -o dist/amalgamate.exe || exit /b 1
dist\amalgamate.exe || exit /b 1

echo [build] %GXX% -O2 -std=c++17 -fopenmp -static -Ivendor chamina_cli.cpp
%GXX% -O2 -std=c++17 -fopenmp -static -static-libgcc -static-libstdc++ ^
  -Ivendor chamina_cli.cpp -o dist/chamina-cpp.exe -lshell32 || exit /b 1

echo [build] ok -^> dist\chamina-cpp.exe
dist\chamina-cpp.exe 2>&1 | findstr /C:"usage" >nul || (echo [build] smoke test failed & exit /b 1)
echo [build] smoke ok
