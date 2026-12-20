@echo off
setlocal EnableExtensions
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "BUILD=%ROOT%\build"
if not exist "%BUILD%" mkdir "%BUILD%"

rem ---- Visual Studio toolchain -------------------------------------------------
set "VCVARS="
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
  for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
)
if not defined VCVARS if exist "D:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=D:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS (
  echo [FloatPic] vcvars64.bat not found. Install Visual Studio 2022 with Desktop development with C++.
  exit /b 1
)
call "%VCVARS%" >nul 2>&1

rem ---- Windows SDK (fill in explicitly when vcvars could not detect it) ----------
set "SDKV=10.0.22621.0"
if exist "D:\Windows Kits\10\Include\%SDKV%\um\windows.h" set "SDKROOT=D:\Windows Kits\10"
if not defined SDKROOT if exist "%ProgramFiles(x86)%\Windows Kits\10\Include\%SDKV%\um\windows.h" set "SDKROOT=%ProgramFiles(x86)%\Windows Kits\10"
if not defined SDKROOT (
  echo [FloatPic] Windows SDK %SDKV% not found.
  exit /b 1
)
set "INCLUDE=%INCLUDE%;%SDKROOT%\Include\%SDKV%\ucrt;%SDKROOT%\Include\%SDKV%\shared;%SDKROOT%\Include\%SDKV%\um;%SDKROOT%\Include\%SDKV%\winrt;%SDKROOT%\Include\%SDKV%\cppwinrt"
set "LIB=%LIB%;%SDKROOT%\Lib\%SDKV%\ucrt\x64;%SDKROOT%\Lib\%SDKV%\um\x64"

rem ---- Resource compiler (GNU windres ships with Qt / MinGW) --------------------
if not defined WINDRES if exist "D:\Qt\Tools\mingw1310_64\bin\windres.exe" set "WINDRES=D:\Qt\Tools\mingw1310_64\bin\windres.exe"
if not defined WINDRES if exist "C:\Qt\Tools\mingw1310_64\bin\windres.exe" set "WINDRES=C:\Qt\Tools\mingw1310_64\bin\windres.exe"
if not defined WINDRES for %%i in (windres.exe) do set "WINDRES=%%~$PATH:i"
if not defined WINDRES (
  echo [FloatPic] windres.exe not found. Install MinGW-w64 or Qt's MinGW kit.
  exit /b 1
)

echo [FloatPic] Compiling main.cpp ...
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /permissive- /guard:cf /Zc:__cplusplus ^
   /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00 ^
   /I"%ROOT%\src" /I"%ROOT%\res" /c "%ROOT%\src\main.cpp" /Fo"%BUILD%\main.obj"
if errorlevel 1 exit /b 1

echo [FloatPic] Compiling resources ...
pushd "%ROOT%\res"
"%WINDRES%" -c 65001 app.rc -o "%BUILD%\app.res.o"
set "RCERR=%errorlevel%"
popd
if not "%RCERR%"=="0" exit /b 1

echo [FloatPic] Linking ...
link /nologo /SUBSYSTEM:WINDOWS /MACHINE:X64 /MANIFEST:NO /INCREMENTAL:NO /OPT:REF /OPT:ICF ^
     /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /GUARD:CF ^
     /OUT:"%BUILD%\FloatPic.exe" "%BUILD%\main.obj" "%BUILD%\app.res.o" ^
     gdiplus.lib ole32.lib uuid.lib shell32.lib comdlg32.lib user32.lib gdi32.lib shlwapi.lib
if errorlevel 1 exit /b 1

echo [FloatPic] Built: %BUILD%\FloatPic.exe
exit /b 0
