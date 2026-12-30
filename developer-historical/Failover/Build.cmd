@echo off
setlocal
cd /d "%~dp0"
call "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /W4 /utf-8 /O2 /MT /EHsc /std:c++17 /guard:cf /Fe:RouteService.exe RouteService.cpp /link /DYNAMICBASE /NXCOMPAT
if errorlevel 1 exit /b 2
cl /nologo /W4 /utf-8 /O2 /MT /EHsc /std:c++17 /guard:cf /Fe:CheckAdapter.exe CheckAdapter.cpp /link /DYNAMICBASE /NXCOMPAT
if errorlevel 1 exit /b 3
CheckAdapter.exe
if errorlevel 1 exit /b 4
RouteService.exe --inspect

