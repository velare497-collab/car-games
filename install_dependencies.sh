#!/usr/bin/env bash
# Встановлює все потрібне для збірки гри (Debian/Ubuntu, Fedora, Arch).
set -euo pipefail
if command -v apt-get >/dev/null; then
  sudo apt-get update
  sudo apt-get install -y build-essential libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libsdl2-mixer-dev fonts-dejavu-core
elif command -v dnf >/dev/null; then
  sudo dnf install -y gcc-c++ make SDL2-devel SDL2_image-devel SDL2_ttf-devel SDL2_mixer-devel dejavu-sans-fonts
elif command -v pacman >/dev/null; then
  sudo pacman -S --needed base-devel sdl2 sdl2_image sdl2_ttf sdl2_mixer ttf-dejavu
else
  echo "Невідомий менеджер пакетів: встанови g++, make, SDL2, SDL2_image, SDL2_ttf, SDL2_mixer вручну." >&2
  exit 1
fi
echo "Готово. Тепер: make && ./car_game"
