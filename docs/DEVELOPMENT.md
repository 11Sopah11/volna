# Устройство проекта и тестирование

[В начало](../README.md) · [Сборка Windows](../windows/BUILD.md) · [Сборка Android](../android/BUILD.md)

## Где что находится

| Область | Windows (C++20, Win32) | Android (Java, SDK) |
|---|---|---|
| Интерфейс | `main.cpp`, `draw.inl`, `catalog_draw.inl`, `extras_draw.inl` — Direct2D / DirectWrite | `PlayerActivity.java`, `Panels.java`, `Design.java` |
| Звук и спектр | `audio.cpp`, `transport_mix.h`, `loudness.h`, `wasapi_playout.h`, `visual.cpp` | `PlaybackService.java`, `AudioInspect.java`, `SpectrumClock.java`, `VisualFrames.java` |
| Каталог и скачивание | `music.cpp`, `net.cpp`, `catalog_model.h`, `catalog_ui.inl`, `python_library.cpp` | `Catalog.java` |
| Медиатека, настройки, тексты | `metadata.cpp`, `listening.cpp`, `settings.cpp`, `lyrics_*` | `Volna.java`, `Lyrics.java`, системный выбор папок и файлов |
| Примеры и группы тестов | `windows/tests/` и локальный HTTP‑стенд с искусственными MP3 | `android/tests/`, `android/assets/`, генератор `tools/demo.py` |

### Поиск вариантов Windows

Первичный поиск собирает до 20 записей. Если находится подходящая запись по названию, проверяются до двух связанных релизов и выполняются короткие запросы на недостающие версии. Бюджет — до 8 дополнительных запросов и до 12 добавленных треков; 7 секунд на запуск дополнительных запросов с короткими таймаутами между фазами. Это не полный обход каталога. Совместимость проверяется по нормализованному названию и полному составу исполнителей (с учётом ID). Ключ скачивания привязан к выбранной записи, не к имени группы. Первичная выдача доступна, даже когда уточняющий запрос отклонён.

### Тайминг Android

Анализ читает центрированное 16‑мс окно звука; `SpectrumClock` сопоставляет позицию MediaPlayer с моментом вывода кадра, `VisualFrames` выдаёт спектр под эту позицию. Временной сдвиг интерфейса не участвует в перемотке и аудиовыводе. Цвет из обложки обновляется у активного корневого интерфейса, а не только у графика. Измеряемая ОС позиция может не учитывать буферизацию Bluetooth-устройства; проверяйте выходы отдельно.

## Быстрые тесты без сети

**Windows, на Linux с `g++`, Python 3.8+**, из корня репозитория:

```bash
mkdir -p build/windows-tests
for t in catalog_test kick_test transport_test; do
  g++ -std=c++20 -O2 -Wall -Wextra -Werror -Iwindows \
    "windows/tests/$t.cpp" -o "build/windows-tests/$t"
  "build/windows-tests/$t" || exit 1
done
python3 windows/tests/resolver_test.py
```

Проверяют модель каталога, точный ID и отбрасывание превью, фазу басовых импульсов и переходы/выравнивание. `wasapi_playout_test.cpp` — отдельный пробник вывода с синтетическими локальными файлами; не нужен для сборки EXE.

**Android, после `bash android/build.sh`** с каталогом сборки по умолчанию. Только для Java-тестов нужен JSON-java вместо заглушки `org.json` из SDK; зависимость скачивается один раз:

```bash
mkdir -p build/android-tests
curl -fL https://repo.maven.apache.org/maven2/org/json/json/20250107/json-20250107.jar \
  -o build/android-tests/json.jar
printf '%s  %s\n' 85d4c1ab192d3117fd02c7fff1ec0fe63ade45cf56def7fe950ef060cf06e99f build/android-tests/json.jar \
  | sha256sum -c - || exit 1
CP="$PWD/android/build/classes:$PWD/build/android-tests/json.jar:$ANDROID_SDK_ROOT/platforms/android-35/android.jar"
javac -encoding UTF-8 -cp "$CP" -d build/android-tests \
  android/tests/ModelTest.java android/tests/VisualTimingTest.java
java -cp "build/android-tests:$CP" ru.volna.player.ModelTest
java -cp "build/android-tests:$CP" ru.volna.player.VisualTimingTest
```

Если JDK задана только через `JAVA_HOME`, добавьте `export PATH="$JAVA_HOME/bin:$PATH"` перед запуском тестов. При `VOLNA_BUILD_DIR` замените путь к папке `classes` на свой. Модель проверяет варианты, MP3, LRC и PCM; тест тайминга — поведение при паузе, перемотке, повторе и на симулированных 60/90/120 Гц.

## Интеграционные проверки

### Windows: стенд вместо живого каталога

Для `catalog_gui.py` нужны Wine x64, X11 с экраном **1440×960** (например, Xvfb), `libX11`, `libXtst`, `xwininfo`, ImageMagick (`import`), PulseAudio (`pactl` и пустой sink `volna`), FFmpeg/ffprobe с `libmp3lame`, DejaVu Sans и Python с Pillow. Используйте **новый** профиль Wine; сценарий перезаписывает его настройки, удаляет тестовые файлы и слушает только локальный порт 8913. В рабочем каталоге без личных данных выполните:

