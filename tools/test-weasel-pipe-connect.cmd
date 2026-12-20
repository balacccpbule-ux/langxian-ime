@echo off
setlocal
cd /d "%~dp0.."
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /utf-8 /MT /O2 /DUNICODE /D_UNICODE /Ivendor\weasel\include /Ivendor\weasel\deps\boost_1_84_0 tests\weasel_pipe_connect_tests.cpp /Fe:build\weasel_pipe_connect_tests.exe /Fo:build\ /link /LIBPATH:vendor\weasel\deps\boost_1_84_0\stage\lib >build\weasel-pipe-connect-build.log 2>&1
if errorlevel 1 (type build\weasel-pipe-connect-build.log & exit /b 1)
build\weasel_pipe_connect_tests.exe
