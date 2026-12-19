# Car Games 3D

Псевдо-3D аркадна гонка на C++ (SDL2). Ти керуєш фургоном GMC (справжня 3D-модель з `.blend`, відрендерена в спрайти), збираєш монети й об'їжджаєш бочки. Є 3 життя, рівні складності, звук, збереження рекорду і вибір кольору фургона.

## Керування
| Клавіша | Дія |
|---|---|
| A / D, ← / → | кермо |
| ENTER / SPACE | почати гру |
| ← → або C (в меню) | колір фургона |
| P | пауза |
| R | почати заново (пауза / кінець гри) |
| M | вимкнути звук |
| F11 | повний екран |
| ESC | меню / вихід |

Кожні 10 монет - новий рівень (швидше), кожні 25 монет - додаткове життя.

## Linux
```bash
./install_dependencies.sh   # g++, make, SDL2, SDL2_image, SDL2_ttf, SDL2_mixer
make
./car_game                  # або ./run_game.sh / run_game.desktop
```
Гру треба запускати так, щоб поруч лежала папка `assets/` (скрипт `run_game.sh` це робить сам).

## Windows
Встанови MSYS2 і пакети з `run_game.bat` (там є готова команда), потім двічі клацни `run_game.bat`.
Поруч з `car_game.exe` мають лежати `SDL2.dll`, `SDL2_image.dll`, `SDL2_ttf.dll`, `SDL2_mixer.dll` та папка `assets`.

## Windows 10/11: один exe без DLL
У терміналі MSYS2 UCRT64 з каталогу проєкту: `./build_windows.sh`. Скрипт збирає `car_game.exe` зі статично вшитими SDL2, SDL2_image, SDL2_ttf, SDL2_mixer і кладе його разом з `assets/` у `dist/CarGames3D/`. Цю папку (або `CarGames3D-windows.zip`) можна копіювати на будь-який Windows 10/11, DLL не потрібні.
Без MSYS2: завантаж проєкт на GitHub, і `.github/workflows/windows.yml` збере exe сам (вкладка Actions → Artifacts).

## Тестові параметри
`./car_game --autoplay` (грає сама), `--autoplay=dumb`, `--frames N --shot файл.bmp` (знімок), `--start`, `--seed N`, `--lives N`, `--paint N`.

## Ресурси (`assets/`)
Усе згенеровано з оригінальних файлів скриптами в `tools/`:
- `car_*.png` - фургон ззаду, 5 кутів повороту × 4 кольори. Рендер із `.blend` (`tools/render_van.py` розбирає файл Blender 2.91 сам, Blender не потрібен) з текстурами `gmc_exterior_dif`, `motorhome_diffuse_mihouse`, `gmc_exterior_spc_clr`; зелений - перефарбування помаранчевого.
- `car_glow.png` - світіння задніх ліхтарів з emissive-текстури.
- `shadow.png` - тінь із `internal_ground_ao_texture`.
- `obstacle0-3.png` - бочки з наклейками з листа декалів (VP Racing, Texaco, Champion).
- `title.png`, `icon.png` - з картинки «Open World».
- `coin.png`, `sky.png`, `tree.png`, звуки `sounds/*.wav`, шрифт DejaVu - згенеровані (`tools/make_assets.py`).

Щоб перебудувати ресурси: `CAR_SRC=<папка з оригінальними текстурами> python3 tools/make_assets.py <папка> <модель.blend> assets` (потрібні Python, Pillow, numpy, scipy).

> Увага: у текстурах є логотипи реальних брендів (Texaco, Champion, EMPI, Mejier тощо) та підписи авторів моделі (lionsharp studios). Для публічного розповсюдження перевір ліцензії.

## Інше
- `coin_collector_game.py` - старий Python-прототип (pygame), виправлений; основна гра - C++.
- `install_unreal_dependencies.sh` - необов'язковий, лише для збірки Unreal Engine; для цієї гри не потрібен.
