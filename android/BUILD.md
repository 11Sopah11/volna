# Сборка Android · 2.2.2

[Документация проекта](../README.md) · [Руководство пользователя](../docs/USER-GUIDE.md) · [Тесты](../docs/DEVELOPMENT.md)

**Пакет:** `ru.volna.player` · **Версия:** `2.2.2` (`versionCode 222`) · **Минимум:** Android 8.0 (API 26) · **Целевая SDK:** 35.

## Подготовка

Нужен Linux x86‑64 или WSL 2 с Linux-версией Android SDK. Установите JDK (компиляция проверена на JDK 11; для свежего `sdkmanager` удобнее JDK 17), Bash, `zip`, OpenSSL и Android SDK Command-line Tools. Gradle, NDK и аккаунт Яндекс для сборки не нужны. Из корня репозитория:

```bash
export ANDROID_SDK_ROOT="$HOME/Android/Sdk"       # замените, если SDK в другой папке
# Укажите JAVA_HOME для вашей JDK или добавьте её bin/ в PATH.
SDKMANAGER="$ANDROID_SDK_ROOT/cmdline-tools/latest/bin/sdkmanager"
"$SDKMANAGER" --sdk_root="$ANDROID_SDK_ROOT" --licenses
"$SDKMANAGER" --sdk_root="$ANDROID_SDK_ROOT" 'platforms;android-35' 'build-tools;35.0.0' platform-tools
bash android/build.sh
```

Результат: **`android/build/Volna-Android-2.2.2-local.apk`**. Скрипт вызывает `aapt2 → javac → d8 → zipalign → apksigner`, проверяет подпись, выравнивание и печатает SHA‑256. Демо-аудио и обложки уже есть в `android/assets/`; `tools/demo.py` нужен только для их повторной генерации (Python + Pillow, NumPy, FFmpeg, DejaVu Sans). Можно указать выходной APK первым аргументом и каталог промежуточных файлов через `VOLNA_BUILD_DIR`.

## Подпись и обновления

- Без переменных подписи скрипт создаёт **локальную пару** при первом запуске (`android/.private/` или внешняя папка в `VOLNA_LOCAL_KEY_DIR`). При следующем запуске она используется повторно. Закрытый ключ и файл пароля не коммитьте; они не входят в комплект.
- **Самостоятельная сборка с новым сертификатом не обновит APK из Releases**, поскольку имя пакета совпадает, а подпись — нет. Для локальных тестов используйте отдельный эмулятор. Для обновления существующей установки сохраняйте прежний релизный ключ вне Git и увеличивайте `versionCode`. Если прежний ключ недоступен, не заменяйте им существующую линию обновлений: сборка с другим ключом потребует чистой установки.
- Для своего релиза используйте **свой** постоянный ключ вне дерева исходников: безопасно сохраните хранилище и резервную копию пароля. Чтобы использовать уже существующую пару, передайте абсолютные пути (не секреты) и имя ключа:

```bash
export VOLNA_KEYSTORE="$HOME/.config/volna-signing/release.p12"
export VOLNA_KEY_PASS_FILE="$HOME/.config/volna-signing/password"
export VOLNA_KEY_ALIAS=volna           # исправьте под ваше хранилище
bash android/build.sh "$PWD/build/Volna-Android.apk"
```

Пример предполагает, что эти файлы созданы и доступны только вам (права `600`). При необходимости сначала создайте постоянную пару во внешней папке, например `VOLNA_LOCAL_KEY_DIR="$HOME/.config/volna-signing" bash android/build.sh`; тогда имена файлов будут `local-build.p12` и `local-build-password`. Не передавайте реальные значения паролей в аргументах, переписке и CI-логах.

**Готовый `Volna-Android-2.2.2.apk` в Releases** не пересигнируйте: подпись v2/v3 совместима с 2.2.1. Это публичный сертификат, не закрытый ключ. Проверка:

```bash
BT="$ANDROID_SDK_ROOT/build-tools/35.0.0"
"$BT/apksigner" verify --min-sdk-version 26 --verbose --print-certs Volna-Android-2.2.2.apk
```

SHA‑256 сертификата должен быть `d3a083639ca5ed2d161802948a95ec599f02fb46fdf403f640db0be93dd6d0d2`. Это отпечаток **подписи**, а SHA‑256 самого файла находится в `SHA256SUMS.txt` рядом с APK.
