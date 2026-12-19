#!/usr/bin/env bash
# Збирає car_game.exe зі ВШИТИМИ бібліотеками SDL2 (без .dll) для Windows 10/11.
# Запускати в терміналі MSYS2 UCRT64 (https://www.msys2.org), з каталогу проєкту:  ./build_windows.sh
set -euo pipefail
cd "$(dirname "$0")"

pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-pkg-config \
  mingw-w64-ucrt-x86_64-SDL2 mingw-w64-ucrt-x86_64-SDL2_image mingw-w64-ucrt-x86_64-SDL2_ttf mingw-w64-ucrt-x86_64-SDL2_mixer

PKGS="sdl2 SDL2_image SDL2_ttf SDL2_mixer"
g++ -std=c++17 -O2 -Wall -Wextra car_game.cpp -o car_game.exe \
  -static -static-libgcc -static-libstdc++ -mwindows \
  $(pkg-config --cflags --static $PKGS) $(pkg-config --libs --static $PKGS)

# Перевірка: у списку не має бути SDL2*.dll, libstdc++, libgcc, libwinpthread
echo "Залежності від DLL:"; objdump -p car_game.exe | grep "DLL Name" | sort -u

# Готова папка для роздачі: exe + assets
rm -rf dist && mkdir -p dist/CarGames3D
cp car_game.exe dist/CarGames3D/ && cp -r assets dist/CarGames3D/ && cp README.md dist/CarGames3D/
(cd dist && zip -qr CarGames3D-windows.zip CarGames3D) 2>/dev/null || true
echo "Готово: dist/CarGames3D/car_game.exe (запускається подвійним кліком)"
