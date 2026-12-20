@echo off
setlocal
cd /d "%~dp0.."
if not exist build\weasel-recovery mkdir build\weasel-recovery
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /utf-8 /MT /O2 /DUNICODE /D_UNICODE /Ivendor\weasel\include /Ivendor\weasel\deps\boost_1_84_0 tests\weasel_recovery_tests.cpp vendor\weasel\RimeWithWeasel\WeaselUtility.cpp /Fe:build\weasel-recovery\tests.exe /Fo:build\weasel-recovery\ /link /LIBPATH:vendor\weasel\deps\boost_1_84_0\stage\lib advapi32.lib user32.lib shell32.lib >build\weasel-recovery\build.log 2>&1
if errorlevel 1 (type build\weasel-recovery\build.log & exit /b 1)
build\weasel-recovery\tests.exe

