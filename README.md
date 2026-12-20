# OpenMaster 0.2

OpenMaster — плагін для мастерингу на JUCE (C++). Підтримує формати VST3, AU (macOS) і Standalone. Інтерфейс зроблено в сучасному стилі, схожому на плагіни Arturia. Усе вимірювання відповідає ITU-R BS.1770 / EBU R128.

![Інтерфейс OpenMaster](docs/screenshot.png)

## Як працювати

1. Оберіть пресет у браузері вгорі (◀ ▶ або клік на назву). Пресети поділено на категорії: Utility, Pop & Urban, Electronic, Rock & Band, Acoustic & Jazz, Cinematic & Ambient, Voice & Broadcast.
2. Перевірте **Delivery target** праворуч, тобто куди піде трек: Spotify, Apple Music, CD, вініл, EBU R128 тощо. Пресет уже ставить ціль, яка зазвичай підходить для жанру.
3. Натисніть **LEARN** і програвайте трек приблизно 20 секунд, бажано найгучнішу частину. Learn робить таке:
   - підбирає поріг компресора так, щоб він давав задану пресетом редукцію (зазвичай 1–2 дБ);
   - підбирає пороги мультибенда;
   - ставить поріг гейта трохи вище рівня шуму;
   - підбирає підсилення лімітера (або Output), щоб увесь трек вийшов на цільовий LUFS.
4. Докрутіть на слух:
   - макроси **Tone / Punch / Glue / Width**;
   - точки EQ прямо на аналізаторі (колесо миші змінює Q);
   - будь-який модуль ланцюжка.
5. Порівнюйте варіанти:
   - **A–F** — до 6 версій;
   - **Level Match** — порівняння на однаковій гучності.
6. Перегляньте панель **Checks** і **Streaming playback**. Остання показує, наскільки кожна платформа зробить трек тихішим або гучнішим.

Якщо навести мишу на будь-який елемент, у рядку внизу з'явиться пояснення, що він робить і які значення типові для мастерингу.

## Модулі (порядок змінюється перетягуванням)

| Модуль | Що робить |
|---|---|
| Gate | Експандер із Range/Hold: прибирає шум між фразами, не обрізаючи хвостів |
| Equaliser | Low cut, low shelf, bell і high shelf. Точки можна тягати на аналізаторі |
| Compressor | Glue-компресор із м'яким коліном і паралельним Mix |
| Multiband | 3 смуги з фазово-когерентними кросоверами Linkwitz–Riley |
| Saturation | Сатурація в стилі стрічки з 2x оверсемплінгом. Warmth додає парні гармоніки |
| Reverb | FDN-реверб на 8 ліній для легкого «простору». Має pre-delay, low/high cut на хвості і Width |
| Stereo | M/S-ширина. Bass Mono робить моно все нижче заданої частоти |
| Clipper | М'який кліпер із 2x оверсемплінгом |
| Limiter | True-peak лімітер із попереднім переглядом 1,5 мс і детекцією піків між семплами (4x) |

**Макроси:**
- **Tone** — нахил спектра до ±2 дБ;
- **Punch** — транзієнт-шейпер;
- **Glue** — штовхає компресор сильніше;
- **Width** — масштабує ширину стерео.

**Вимірювання:**
- гучність Momentary, Short-term та Integrated (LUFS, з гейтингом);
- LRA (за EBU Tech 3342);
- true peak (4x);
- PLR;
- ширина стерео й кореляція;
- аналізатор спектра з нахилом 4,5 дБ/окт.

## Норми, на які спирається плагін

| Ціль у плагіні | LUFS | True peak | Звідки |
|---|---|---|---|
| Spotify / YouTube / Tidal | −14 | −1 dBTP | Spotify for Artists; для YouTube і Tidal це спостережені значення |
| Spotify loud master | −9 | −2 dBTP | Spotify: якщо майстер гучніший за −14 LUFS, тримайте TP нижче −2 dBTP |
| Apple Music | −16 | −1 dBTP | Sound Check |
| Deezer / Amazon | ≈ −15 / ≈ −14 | −1 dBTP | Спостережені значення, офіційних цифр немає |
| AES TD1008 (музика) | −16 | −1 dBTP | Рекомендація AES для стрімінгу |
| Podcast (Apple) | −16 | −1 dBTP | Apple Podcasts |
| EBU R128 | −23 (±0,5 LU) | −1 dBTP | Європейське мовлення |
| ATSC A/85 | −24 | −2 dBTP | Телебачення США |
| CD / Download, Club / DJ | −10 / −7 | −1 dBTP | Немає нормалізації, тож це творчий вибір (типові значення) |
| Vinyl pre-master | −15 | −3 dBTP | Практична рекомендація, а не стандарт: залишає запас для інженера нарізки |

