@AGENTS.md

# Форк TatsukiJane/CrossInk

Правила автора лежат в `AGENTS.md` (подключён выше). Здесь только то, что касается форка.
Этот файл живёт только в ветке `mine`, в PR автору он не попадает.

Файл держим коротким: сюда идёт только то, что нужно в каждой сессии. Заметки об одной функции кладём
в `.claude/rules/` с `paths`, пошаговые процедуры — в `.claude/skills/`.

## Проект

CrossInk: прошивка для e-ink читалок (C++, PlatformIO, ESP32). Форк держим ради своей читалки
**Xteink X4 Pro** (ESP32-S3, 8 МБ PSRAM, тач, кнопка Home).

## Ветки

- `origin` = `uxjulia/CrossInk` (автор), `fork` = `TatsukiJane/CrossInk`.
- `mine`: рабочая сборка для своей читалки = `main` автора + все свои ветки. PR из неё не делаем.
- `feat/*`, `fix/*`: одна функция = одна ветка от свежего `origin/main`. После проверки `git merge --no-ff` в `mine`.
- `main`: зеркало автора, в неё не коммитим. Обновиться: `git fetch origin`, затем на `mine` — `git merge origin/main`.
- Автор PR не принимает (README, «Notice on Contributions»): предложения пишем в Discussions > Ideas со ссылкой
  на ветку в форке. Крупные функции он просит слать в CrossPoint (`crosspoint-reader/crosspoint-reader`).
- Автор работает в `development` и `release/*`, `main` у него только для релизов.
- Пушим только после проверки на устройстве.

## Отличия `mine` от автора

- Нет пункта «Проверить обновления» (`src/SettingsList.h`): обновление по воздуху заменило бы сборку версией автора.
- «Обновление системы с SD-карты» оставлено: так ставятся свои сборки.
- Свои функции: `BootGuard` (`feat/boot-guard`), зум картинок (`feat/image-zoom`), быстрый сдвиг
  (`feat/image-fast-pan`, в PR не идёт).

После слияния с автором проверить:

- Пункт «Проверить обновления» не вернулся. Других вызовов `NetworkBootTarget::OTA` нет.
- `BootGuard` на месте: шаг 6 скилла `device-build` показывает `T verifyRollbackLater`, а не `W`.
- `lib/hal/HalDisplayMotion.cpp` собирается: он зависит от закрытых полей драйверов SDK.

## Сборка (Windows)

```powershell
& "$HOME\.pio-cli\Scripts\pio.exe" run -e x4-pro
```

- Запускать из PowerShell: из Git Bash сборка ругается на MSys.
- Готовый файл: `.pio/build/x4-pro/firmware-x4-pro.bin`.
- Отдать сборку на читалку: скилл `device-build`. В нём проверки файла, правило имён и тег сборки.
- Форматирование: `~/.pio-cli/Scripts/clang-format.exe` (нужна версия 21).
- PlatformIO стоит в `~/.pio-cli`. Не ставить его в `~/.platformio/penv`: эту папку пересоздаёт сам pioarduino.
- В репозитории и `freeink-sdk` нужен `git config core.autocrlf false`, файлы с LF.
  С CRLF падает `SdFat patch does not apply`.
- Тесты `test/` автор держит для macOS/Linux. На Windows часть не собирается (`expat`, `aligned_alloc`)
  или падает и на чистом коде автора. Симулятор на Windows не работает.
- `CLAUDE.md` у автора — симлинк на `AGENTS.md`, здесь обычный файл. При конфликте оставлять наш.

## Безопасность: как не получить кирпич

Инструкция для владельца читалки: [RECOVERY.md](RECOVERY.md). Правила для того, кто меняет код:

- На читалку идёт только файл приложения `firmware-x4-pro.bin` и только с SD-карты: так пишутся свободный слот
  и `otadata`. `-t upload` не использовать: он перезаписывает загрузчик и таблицу разделов.
- Не менять `partitions.csv`, `sdkconfig` загрузчика, режим и размер flash. Не шить `bootloader.bin`,
  `partitions.bin`, `firmware.factory.bin`, не делать `erase-flash`.
- Не убирать проверки в `FirmwareFlasher` и `FirmwareBoardTag`: они не пускают повреждённый файл и чужую модель.
- Не прожигать eFuse и не включать Secure Boot и шифрование flash: это необратимо.
- `BootGuard` держит новую прошивку на испытании: 20 секунд работы главного цикла плюс нажатие или касание.
  До этого перезапуск возвращает прошлый слот.
  - `verifyRollbackLater()` обязан возвращать `true`. Иначе Arduino подтверждает прошивку ещё до `setup()`.
  - `boot_guard::begin()` стоит в начале `setup()`, до экрана и SD. Ничего рискованного перед ним не ставить.
  - Намеренный перезапуск или сон в новом коде: сначала `confirmBeforeRestart()`.
  - Глобальные конструкторы выполняются до `BootGuard`. Не выделять в них память и не обращаться к железу.
- Сбой до `setup()` `BootGuard` не ловит. Умеет ли откат загрузчик читалки, неизвестно, а Power + Down живёт
  внутри прошивки. Такой сбой может лечиться только по USB.
