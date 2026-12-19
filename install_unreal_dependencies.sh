#!/usr/bin/env bash
# НЕОБОВ'ЯЗКОВО: потрібно лише для збірки Unreal Engine з вихідників. Для гри Car Games 3D не потрібен.
set -euo pipefail
sudo apt-get update
# vulkan-utils перейменовано на vulkan-tools у сучасних Debian/Ubuntu
VULKAN_PKG=vulkan-tools
apt-cache show vulkan-tools >/dev/null 2>&1 || VULKAN_PKG=vulkan-utils
sudo apt-get install -y build-essential clang lld cmake ninja-build python3 python3-pip git \
    libx11-dev libxcursor-dev libxrandr-dev libxinerama-dev libxi-dev libxss-dev libxcomposite-dev \
    libxdamage-dev libxtst-dev libasound2-dev libpulse-dev libudev-dev libgtk-3-dev libsdl2-dev \
    libvulkan-dev "$VULKAN_PKG" libssl-dev zlib1g-dev
echo "Системні залежності для Unreal Engine встановлено."
echo "Сам Unreal Engine треба отримати з приватного репозиторію EpicGames/UnrealEngine (потрібен зв'язаний акаунт Epic і GitHub),"
echo "потім запустити Setup.sh та GenerateProjectFiles.sh. Знадобиться ~100+ ГБ місця."
