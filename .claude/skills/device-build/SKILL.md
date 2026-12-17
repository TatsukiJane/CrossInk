---
name: device-build
description: Собрать прошивку для своей читалки Xteink X4 Pro, проверить её и выдать файл с понятным именем. Использовать, когда пользователь просит сборку или файл для установки на читалку, перед тем как отдать любой .bin, и когда нужно назвать или найти файл сборки.
---

# Сборка для читалки

Отдавать только файл, который прошёл все шаги. Шаг не прошёл: файл не отдавать, сказать, какой шаг и почему.

1. Тесты `boot_guard`, `ota_boot_switch` и тесты изменённого кода проходят. CMake автора качает GoogleTest
   из сети. Без сети файл теста собирается напрямую `g++` с маленькой заглушкой `gtest/gtest.h`.
2. Собрать из PowerShell, около 10 минут:

   ```powershell
   & "$HOME\.pio-cli\Scripts\pio.exe" run -e x4-pro
   ```

3. Файл `.pio/build/x4-pro/firmware-x4-pro.bin` меньше 6 553 600 байт.
4. Образ собран для ESP32-S3, контрольная сумма и хеш верны:

   ```powershell
   & "$HOME\.platformio\penv\Scripts\python.exe" -m esptool image-info .pio/build/x4-pro/firmware-x4-pro.bin
   ```

5. В файле есть метка модели, команда печатает `True`:

   ```powershell
   Select-String -Path .pio/build/x4-pro/firmware-x4-pro.bin -Pattern "CROSSPOINT-BOARD-V1:x4pro;" -Quiet
   ```

6. `verifyRollbackLater` взят из `BootGuard`, команда показывает `T`, а не `W`:

   ```powershell
   & "$HOME\.platformio\packages\toolchain-xtensa-esp-elf\bin\xtensa-esp32s3-elf-nm.exe" .pio/build/x4-pro/firmware.elf | Select-String verifyRollbackLater
   ```

7. Скопировать файл в `.pio/sd-card/` под именем по правилу ниже.
8. Поставить тег с тем же номером на коммит, из которого собран файл. В описании: что нового и SHA256 файла.
   Теги не пушить без просьбы.

   ```powershell
   git tag -a mine-03 -m "Build 03: <что нового>. File mine-03-<...>.bin, SHA256 <...>"
   ```

9. Сообщить пользователю путь, размер и SHA256 нового файла и имя прошлой сборки для отката.

## Имена файлов в `.pio/sd-card/`

- `official-<версия>.bin`: прошивка автора, запасной выход. Пример: `official-2.0.0.bin`.
- `mine-NN-<что нового>.bin`: своя сборка. Пример: `mine-02-zoom-1.5x-fast-pan.bin`.
  - `NN`: следующий номер по порядку. Последний занятый покажет `git tag --list "mine-*"`.
  - «Что нового»: два-четыре слова латиницей через дефис о том, чем сборка отличается от прошлой.
- Выданные файлы не переименовывать и не удалять: прошлая сборка нужна для отката.
- На читалке все сборки показывают одну версию автора. Какая стоит, видно только по имени файла, с которого
  ставили.
