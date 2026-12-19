#!/usr/bin/env bash
# Запуск гри подвійним кліком або з терміналу: збирає її, якщо ще не зібрано.
cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" || exit 1
if [ ! -x ./car_game ]; then
  echo "Бінарний файл не знайдено. Збираю гру..."
  make || { echo "Не вдалося зібрати гру. Встанови залежності: ./install_dependencies.sh"; exit 1; }
fi
exec ./car_game "$@"
