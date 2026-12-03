# План перевода ZVD-120D на нормальные инженерные рельсы

Дата: 2026-12-03. Это не рекламный манифест и не «оферта». Это рабочий план:
что уже есть, что мешает собирать и измерять, и в каком порядке это чинится.

## 0. Цель

Сделать из публичного набора файлов воспроизводимый проект:

- собирается одной командой на чистой машине;
- имеет тесты, а не только `main()` с `printf`;
- бенчмарки меряют то, что заявлено, и не зависят от запуска внешних процессов;
- CI на GitHub Actions действительно проходит;
- лицензия и условия использования понятны корпоративному юристу;
- результаты можно показать наружу без «мы что-то скомпилировали, но не знаем что».

## 1. Зафиксировать состав

Сейчас в репозитории больше 200 файлов, много датированных копий и почти одинаковых
имён. Первый шаг — не удалять, а зафиксировать, что является ядром.

Предлагаемый `MANIFEST.md`:

| # | Файл | Роль | Статус |
|---|---|---|---|
| 1 | `13.11_zvd_datacenter_node_v28_lite.c` | 120D synthesis, Lukasiewicz, LUT | core |
| 2 | `13.11_zvd_nested_storage_codec_v32.hpp` | nested codec, slots, `.zvd3` | core |
| 3 | `13.11_zvd_local_ai_proxy.cpp` | ingress proxy, cartridge bus | core |
| 4 | `13.11_zvd_ddos_aegis_v30.hpp` | flow guard | module |
| 5 | `13.11_zvd_cognitive_theatre.hpp` | 12-mask / Rashomon | module |
| 6 | `13.11_zvd_sovereign_storage_fabric.cpp` | HTTP storage, rack | module |
| 7 | `13.11_zvd_almaz_power_v30.hpp.bak` | Almaz laser/armor | attic (removed from master upstream) |
| 8 | `13.11_zvd_industry_bridge_v33.hpp` | Prometheus / AEAD | module |
| 9 | `13.11_zvd_litho_fabric_v30.hpp` | litho / AOM | module |
| 10 | `13.11_zvd_master_integration_suite_v30.cpp` | orchestrator | entry |
| 11 | `13.11_zvd_spherical_router_v32.hpp` | 120-sector router | separate contour |

Текущий upstream master — 9 модулей: Almaz переведён в `.bak`, litho/polymer
остаются standalone-модулями и проверяются отдельными тестами. Всё остальное —
`attic/` или отдельная ветка `history/`. Нельзя тащить в сборку файлы, которые
никто не проверял.

## 2. Сначала — сборка

### 2.1. Исправить блокеры

1. `13.11_zvd_local_ai_proxy.cpp:1388` начинается с `/ ====`, а не `// ====`.
   Это синтаксическая ошибка, из-за неё не собирается master suite.
2. Убрать/подавить предупреждения, которые ломают `-Werror`:
   - `_GNU_SOURCE` redefined;
   - `extern "C" inline` с инициализатором;
   - `unused-function`.
   Правильно — починить, временно — `-Wno-error`.
3. Добавить `-lssl -lcrypto`, если включён `industry_bridge`.
4. Увеличить стек: в HTTP-пути `ZvdPhaseHysteresisTracker` занимает ~128 КиБ,
   в OpenMP-бенчмарке тоже большие кадры. Без `ulimit -s 65536` и
   `OMP_STACKSIZE=64M` release-сборка падает в SIGSEGV.
   Это не «мелочь»: либо уменьшить кадры, либо документировать запуск.

### 2.2. CMake

Целевая структура:

```
CMakeLists.txt
cmake/
  ZvdOptions.cmake
include/zvd/...
src/...
tests/
benchmarks/
tools/
```

Минимальный `CMakeLists.txt`:

- `project(zvd_120d LANGUAGES C CXX)`
- `CMAKE_CXX_STANDARD 20`, `CMAKE_C_STANDARD 17`
- options:
  - `ZVD_BUILD_MASTER` (ON)
  - `ZVD_BUILD_TESTS` (ON)
  - `ZVD_BUILD_BENCHMARKS` (ON)
  - `ZVD_USE_OPENSSL` (ON)
  - `ZVD_USE_ZSTD` (OFF; только для бенчмарков)
- targets:
  - `zvd_master_suite`
  - `zvd_smoke_test`
  - `zvd_synergy_bench`
- `find_package(OpenMP)`, `find_package(OpenSSL)`
- для GCC/Clang: `-Wall -Wextra -Wno-unused-function -Wno-error` на переходный период.
- тесты через CTest; для Linux обёртка `bash -lc "ulimit -s 65536; ..."`.

### 2.3. Проверка

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Критерий: чистая Ubuntu 24.04 + `build-essential libssl-dev` собирает и проходит
`ctest` без ручных `sed`.

## 3. Тесты

Сейчас `zvd_spherical_router_selftest()` и `static_assert` — хорошее начало, но
этого мало. Нужны:

1. **Unit**
   - `sizeof(ZVD_Monolith334) == 334`;
   - LUT base-5: encode/decode всех 0..255;
   - `zvd_pack_layer_lukasiewicz` / unpack на границах `-2..2`;
   - nested codec: 1 B, 4096 B, 1 MiB, 4 055 040 B; bit-perfect;
   - router: sector < 120, shell < 16, peers < 120, subcell id;
   - storage: put/get/pread, header hashes, ASIL-D veto;
   - AEAD: encrypt/decrypt, tag mismatch.
