# Knights Fight · V3

Бот на C++23 с локальным симулятором и браузерной панелью для Windows. Основная стратегия находится в [bot.cpp](bot.cpp). В [include](include) находятся правила арены, поиск маршрутов и клиент. В [vendor/sdk](vendor/sdk) находятся исходники игрового SDK.

## Запуск панели на Windows

Нужны Docker Desktop с Linux-контейнерами и Python 3.12. Из папки knights-bot выполните в PowerShell

```powershell
docker build -f tools/Dockerfile -t knights-v3-panel -t knights-v3 .
.\panel\panel.cmd
```

Откройте [локальную панель](http://127.0.0.1:8501/). Чтобы проверить установку без участия в боях, запустите симуляцию или обновите список дуэлей. Панель рассчитана на одного бойца. Имя задано в panel/panel.py. Для существующего бойца выберите вход. Пароль хранится локально через Windows DPAPI. Регистрация нового бойца также запускает поиск тренировочной дуэли.

## Локальная проверка без Docker

Откройте эту папку в CLion или используйте CMake 3.28+ и компилятор C++23.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Тесты проверяют 496 решений на позициях из записей боёв и завершение локальной дуэли. [Команды для арены](tools/README.md).
