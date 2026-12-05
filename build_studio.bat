@echo off
rem Build chamina-studio - the visual GUI workbench for the chamina engine.
rem
rem Prereqs: MinGW-w64 g++ (C:\winlibs or D:\mingw64 or PATH). Dear ImGui is
rem vendored under vendor\imgui\. D3D11/winmm/comdlg32 come with Windows.
rem
rem Output: dist\chamina-studio.exe (statically linked, no runtime DLLs).

setlocal
cd /d "%~dp0."

rem Prefer known-good MinGW-w64 toolchains; fall back to PATH g++.
if "%GXX%"=="" (
  if exist D:\mingw64\bin\g++.exe (set GXX=D:\mingw64\bin\g++.exe) else (
    if exist C:\winlibs\bin\g++.exe (set GXX=C:\winlibs\bin\g++.exe) else (set GXX=g++)
  )
)

if not exist dist mkdir dist

rem Assemble chamina.h from the <=1000-line chunks in src/ before compiling.
echo [studio] amalgamate src/*.cpp -^> chamina.h
%GXX% -O2 -std=c++17 -static -static-libgcc -static-libstdc++ ^
  tools\amalgamate.cpp -o dist/amalgamate.exe || exit /b 1
dist\amalgamate.exe || exit /b 1

echo [studio] %GXX% studio/*.cpp + imgui -^> dist\chamina-studio.exe
%GXX% -O2 -std=c++17 -fopenmp -municode -static -static-libgcc -static-libstdc++ ^
  -DUNICODE -D_UNICODE ^
  -I. -Ivendor -Ivendor\imgui -Ivendor\imgui\backends ^
  studio\chamina_impl.cpp ^
  studio\studio_theme.cpp ^
  studio\studio_audio.cpp ^
  studio\studio_bridge.cpp ^
  studio\studio_ui.cpp ^
  studio\studio_timeline.cpp ^
  studio\studio_main.cpp ^
  vendor\imgui\imgui.cpp ^
  vendor\imgui\imgui_draw.cpp ^
  vendor\imgui\imgui_tables.cpp ^
  vendor\imgui\imgui_widgets.cpp ^
  vendor\imgui\backends\imgui_impl_win32.cpp ^
  vendor\imgui\backends\imgui_impl_dx11.cpp ^
  -o dist\chamina-studio.exe ^
  -ld3d11 -ldxgi -ld3dcompiler -lwinmm -lcomdlg32 -lshell32 -ldxguid -luuid -lole32 ^
  -lgdi32 -ldwmapi -limm32 || exit /b 1

echo [studio] ok -^> dist\chamina-studio.exe
exit /b 0