2. **Property-based / fuzz**
   - случайные длины и паттерны, фиксированный seed;
   - libFuzzer на `zvd_nested_decode_macro_cell` и HTTP parser.
3. **Sanitizers**
   - ASan + UBSan в CI;
   - TSan для storage/router, если есть потоки.
4. **Compile-time**
   - `static_assert` на размеры структур и инварианты.

Критерий: `ctest` + sanitizer job зелёные; падение на любом входе — баг, а не
«наверное, данные плохие».

## 4. Бенчмарки

### 4.1. Что именно мерить

Для каждого кодека/пути:

- **ratio**: `raw_bytes / stored_bytes`, отдельно payload и файл с заголовком;
- **encode**: MB/s и p50/p95 на фиксированных данных;
- **decode**: MB/s и p50/p95;
- **random access**: мкс/слот, p50/p95, hit rate;
- **memory**: peak RSS и размер структур;
- **bit-perfect**: bool, иначе число не считается.

### 4.2. Данные

Не только один синтетический тензор. Минимум:

- случайные байты (ratio ~1x);
- разреженный тензор (75% нулей, как в `09`);
- квантованные веса `-2..2`;
- текст / JSON / CSV;
- реальный файл 1–100 MiB;
- граничные размеры: 1 B, 704 B, 7040 B, 1 MiB, 4 055 040 B.

### 4.3. База сравнения

- zstd level 3 и level 19;
- zlib level 6;
- lz4;
- для random access — zstd full decompress (честно, in-process, без `std::system`).

### 4.4. Формат

- JSON + Markdown;
- фиксированный seed;
- версия компилятора, CPU, число потоков;
- отдельно «модель» и «измерение». AI-симуляция из `09` — это модель стоимости,
  а не GPU-бенчмарк; её нельзя печатать как «speedup 1.99x» без пометки.

### 4.5. Что уже видно

На синтетическом 1 MiB тензоре из `09`:

- zstd -3: ~3.50x;
- ZVD `.zvd3`: ~3.54x;
- random access: ~25x быстрее полного zstd decompress;
- в `--benchmark` master suite на другом паттерне nested codec даёт 21.92x —
  это другой тензор, и это нужно печатать рядом с условиями, а не как «20x всегда».

## 5. Структура репозитория

```
include/zvd/          публичные заголовки
src/                  .c/.cpp
tests/                unit, fuzz, sanitizers
benchmarks/           bench + datasets generator
tools/                cli, ci scripts
docs/                 architecture, benchmarks, security
examples/             минимальные примеры
attic/                старые версии, не собираются
```

Правила:

- один канонический файл на алгоритм;
- никаких дат в именах;
- никаких `main()` в библиотечных файлах;
- `#pragma once` + include guards не смешивать;
- всё, что публично, имеет `SPDX-License-Identifier`.

## 6. CI

`.github/workflows/ci.yml`:

1. matrix: Ubuntu 24.04, GCC 13 и Clang 18 (позже macOS).
2. `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release`.
3. `cmake --build build -j`.
4. `ctest --test-dir build --output-on-failure`.
5. sanitizer job: `-fsanitize=address,undefined`.
6. benchmark smoke: 1 MiB, не больше 60 секунд.
7. artifacts: JSON с результатами.

Отдельно `bench.yml` — по `workflow_dispatch` и на тег, не на каждый push.

## 7. Лицензия — отложено

Автор отложил решение по лицензии. В форке не выбираем, не меняем и не
рекомендуем лицензию. Существующие документы собраны в `licenses/` без
изменений — это архив, а не новая лицензия и не юридическая рекомендация.
Для коммерческого использования нужно отдельное согласование с
правообладателем.

## 8. Документация

- `README.md`: что это, что не это, как собрать, как запустить, где бенчмарки,
  где ограничения.
- `docs/ARCHITECTURE.md`: слои 0–4, 120D = 60D face + 60D vertex, pentat logic,
  nested codec, router, storage fabric.
- `docs/BENCHMARKS.md`: методика, данные, числа, версии.
- `docs/SECURITY.md`: как сообщать об уязвимостях.
- `CONTRIBUTING.md`, `CODE_OF_CONDUCT.md`, issue/PR templates.
- `CHANGELOG.md`, SemVer, теги.

## 9. Порядок работ

| Этап | Что | Результат |
|---|---|---|
| 0 | Манифест, фиксация состава | `MANIFEST.md` |
| 1 | Синтаксис, CMake, smoke test | `cmake && ctest` зелёные |
| 2 | Unit + sanitizer | баги видны, а не «где-то падает» |
| 3 | Честные бенчмарки | ratio/speed/p50/p95/JSON |
| 4 | CI | зелёный GitHub Actions |
| 5 | Структура и дубли | `src/`, `tests/`, `attic/` |
| 6 | Лицензия и docs | понятный `LICENSE`, README |
| 7 | Релиз | тег, артефакты, changelog |

## 10. Критерий готовности

- чистая машина собирает одной командой;
- `ctest` и sanitizer зелёные;
- бенчмарк воспроизводится по seed и печатает ratio + speed + bit-perfect;
- CI зелёный на push;
- лицензия — один стандартный текст;
- README не обещает 20x без условий;
- в репозитории нет файлов, которые не собираются и не объяснены.

Это скучно. Но именно это отличает проект, который можно показать датацентру,
от папки с красивыми заголовками.
