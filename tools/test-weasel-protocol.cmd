@echo off
setlocal
cd /d "%~dp0.."
if not exist "build\weasel-protocol" mkdir "build\weasel-protocol"
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /utf-8 /O2 tests\weasel_protocol_tests.cpp /Fe:build\weasel-protocol\tests.exe /Fo:build\weasel-protocol\tests.obj >build\weasel-protocol\build.log 2>&1
if errorlevel 1 (type build\weasel-protocol\build.log & exit /b 1)
build\weasel-protocol\tests.exe
