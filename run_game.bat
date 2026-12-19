@echo off
setlocal EnableExtensions
cd /d "%~dp0"
set "EXE=%~dp0car_game.exe"

if not exist "%EXE%" (
    where g++ >nul 2>nul
    if errorlevel 1 (
        echo Не знайдено g++. Встанови MSYS2/MinGW-w64 з пакетами SDL2 або поклади готовий car_game.exe поруч зі скриптом.
        echo   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_ttf mingw-w64-ucrt-x86_64-SDL2_mixer mingw-w64-ucrt-x86_64-SDL2_image
        pause
        exit /b 1
    )
    echo Збираю car_game.exe...
    g++ -std=c++17 -O2 -Wall -Wextra "%~dp0car_game.cpp" -o "%EXE%" -lmingw32 -lSDL2main -lSDL2 -lSDL2_ttf -lSDL2_mixer -lSDL2_image -mwindows
    if errorlevel 1 (
        echo Збірка не вдалася. Перевір, що пакети SDL2 встановлені і запускай з консолі MSYS2 UCRT64.
        pause
        exit /b 1
    )
)
rem Поруч з car_game.exe мають лежати SDL2.dll, SDL2_image.dll, SDL2_ttf.dll, SDL2_mixer.dll (з каталогу bin MSYS2) і папка assets.
start "" "%EXE%"
exit /b 0
