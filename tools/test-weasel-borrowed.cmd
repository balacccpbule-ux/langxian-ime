@echo off
setlocal
cd /d "%~dp0.."
if not exist build mkdir build
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /utf-8 /O2 tests\weasel_borrowed_api_tests.cpp src\engine\PinyinEngine.cpp src\engine\RimeEngine.cpp /Fe:build\weasel_borrowed_tests.exe /Fo:build\ /link normaliz.lib >build\weasel-borrowed-build.log 2>&1
if errorlevel 1 (type build\weasel-borrowed-build.log & exit /b 1)
build\weasel_borrowed_tests.exe
