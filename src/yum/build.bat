@echo off
setlocal EnableExtensions EnableDelayedExpansion
set NO_INSTALL=0
set CLEAN=0
:parse
if "%~1"=="" goto configure
if /i "%~1"=="clean" goto set_clean
if /i "%~1"=="--clean" goto set_clean
if /i "%~1"=="--no-install" goto set_no_install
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
if "%CLEAN%"=="1" goto clean
if not exist "build_sources.txt" (
    echo Missing source manifest: build_sources.txt
    set RESULT=1
    goto done
)
set SOURCE_FILES=
for /f "usebackq tokens=* delims=" %%F in ("build_sources.txt") do (
    if not exist "%%F" (
        echo Missing source module: %%F
        set RESULT=1
        goto done
    )
    set SOURCE_FILES=!SOURCE_FILES! %%F
)
for %%F in (*.c) do (
    findstr /x /c:"%%~nxF" build_sources.txt >nul
    if errorlevel 1 (
        echo Source module is not listed in build_sources.txt: %%~nxF
        set RESULT=1
        goto done
    )
)
where clang >nul 2>nul
if not errorlevel 1 goto clang
where cl.exe >nul 2>nul
if not errorlevel 1 goto msvc
echo A Windows C compiler is required: clang or cl.exe.
set RESULT=1
goto done
:clang
clang -std=c17 -O2 -Wall -Wextra %SOURCE_FILES% -o yum.exe
goto compiled
:msvc
cl.exe /nologo /std:c17 /TC /O2 /W4 /Fe:yum.exe %SOURCE_FILES%
:compiled
set RESULT=%errorlevel%
if not "%RESULT%"=="0" goto done
if "%NO_INSTALL%"=="1" goto done
if not exist "..\..\bin" mkdir "..\..\bin"
copy /y yum.exe "..\..\bin\yum.exe" >nul
set RESULT=%errorlevel%
goto done
:clean
del /q *.obj *.o yum.exe *.pdb *.ilk 2>nul
set RESULT=0
:done
if not defined RESULT set RESULT=1
popd
exit /b %RESULT%