Значення LUFS у жанрових пресетах типові для комерційних релізів у кожному жанрі. Наприклад, EDM і хіп-хоп зазвичай гучніші, а джаз і класика тихіші. Ці значення — відправна точка, а не правило. Майстри, гучніші за −14 LUFS, мають стелю −2 dBTP відповідно до рекомендації Spotify.

Компресори в пресетах налаштовано за мастеринговою практикою: ratio 1,3:1–2:1, повільна атака, щоб пропускати транзієнти, і близько 1–2 дБ редукції. Цю редукцію Learn і підбирає.

Щодо вінілу: моно на басах — тема спірна. Частина інженерів нарізки радить не робити його без їхнього запиту, тому в пресеті Bass Mono стоїть лише на 100 Гц. Уточніть це в того, хто нарізатиме пластинку.

## Як отримати готові плагіни для macOS і Windows

1. Завантажте цю папку в репозиторій на GitHub.
2. GitHub Actions (`.github/workflows/build.yml`) збере плагін для macOS (Universal), Windows і Linux та запустить тести.
3. Відкрийте **Actions** → останній запуск → **Artifacts** і завантажте `OpenMaster-macOS` або `OpenMaster-Windows`.

**Встановлення**

macOS:
- `OpenMaster.vst3` → `~/Library/Audio/Plug-Ins/VST3/`
- `OpenMaster.component` → `~/Library/Audio/Plug-Ins/Components/`
- Плагін не підписаний, тому спочатку зніміть карантин:
  ```
  xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/OpenMaster.vst3
  xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/OpenMaster.component
  ```

Windows:
- `OpenMaster.vst3` → `C:\Program Files\Common Files\VST3\`

## Збірка на своєму комп'ютері

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOM_BUILD_TESTS=ON
cmake --build build --config Release --parallel
./build/OpenMasterTests_artefacts/Release/OpenMasterTests
```

## Що перевіряють тести

- Затримка, про яку плагін повідомляє DAW, збігається з реальною.
- Для кожного з 27 пресетів вихід не перевищує стелю, а true peak залишається в межах 0,3 дБ від неї.
- Learn виводить трек на ціль у межах ±1 LU (Pop, Acoustic, Classical, EBU R128). Якщо ціль недосяжна, він чесно про це повідомляє.
- Плагін витримує перевантаження на +18 дБ, працює з моно, на 44,1 і 96 кГц та з блоками будь-якого розміру.
- Працюють Level Match, версії A–F, порядок модулів, збереження стану та файли ланцюжків.

## Ліцензії

- **JUCE 8:** AGPLv3 або комерційна ліцензія. Для закритого чи платного продукту потрібна ліцензія JUCE.
- **Шрифт Inter:** SIL Open Font License (`Resources/Fonts/OFL-Inter.txt`).
- Дизайн лише натхненний стилем сучасних плагінів. Назв, логотипів чи графіки Arturia в ньому немає.

## Джерела

- Spotify for Artists, «Loudness normalization»: https://support.spotify.com/artists/article/loudness-normalization/
- EBU R 128: https://tech.ebu.ch/docs/r/r128v4_0.pdf
- ITU-R BS.2434 (огляд норм мовлення та стрімінгу): https://www.itu.int/dms_pub/itu-r/opb/rep/R-REP-BS.2434-2018-PDF-E.pdf
- Таблиця цілей платформ (2026): https://www.forasoft.com/learn/audio-for-video/articles-audio/lufs-targets-per-platform-2026
- Компресія в мастерингу (Waves): https://waves.com/8-tips-for-compression-in-mastering
- Вініл: https://www.masterdisk.com/post/mastering-for-vinyl , https://violetrecording.com/how-to-master-for-vinyl/
