# Smart Mixer

Система автоматизированного приготовления напитков с двумя контроллерами.
Arduino UNO R4 Minima управляет шаговым приводом через BIGTREETECH TMC2208 V3.0 и двумя
перистальтическими насосами 12 В через MOSFET-модули. Elecrow CrowPanel ESP32-S3
7″ Basic Rev3 выводит сенсорный интерфейс на LVGL.

Текущие выводы шагового драйвера: **EN — D5, STEP — D6, DIR — D7**.
Они заданы единым файлом `motion_controller/include/motion_pins.hpp` для
`uno_r4_minima`, `desktop_usb`, `uart_diagnostics` и `encoder_diagnostics`.
Пользователь подтвердил основные механизмы, HOME и перемещения на собранном стенде.
Полная версия интерфейса и калибровка EXEC3 ещё требуют аппаратной приёмки.
Третий насос планируется на D11; действующие прошивки обслуживают два насоса,
а команды остановки пока не охватывают D11.

Плату пользователь проектирует самостоятельно. Созданные помощником проекты
EasyEDA, схемы, таблицы и генераторы из `plate/hardware/pcb/` удалены по его запросу.
Актуальные электрические подключения находятся в [docs/CONNECTIONS.md](docs/CONNECTIONS.md).

Основная автономная пара — Arduino `panel_uart` и CrowPanel `crowpanel_ui`
(EXEC3). На панели перенесены общие экраны, рецепты, экранная клавиатура,
прокачка/промывка и сервис с калибровкой. Каталог хранится в LittleFS панели,
аппаратная калибровка — в EEPROM Arduino. Прошивки собраны, новый полный UI
проверен в моделировании, на стенд в рамках переноса не загружался.

[Первый запуск панели и тесты](display_controller/README.md),
[загрузка](docs/UPLOAD.md), [контракт EXEC3](docs/PROTOCOL.md).
Диагностическая пара без механизмов — `uart_diagnostics` / `crowpanel_rev3`;
экран отдельных исполнительных тестов — `crowpanel_control`.

## Структура

[ПК-версия](desktop_controller/README.md) остаётся симулятором и необязательным
инструментом USB-управления. Её экраны переиспользуются на ESP32.

```text
motion_controller/          PlatformIO-проект Arduino UNO R4 Minima
  platformio.ini           плата, сборка, DFU-загрузка и USB Serial
  src/main.cpp             управление механизмами и Serial-команды
  include/desktop_recipes.hpp  USB-исполнитель слоёных рецептов в desktop_usb
  src/uart_diagnostics.cpp отдельная прошивка проверки UART без homing
  src/encoder_diagnostics.cpp проверка энкодера и DIR без STEP
  include/motion_pins.hpp  общие GPIO EN=D5, STEP=D6, DIR=D7
  include/                 насосы, привод, энкодер, концевик и EEPROM
display_controller/         PlatformIO-проект CrowPanel ESP32-S3 Rev3
  platformio.ini           настройки ESP32-S3 и LVGL
  src/main.cpp             RGB-дисплей, GT911, полный UI или диагностика
  src/PanelApp.cpp         UART-адаптер общего UI, LittleFS и сценарии
  include/lv_conf.h        конфигурация LVGL
desktop_controller/         LVGL/SDL-приложение Linux, USB-управление Arduino
shared/SmartMixerUi/        общие экраны LVGL для ПК и CrowPanel, TouchKeyboard
shared/SmartMixerControl/   модель приготовления со следованием штока уровню
docs/                       подключения, загрузка, калибровка и архитектура
shared/SmartMixerProtocol/  общий C++11-протокол, транспорт и диагностические сессии
shared/SmartMixerExecution/ клиент/сервер EXEC3, операции и калибровка
shared/SmartMixerStorage/   каталог панели, CRC32 и восстановление двух снимков
tests/protocol/             тесты протокола на компьютере через CMake/CTest
smart_mixer.code-workspace  рабочая область VS Code/VSCodium для обеих прошивок
```

## Сборка и загрузка

Открыть `smart_mixer.code-workspace` и выбрать нужный проект в PlatformIO.
Из корня репозитория доступны те же операции через CLI:

```sh
# Arduino UNO R4 Minima
pio run -d motion_controller
pio run -d motion_controller -t upload
pio device monitor -d motion_controller

# Отдельная UART-диагностика Arduino без homing
pio run -d motion_controller -e uart_diagnostics
pio run -d motion_controller -e uart_diagnostics -t upload

# CrowPanel ESP32-S3
pio run -d display_controller
pio run -d display_controller -t upload
pio device monitor -d display_controller
```

Если `pio` отсутствует в PATH, использовать
`~/.platformio/penv/bin/platformio` вместо `pio`.

## Документация

- [Подключения](docs/CONNECTIONS.md).
- [Правила подключения и программирования UART CrowPanel](display_controller/UART_RULES.md).
- [Загрузка и настройка портов](docs/UPLOAD.md).
- [Калибровка насосов и высоты штока](docs/CALIBRATION.md).
- [План архитектуры двух контроллеров](docs/DISPLAY_ARCHITECTURE.md).
- [Спецификация протокола v1](docs/PROTOCOL.md).
- [Этапы реализации протокола](docs/PROTOCOL_IMPLEMENTATION.md).
- [Тесты протокола](docs/PROTOCOL_TESTS.md).
- [Прошивка дисплея](display_controller/README.md).
- [Правила работы с RGB-дисплеем и LVGL](display_controller/DISPLAY_LVGL_RULES.md).

OLED SSD1306 и его программный модуль удалены. U8g2 для сборки не требуется.