```bash
export VOLNA_STAGE="$PWD/build/windows-qa"
bash windows/build.sh "$VOLNA_STAGE" release
bash windows/build.sh "$VOLNA_STAGE" fixture
mkdir -p "$VOLNA_STAGE/qa"
SRC="$PWD/windows"
(
  cd "$VOLNA_STAGE"
  x86_64-w64-mingw32-g++-posix -O2 -static -municode "$SRC/tests/catalog_window.cpp" -o qa/window.exe
  x86_64-w64-mingw32-g++-posix -O2 -std=c++20 -static -DUNICODE -D_UNICODE -DNOMINMAX \
    -DWIN32_LEAN_AND_MEAN -I"$SRC" -Ivendor "$SRC/tests/discovery_api.cpp" \
    fixture/{music,net,base,metadata,lyrics_parse,python_library}.o \
    tinyxml2.o miniz.o miniz_zip.o miniz_tinfl.o \
    -lwinhttp -lbcrypt -lshell32 -lole32 -lshlwapi -lmfuuid -luuid -o qa/discovery.exe
)
```

На выделенном тестовом дисплее запустите Wine с `WINEPREFIX="$VOLNA_STAGE/qa/prefix"`. Перед тестом дайте профилю инициализироваться (`wineboot -u`, затем `wine cmd /c echo READY`). Задайте `VOLNA_QA_DISPLAY` (`:99` по умолчанию), если тестовый экран на другом дисплее. Скрипт использует `VOLNA_WINE` (по умолчанию `/usr/lib/wine/wine64`) и ждёт PulseAudio на сокете `$VOLNA_STAGE/qa/pulse.sock`; запустите отдельный PulseAudio с `module-native-protocol-unix socket=<этот путь>` и `module-null-sink sink_name=volna`. Затем:

```bash
python3 windows/tests/catalog_gui.py --release
```

`qa/` после запуска содержит только проверочные снимки/логи и тестовый профиль; его не коммитьте. `--release` открывает настоящий EXE без сетевых запросов и проверяет пустое OAuth-поле. Для своего Windows-ПК сделайте дополнительно ручной прогон: локальная папка, 2–3 трека, выбор версии при доступном каталоге, перезапуск; для отчёта не используйте OAuth и личную музыку.

### Android: телефон или отдельный эмулятор

Вручную проверьте локальное демо в режиме полёта, паузу/перемотку, смену цветной обложки, уведомление и фон, PiP, динамик и Bluetooth. Чтобы проверить волны, слушайте удары на одном источнике при сдвиге `0 мс`, `+30 мс` и `−30 мс`, затем подберите значение. Статичная картинка не подтверждает синхронизацию.

Опциональный `device_test.py` **сбрасывает данные «Волны», меняет параметры эмулятора и очищает logcat**; только для одноразового эмулятора с подготовленным APK. Сначала `adb devices`, укажите фактический серийный номер и проверьте, что эмулятор загрузился и разблокирован. Например:

```bash
export ANDROID_SERIAL=emulator-5554        # замените, если у тестового эмулятора другой номер
adb -s "$ANDROID_SERIAL" install -r Volna-Android-2.2.2.apk
VOLNA_ALLOW_TEST_DATA_RESET=1 python3 android/tests/device_test.py
```

`VisualInstrumentation.java` — дополнительный экранный пробник, не включённый в релизный APK; его запускают только в отдельной инструментальной сборке с тем же тестовым подписантом.

## Проверки релиза

| Проверка | Результат и границы |
|---|---|
| Windows x64 / модель / звук | Публичный GUI‑EXE 2.3.1.0; C++‑модель, stub‑тест резолвера, расчёт импульсов и переходов прошли. |
| Windows: `EXTINC7` | На локальном стенде первый ответ — только оригинал; один запрос даёт раскрываемую карточку `EXTINC7` / `Zurvyy, pomoc`. В ней пять синтетических записей (Original 1:33, Slowed 1:44, Super Slowed 1:57, Ultra Slowed 2:12, Sped Up 1:23). Slowed и Super Slowed сохранены по разным ID без подмены длительности и качества. Отдельно пройдены клавиатурная навигация, фильтр превью, отказ 429 на уточнении и пустое поле в публичной сборке. Это прогон в Wine, не нативный Windows. Живой Яндекс API в среде проверки вернул HTTP 451 без авторизованного поиска; наличие этих версий на аккаунте не проверялось. |
| Android APK | Пакет и API проверены, подпись v2/v3 и выравнивание APK валидны; сертификат совпадает с 2.2.1. Из исходников сделана независимая локальная сборка с другой подписью, совпали байты DEX, манифеста и ресурсов. Установка распространяемого APK на Android 13 / API 33 подтверждена; рендер и звук на реальном устройстве не проверены. |
| Android спектр / модель | `MODEL_PASS` и `VISUAL_TIMING_PASS`: максимум 7,00 мс в моделируемом PCM и симуляции отрисовки 60/90/120 Гц. Это число не является замером задержки устройства или Bluetooth. |
| Публикация | Перед загрузкой сравните SHA‑256 из `release-assets/SHA256SUMS.txt`, убедитесь, что EXE не из папки `fixture/`, а в дерево Git не попали данные пользователя и ключ подписи. |
