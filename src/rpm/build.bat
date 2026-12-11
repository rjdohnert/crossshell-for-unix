@echo off
setlocal EnableExtensions
set TOOL_NAME=rpm
set NO_INSTALL=0
set CLEAN=0
:parse
if "%~1"=="" goto configure
if /i "%~1"=="clean" goto set_clean
if /i "%~1"=="--clean" goto set_clean
if /i "%~1"=="-Clean" goto set_clean
if /i "%~1"=="--no-install" goto set_no_install
if /i "%~1"=="-NoInstall" goto set_no_install
echo Unknown option: %1
exit /b 1
:set_clean
set CLEAN=1
shift /1
goto parse
:set_no_install
set NO_INSTALL=1
shift /1
goto parse
:configure
pushd "%~dp0" || exit /b 1
for /f "tokens=1,* delims==" %%A in (build_config.txt) do set "%%A=%%B"
set SOURCE_FILES=
for /f "usebackq delims=" %%S in ("build_sources.txt") do set "SOURCE_FILES=!SOURCE_FILES! %%S"
set GNU_DEFINES=
set MSVC_DEFINES=
for %%D in (%DEFINES%) do (
    set "GNU_DEFINES=!GNU_DEFINES! -D%%D"
    set "MSVC_DEFINES=!MSVC_DEFINES! /D%%D"
)
set GNU_LIBS=
set MSVC_LIBS=
for %%L in (%LIBRARIES%) do (
    set "GNU_LIBS=!GNU_LIBS! -l%%L"
    set "MSVC_LIBS=!MSVC_LIBS! %%L.lib"
)
if "%CLEAN%"=="1" goto clean
where clang++ >nul 2>nul
if not errorlevel 1 goto clang
where cl.exe >nul 2>nul
if not errorlevel 1 goto msvc
where g++ >nul 2>nul
if not errorlevel 1 goto gcc
echo No suitable C++ compiler found (clang++, cl.exe, or g++ required).
set RESULT=1
goto done
:clang
clang++ -std=c++%CPP_STANDARD% -%OPTIMIZATION% %GNU_DEFINES% -o "%TOOL_NAME%.exe" %SOURCE_FILES% %GNU_LIBS%
goto compiled
:msvc
cl.exe /nologo /std:c++%CPP_STANDARD% /%OPTIMIZATION% /EHsc %MSVC_DEFINES% "/Fe:%TOOL_NAME%.exe" %SOURCE_FILES% %MSVC_LIBS%
goto compiled
:gcc
g++ -std=c++%CPP_STANDARD% -%OPTIMIZATION% %GNU_DEFINES% -o "%TOOL_NAME%.exe" %SOURCE_FILES% %GNU_LIBS%
:compiled
set RESULT=%errorlevel%
if not "%RESULT%"=="0" goto done
if "%NO_INSTALL%"=="1" goto done
if not exist "..\..\bin" mkdir "..\..\bin"
copy /y "%TOOL_NAME%.exe" "..\..\bin\%TOOL_NAME%.exe" >nul
set RESULT=%errorlevel%
goto done
:clean
del /q *.obj *.o "%TOOL_NAME%.exe" *.pdb *.ilk 2>nul
set RESULT=0
:done
popd
exit /b %RESULT%
