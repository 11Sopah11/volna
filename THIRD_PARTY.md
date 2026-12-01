# Сторонние компоненты

Эта страница перечисляет уведомления о зависимостях, а не лицензию на проект «Волна».

| Компонент Windows | Версия | Где взять код и условия |
|---|---|---|
| miniaudio | 0.11.23 | [Авторский репозиторий](https://github.com/mackron/miniaudio/tree/0.11.23) · [исходник и текст лицензии](windows/vendor/miniaudio.h) |
| stb_vorbis | `f0569113` | [Репозиторий stb](https://github.com/nothings/stb/tree/f0569113c93ad095470c54bf34a17b36646bbbb5) · [исходник](windows/vendor/stb_vorbis.c) |
| nlohmann/json | 3.12.0 | [Репозиторий](https://github.com/nlohmann/json/tree/v3.12.0) · MIT |
| TinyXML-2 | 11.0.0 | [Репозиторий](https://github.com/leethomason/tinyxml2/tree/11.0.0) · zlib |
| miniz | 3.0.2 | [Репозиторий](https://github.com/richgel999/miniz/tree/3.0.2) · MIT |
| Gruvbox | Палитра | [morhetz/gruvbox](https://github.com/morhetz/gruvbox) · MIT |
| GCC runtime / libstdc++ | GCC 14.2 | [Исходники GCC](https://gcc.gnu.org/releases.html) · [GPLv3](windows/licenses/GPL-3.0.txt) с [исключением для среды выполнения](windows/licenses/GCC-runtime-exception-3.1.txt) |
| MinGW-w64 runtime | 12.0 | [Исходники MinGW-w64](https://sourceforge.net/projects/mingw-w64/files/mingw-w64/) · [уведомления](windows/licenses/MinGW-w64.txt) |

[Полные уведомления об основных библиотеках](windows/ThirdPartyNotices.txt) также встроены в ресурс EXE. Исходники этих библиотек из `windows/vendor/` не менялись; контрольные суммы и исходные URL указаны в [`windows/vendor.sh`](windows/vendor.sh).

**Необязательная библиотека каталога Windows.** После отдельного нажатия «Скачать библиотеку» приложение может получить среду CPython и пакеты Python с официальных серверов публикации (python.org и PyPI). Они не входят в EXE или ZIP. Список точных версий, адресов и SHA‑256 находится в [`windows/artifacts.inl`](windows/artifacts.inl); лицензии распространяются с самими пакетами. Базовый встроенный каталог не требует Python.

**Android.** Для приложения используются системные Android SDK, Java API и стандартные ресурсы платформы; внешней Android-библиотеки в APK нет. Демозаписи и иллюстрации лежат в `android/assets/`, их исходный генератор — [`android/tools/demo.py`](android/tools/demo.py). FFmpeg, Pillow, NumPy и шрифты DejaVu нужны только для повторной генерации/тестов, а не для установки. JSON-java — зависимость хостового теста, не приложения.

Яндекс Музыка и LRCLIB — внешние сервисы. Их каталог и сторонние обложки не включены в пакет.
