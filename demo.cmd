@echo off
rem Транслятор V07. Демонстрація роботи на трьох тестових програмах.
rem Автор: Волос Антон Володимирович, КІ-304. Дата створення: 25.12.2026.
chcp 65001 >nul
cd /d "%~dp0"
set "TR=bin\x64\Release\V07Translator.exe"
if not exist "%TR%" (
    echo Спочатку зберіть рішення V07Translator.sln у конфігурації Release x64.
    exit /b 1
)
call :one linear "12 3" || exit /b 1
call :one branching "9 2 3" || exit /b 1
call :one cyclic "2 5" || exit /b 1
echo.
echo Усі три програми оброблено без помилок.
exit /b 0

rem Параметри: назва програми та вхідні дані.
:one
echo.
echo ===== %~1.v07, вхідні дані: %~2 =====
"%TR%" --short --input "samples\%~1.v07" || exit /b 1
echo --- результат виконання ---
echo %~2| "samples\%~1_V07\program.exe" || exit /b 1
exit /b 0
