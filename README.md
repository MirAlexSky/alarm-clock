# Alarm Clock

Таймеры, секундомеры и будильники для Linux. Приложение работает в фоне, показывает уведомления и доступно из области уведомлений через AppIndicator.

- Запускайте несколько таймеров одновременно, ставьте их на паузу и продолжайте отсчёт.
- Настраивайте будильники на определённое время и повторяйте их по дням недели.
- Выбирайте звук срабатывания и отдельный звук подтверждения завершённого таймера.
- Получайте состояние активных отсчётов через локальный D-Bus API.

## Сборка и установка

На Debian и Ubuntu выполните эту команду, чтобы установить зависимости сборки и воспроизведения звука.

```sh
sudo apt install build-essential cmake pkg-config gettext libglib2.0-dev \
  libgtk-3-dev libgstreamer1.0-dev libnotify-dev libayatana-appindicator3-dev \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gnome-icon-theme perl gzip
```

Эти команды собирают приложение из форка, запускают тесты и устанавливают приложение.

```sh
git clone https://github.com/MirAlexSky/alarm-clock.git
cd alarm-clock
mkdir -p build
cd build
cmake .. -DCMAKE_BUILD_TYPE=Release -DENABLE_GCONF_MIGRATION=OFF
cmake --build .
ctest --output-on-failure
sudo cmake --build . --target install
```

Для переноса будильников из версий, выпущенных до 0.4.0, установите средства разработки GConf и `gconftool-2`, затем сконфигурируйте сборку с `-DENABLE_GCONF_MIGRATION=ON`.

### Обновление пользовательской установки

Если приложение уже установлено в `~/.local/opt/alarm-clock-applet`, выполните эту команду из корня репозитория в своём графическом сеансе.

```sh
python3 scripts/update-user-installation.py
```

Скрипт собирает приложение, запускает тесты, сохраняет предыдущую сборку и обновляет расширение GNOME. Если Alarm Clock запущен из этого каталога, скрипт штатно завершает его и запускает новую версию в фоне. Состояние включения установленного расширения сохраняется.

## Запуск

Alarm Clock можно открыть из меню приложений или запустить из терминала.

| Команда | Действие |
| --- | --- |
| `alarm-clock-applet` | Открыть главное окно |
| `alarm-clock-applet --hidden` | Запустить в фоне |
| `alarm-clock-applet --stop-all` | Остановить сработавшие сигналы |
| `alarm-clock-applet --snooze-all` | Отложить сработавшие будильники |

Кнопка «О программе» рядом с настройками показывает версию, лицензию и авторов приложения и ведёт к исходному коду этого форка.

### Таймеры в панели GNOME Shell 42

Дополнительное расширение показывает запущенные таймеры в меню Ubuntu AppIndicators. Выбор таймера открывает его карточку. После окончания отсчёта индикатор показывает прошедшее время, например `+00:05`.

Включите Ubuntu AppIndicators и расширение «Alarm Clock — таймеры в трее» в приложении GNOME «Расширения». Если расширение Alarm Clock ещё не установлено, выполните эти команды из корня репозитория.

```sh
gnome-extensions pack data/gnome-shell/alarm-clock-tray@alarm-clock-applet.github.io
gnome-extensions install alarm-clock-tray@alarm-clock-applet.github.io.shell-extension.zip
```

После установки или обновления расширения выйдите из GNOME и войдите снова. Расширение также можно включить из терминала.

```sh
gnome-extensions enable alarm-clock-tray@alarm-clock-applet.github.io
```

## Локальный API статуса (D-Bus)

Выполните эту команду в том же пользовательском сеансе, в котором запущено приложение.

```sh
gdbus call --session \
  --dest io.github.alarm-clock-applet \
  --object-path /io/github/alarm_clock_applet \
  --method io.github.alarm_clock_applet.TimerStatus.GetActiveTimers
```

Метод возвращает массив словарей D-Bus (`aa{sv}`) для идущих таймеров и включённых будильников с будущим срабатыванием. При отсутствии таких отсчётов массив пуст. Для поиска ближайшего срабатывания используйте минимальное значение `remaining_seconds`.

| Поле | Тип D-Bus | Значение |
| --- | --- | --- |
| `id` | `i` | Идентификатор запуска таймера или записи будильника |
| `name` | `s` | Название в интерфейсе |
| `type` | `s` | `timer` для таймера, `clock` для будильника |
| `elapsed_seconds` | `x` | Сколько секунд прошло с начала отсчёта |
| `remaining_seconds` | `x` | Сколько секунд осталось до срабатывания |
| `total_seconds` | `x` | Полная длительность отсчёта в секундах |
| `started_at` | `x` | Начало отсчёта, Unix timestamp в секундах |

Название и длительность таймера берутся из снимка запуска. Продолжение после паузы сохраняет идентификатор и время начала. `elapsed_seconds` учитывает только время хода. Для ранее сохранённого будильника с неизвестным временем начала поля `started_at`, `elapsed_seconds` и `total_seconds` появятся после следующего запуска или пересчёта.

## Лицензия

Форк основан на [Alarm Clock Applet](https://github.com/alarm-clock-applet/alarm-clock). Список авторов находится в [AUTHORS](AUTHORS). Лицензия проекта — [GPL-2.0-or-later](COPYING).
