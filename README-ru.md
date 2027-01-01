# UniXNU · Xiaomi Mi 9

[English](README-en.md) · [Русский](README-ru.md) · [简体中文](README-zh.md)

**XNU 10063.141.1 запускает `launchd` на Snapdragon 855.** Экспериментальный порт для Xiaomi Mi 9 (`cepheus`, SM8150) проверен на модели с 6 ГБ ОЗУ. Сейчас загружается RAM-диск обновления iPadOS 17.7.11. Запуск SpringBoard и рабочего стола пока не подтверждён.

## Что удалось проверить на телефоне

| Компонент | Результат |
| --- | --- |
| Загрузка | Образ Android → BootShim → Mu-Silicium UEFI → DarwinBoot → ARM64 XNU. Консоль использует кадровый буфер, переданный прошивкой. |
| PID 1 | На экране появились `LAUNCHD MAIN CONFIRMED`, `/usr/local/bin/restored_update` и `SPAWN errno 0`. Запрос на запуск службы прошёл успешно. Сколько она проработала, пока неизвестно. |
| Накопитель | XNU прочитал регистры UFSHCI. Через TWRP проверено совпадение записей основной и резервной GPT. Чтение с диска через NativeUfs проходит испытания. |
| Сенсор | TWRP зарегистрировал два одновременных касания ST FTS. В XNU проверка остановилась на `OFF MASK 2` для S_AHB до обмена по I²C. |

## Выбор режима

Начните с [временной консоли](docs/console-boot.md). Используйте уже разблокированный `cepheus`, проверьте образы и подготовьте способ возврата в recovery. При запуске XNU соединение ADB пропадает. Если телефон остановился, сфотографируйте экран.

| Цель | Параметры [сборки ядра](.github/workflows/console.yml) | Ожидаемый результат |
| --- | --- | --- |
| Первый запуск | Все переключатели отключены | Консоль с пустым RAM-диском. Ошибка запуска init ожидаема. |
| Проверка GPT | Только `gpt=true` | Проверка ёмкости и чтение блоков 1 и 2 на LUN 0. Тест останавливается на экране результата. |
| PID 1 | Только `apfs=true` | [Загрузка RAM-диска обновления](docs/apfs-boot.md). |
| Сенсор | `apfs=true`, `touch=true` | Проверка тактирования и 30 секунд на касания, если контроллер ответит. |

**Процедура APFS перезаписывает userdata с данными Android и файлами внутреннего накопителя.** Сначала сделайте резервную копию. Временная консоль и тест GPT используют отдельный образ в ОЗУ. Не прошивайте его в разделы телефона.

### Проверка GPT из ОЗУ

Подготовьте [временную UEFI](.github/workflows/temporary-uefi.yml) и ядро с режимом GPT. Каталоги и зависимости описаны в [инструкции для консоли](docs/console-boot.md). Выберите свободное имя выходного файла.

```sh
(cd console && shasum -a 256 -c SHA256SUMS)
python3 scripts/pack-console.py --gpt firmware/Mu-cepheus-unixnu.img \
  console/kernel.macho console/kernel.macho.adt cepheus-gpt.img
fastboot getvar product
fastboot getvar unlocked
```

Убедитесь, что подключён только один разблокированный `cepheus`, затем выполните `fastboot boot cepheus-gpt.img`. На экране должна появиться строка `CEPHEUS GPT READ ONLY`. [Драйвер](drivers/cepheus/ufs_gpt.inc) настраивает очередь контроллера в ОЗУ и отправляет только READ CAPACITY(10) и READ(10). Он рассчитан на блоки по 4096 байт и 32 записи. Строка `GPT OK BOTH CRC PASS` подтверждает проверку CRC заголовка и массива записей основной GPT. Обычная загрузка launchd не подтверждает прохождение теста.

## Разработка

[Плата](board.toml) · [Конфигурация ядра](configs/cepheus_defconfig) · [Экран и ADT](scripts/make-cepheus-adt.py) · [Сбор диагностики](docs/device-capture-checklist.md)

Основа проекта — [UniXNU](https://github.com/Lux12138/UniXNU) и [unixnu-nabu](https://github.com/Lux12138/unixnu-nabu). [Сборка XNU 8796](.github/workflows/build-kernel-8796.yml) и [ранние заметки о плате](https://github.com/proshivka/UniXNU-cepheus/blob/b2e74f4/README.md) относятся к отдельному направлению разработки. Перед использованием прежних значений проверьте разметку своего устройства.
