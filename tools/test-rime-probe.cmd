@echo off
setlocal
cd /d "%~dp0.."
call "%~dp0find-vs.cmd"
if errorlevel 1 exit /b 1
call "%LX_VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /utf-8 /O2 /W3 tools\rime_probe.cpp /Ibuild\rime-probe\include /Fe:build\rime-probe\rime_probe.exe /Fo:build\rime-probe\ >build\rime-probe\compile.log 2>&1
if errorlevel 1 (type build\rime-probe\compile.log & exit /b 1)
if "%~1"=="" (build\rime-probe\rime_probe.exe "%cd%\build\rime-probe") else (build\rime-probe\rime_probe.exe %*)
