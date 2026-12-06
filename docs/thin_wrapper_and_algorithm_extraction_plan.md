# Аудит явных алгоритмов и однотипных циклов: План перехода к архитектуре «Тонкой обвязки» (`A1 → A7`)

> [!IMPORTANT]
> **Главный диагноз аудита:** Этапы `C1–C5` устранили ~6 300 строк мёртвых заголовков и скалярных циклов в распределениях `stats`, но в `numkit/*` всё ещё остаются **два системных пласта технического долга**:
> 1. **Явные численные и доменные алгоритмы внутри `numkit/*`** (~35 000 строк вычислений в `stats`, `image`, `linalg`, `signal`, `dsp`, `comm`, `wavelet`, `control`, `audio`), которые по эталону `modules/optim` (всего `273` LOC и `1` цикл на весь модуль!) и `modules/ode` (`524` LOC) обязаны жить в **`keelcpp/*`** и **`stemcpp/*`**.
> 2. **Однотипные циклы маршалинга, нарезки срезов, приведения типов и перестановки индексов** (~2 184 вызовов `.elemAsDouble(`, `67` циклов `c64(elemAsDouble)`, сотни циклов `keel::as<f64>`/`keel::as<f32>` и ветвлений `if (isRowVec)`), которые должны быть заменены базовыми SIMD/strided-примитивами в `keel::vmath`, `Value` и `numkit::ops`.

---

## 1. Разбор приведённых примеров — симптомы системных пробелов

Каждый из 6 отмеченных фрагментов кода — не единичная случайность, а повторяющийся по всей кодовой базе паттерн:

| № | Паттерн из примера | Где обнаружен в коде | Корневая причина | Целевое чистое решение |
|---|---|---|---|---|
| **1** | `if (isRowVec) { for (...) srcCol[i] = x.elemAsDouble(i); } else { for (...) srcCol[i] = x.elemAsDouble(i + c*rows); }` | [fwht.cpp](file:///home/user/Projects/numkit/bundle/modules/signal/src/transforms/fwht.cpp#L64-L68), [qmf.cpp](file:///home/user/Projects/numkit/bundle/modules/wavelet/src/filter/qmf.cpp#L65-L70), [corr.cpp](file:///home/user/Projects/numkit/bundle/modules/stats/src/descriptive/corr.cpp#L29-L34), [analog.cpp](file:///home/user/Projects/numkit/bundle/modules/comm/src/modulation/analog.cpp#L56-L58), [pulse.cpp](file:///home/user/Projects/numkit/bundle/modules/comm/src/eq/pulse.cpp#L137-L160) (**>60 мест**) | Нет единого итератора по столбцам / 1-D срезам вдоль рабочей оси `Value` | Канонические `ops::forEachColSlice` / `ops::forEachSliceAlongDim` в `modules/ops` + батчевые `MatRef<T>` перегрузки в `stem::*` (zero-copy при `DOUBLE`) |
| **2** | Построение эрмитово-симметричного спектра `nslices` / `inIdx` / `outIdx` / `keel::conj` в `ifft(..., 'symmetric')` | [fft.cpp](file:///home/user/Projects/numkit/bundle/modules/dsp/src/transforms/fft.cpp#L270-L281) (а также `czt` и `interpft` в том же файле!) | Чистый алгоритм БПФ/ЦОС написан прямо внутри обвязки `numkit/dsp` | Вынести `irfft_symmetric_batch` в **`keel::fft`**, а `czt` и `interpft` — в **`stem::signal`**; в `fft.cpp` остаётся 10 строк проверки аргументов и вызов ядра |
| **3, 5** | `if (in.isComplex()) { ... } else { for (...) in_c[i] = keel::c64(in.elemAsDouble(i), 0.0); }` | **38 файлов, 67 циклов** ([mil188.cpp](file:///home/user/Projects/numkit/bundle/modules/comm/src/modulation/mil188.cpp#L72), [random_source.cpp](file:///home/user/Projects/numkit/bundle/modules/comm/src/source/random_source.cpp), [ordschur.cpp](file:///home/user/Projects/numkit/bundle/modules/linalg/src/ordschur.cpp), [conversions_extras.cpp](file:///home/user/Projects/numkit/bundle/modules/signal/src/filter_implementation/conversions_extras.cpp), [quality.cpp](file:///home/user/Projects/numkit/bundle/modules/image/src/quality/quality.cpp#L42-L50) и др.) | Ручная упаковка `real → complex` вместо SIMD-представления | Повсеместная замена на `in.viewComplex(scratch)` / `in.copyAsComplex(dst)` + **полный запрет** паттерна `c64(.*elemAsDouble` в CI |
| **4** | `for (usize i = 0; i < Ntot; ++i) mapped_C[mapping[i]] = C[i];` | [apsk.cpp](file:///home/user/Projects/numkit/bundle/modules/comm/src/modulation/apsk.cpp#L85-L87), плюс аналогичные gather/scatter в [corr.cpp](file:///home/user/Projects/numkit/bundle/modules/stats/src/descriptive/corr.cpp#L89-L122), [eigs.cpp](file:///home/user/Projects/numkit/bundle/modules/linalg/src/eigs.cpp#L135-L143), `type_convert.cpp` | Части доменного алгоритма (таблица созвездия APSK) и индексные scatter/gather размазаны по обвязке | Перенести маппинг созвездия внутрь `stem::comm::apsk_mod` / `apsk_demod`; добавить универсальные `keel::vmath::{gather, scatter, compact_mask}` |
| **6** | `for (usize i = 0; i < H*W; ++i) td[i] = keel::as<f64>(t_buf[i]);` | [imreducehaze.cpp](file:///home/user/Projects/numkit/bundle/modules/image/src/filter/imreducehaze.cpp#L225-L228), [fibermetric.cpp](file:///home/user/Projects/numkit/bundle/modules/image/src/filter/fibermetric.cpp#L107), [color_extras.cpp](file:///home/user/Projects/numkit/bundle/modules/image/src/color/color_extras.cpp), [blockcoding.cpp](file:///home/user/Projects/numkit/bundle/modules/comm/src/coding/blockcoding.cpp#L49) (**сотни циклов**) | Нет однострочного конструктора `Value` из типизированного буфера `ArrayRef<Src>` с целевым `ValueType` | Добавить `Value::fromBuffer<Src>(dims, ArrayRef<Src>, targetType, mr)` и `Value::copyTo<Dst>(MutArrayRef<Dst>)` поверх Highway-SIMD `keel::vmath::convert` |

---

## 2. Количественная картина по всем 20 модулям

Эталон чистой обвязки уже существует в репозитории — это **`modules/optim`** (`273` LOC, `1` цикл) и **`modules/ode`** (`524` LOC, `11` циклов). Сравнение с остальными модулями показывает точный объём работы:

| Модуль | Compute LOC | Compute `for`/`while` | Compute `.elemAsDouble` | Register LOC | Register `for`/`while` | Диагноз |
|---|---:|---:|---:|---:|---:|---|
| **`optim`** *(эталон)* | **273** | **1** | **0** | 0 | 0 | Чистая обвязка над `stem::optim` |
| **`ode`** *(эталон)* | **524** | **11** | **4** | 0 | 0 | Чистая обвязка над `stem::ode` |
| **`sys`** | 1 805 | 18 | 0 | 0 | 0 | Инфраструктура плагинов и ОС (чисто) |
| **`dsp`** | 2 743 | 65 | 2 | 0 | 0 | `ifftSymmetric`, `czt`, `interpft`, `convFFT`, `filter`/`filtfilt` всё ещё внутри `dsp` |
| **`audio`** | 2 890 | 51 | 20 | 930 | 6 | STFT-фрейминг, `spectralFlux`, `melspec_delta` считают математику внутри `audio` |
| **`control`** | 5 586 | 79 | 37 | 1 993 | 37 | `ss2ss`, Riccati scaling, `series`/`parallel`/`feedback`, `freq`/`bode` внутри `control` |
| **`wavelet`** | 5 968 | 147 | 82 | 1 843 | 10 | `wkeep`/`wextend`, `iswtPhase`, `ihaart`, `dyadup`/`dyaddown`, `qmf`, дерево пакетов внутри `wavelet` |
| **`comm`** | 6 138 | 170 | 68 | 4 351 | 115 | `huffman`, `arithcoding`, `randsrc`/`randerr`, `rectpulse`/`intdump`, `ammod`/`fmmod`, системные объекты `comm.*` внутри `comm` |
| **`linalg`** | 7 345 | 268 | 44 | 0 | 0 | `expm`/`logm`/`sqrtm`/`funm`, `polyeig`, `eigs`/`svds`, `normest`/`condest`, `page_ops`, `kron`/`cross` внутри `linalg` |
| **`signal`** | 13 125 | 216 | 91 | 7 043 | 123 | `env_peak`/`findpeaks_mindist`, `sos2*`/`ss2*` конверсии, `sigroi`, `buffer`, `sgolay`, метрики спектра внутри `signal` |
| **`image`** | 23 516 | 681 | 266 | 8 015 | 149 | Попиксельные циклы `color`/`color_extras`, `quality` (`immse`/`brisque`/`niqe`), `morph`, `region`, `segment`, `deconvwnr`/`psf2otf` внутри `image` |
| **`stats`** | 28 575 | 1 195 | 363 | 11 073 | 270 | Дубли `*` vs `*_full`, `mvnrnd`/`mvncdf` (Genz QMC), `corr`/`partialcorr`/`nearcorr`, `moving`, `fillmissing`, `outliers`, LM в `nlinfit`, `evalclusters` внутри `stats` |
| **`ops`** | 31 714 | 1 331 | 124 | 0 | 0 | Монолитные `.hpp` (`matrix_detail.hpp` 1343 LOC, `binary_ops_detail.hpp` 1024 LOC, `reductions_detail.hpp` 1044 LOC, `helpers.hpp` 1143 LOC) |
| **`value` / `numkit` / `graphics` / `codegen` / `cas` / `ide*`** | — | — | — | — | — | Ядро ВМ, JIT/C++ кодогенератор, граф сцены и UI; точечная зачистка маршалинга `Value` в `builtin/register` и `graphics` |

---

## 3. Целевая архитектурная граница (Правило Четырёх Слоёв)

```mermaid
flowchart TD
    subgraph L_KEEL["keelcpp/* (Базовый фундамент и линейная алгебра, Zero-Value)"]
        KV["keel::vmath — SIMD convert, gather/scatter, compact, conj_scale, sum_sq_diff, sliding 1D"]
        KF["keel::fft — fft_batch, irfft_symmetric_batch, Hermitian helpers"]
        KL["keel::linalg — decompositions, Schur/QZ, expm/logm/sqrtm/funm, polyeig, normest, kron, batched page ops"]
    end

    subgraph L_STEM["stemcpp/* (Предметные численные алгоритмы, Zero-Value)"]
        SSIG["stem::signal — conv/conv2, filter/filtfilt, czt, interpft, envelope_peak, sos/tf/ss/zpk, sigroi"]
        SSTA["stem::stats — mvn/mvt/Genz QMC, corr/partialcorr/nearcorr, mov*, fillmissing, outliers, evalclusters, lhs"]
        SIMG["stem::image — planar color batches, quality (ssim/brisque/niqe), region/fchcode, morph/geodesic, deconvwnr/psf2otf"]
        SWAV["stem::wavelet — wkeep/wextend, iswt/imodwt, ihaart, dyadup/down, qmf, wpck tree"]
        SCOM["stem::comm — apsk mapped, analog mod, huffman/arith, pulse/intdump, channel/awgn, baseband System kernels"]
        SCTL["stem::control — ss2ss, Riccati scaling, series/parallel/feedback, bode/nyquist/lsim grids"]
        SAUD["stem::audio — STFT power/mag framing, spectralFlux, melspec/deltas"]
    end

    subgraph L_OPS["numkit/value + numkit/ops (Универсальная тензорная механика Value)"]
        VAL["Value::fromBuffer / copyTo / viewDouble / viewComplex / complexElemAt"]
        SLICE["ops::forEachSliceAlongDim / forEachColSlice / forEachPage"]
    end

    subgraph L_WRAP["numkit/<toolbox> (Тонкая обвязка: ≤ 150–250 LOC на файл)"]
        WRAP["1. argcheck  →  2. zero-copy view / fromBuffer  →  3. вызов stem::* / keel::*  →  4. упаковка Value"]
    end

    L_WRAP --> L_OPS
    L_WRAP --> L_STEM
    L_WRAP --> L_KEEL
    L_STEM --> L_KEEL
    L_OPS --> L_KEEL
```

> [!TIP]
> **Золотой критерий готовности для каждого тулбокса (`dsp`, `linalg`, `signal`, `stats`, `image`, `comm`, `wavelet`, `control`, `audio`):**
> В файлах `numkit/modules/<toolbox>/src/` **не должно оставаться вложенных вычислительных циклов**. Допускаются только:
> 1. Валидация аргументов и размерностей (`*_argcheck`, `Error` с точным идентификатором `numkit:<fn>:<id>`).
> 2. Zero-copy получение срезов (`viewDouble`, `viewComplex`, `viewMatDouble`, `ops::forEachSliceAlongDim`).
> 3. Вызов чистого C++ ядра из `stem::<domain>` или `keel::<lib>`.
> 4. Формирование выходного `Value` / `struct` / `cell` (`Value::fromBuffer`, `ops::narrowDoubleToSingleIf`).

---

## 4. Поэтапный план реализации (`A1 → A7`)

Каждый этап атомарен, оставляет сборку 100% зелёной и сопровождается ужесточением проверок в [check_layering.py](file:///home/user/Projects/numkit/bundle/scripts/check_layering.py).

### Этап A1 — Универсальные примитивы маршалинга и срезов (`keel::vmath` + `modules/value` + `modules/ops`)
Закрывает **сразу все однотипные циклы из примеров №1, №3, №4, №5, №6** во всей экосистеме:
1. **`keel::vmath`**:
   - Полная матрица `keel::vmath::convert<Src, Dst>` (включая `f64 → i32/i64` с усечением, `u8/i32/u32/f32 ↔ f64`, `nonzero_to_u8`).
   - Индексные примитивы `keel::vmath::gather`, `keel::vmath::scatter`, `keel::vmath::compact_mask` (фильтрация по `u8`-маске без ручного счётчика `w++`).
   - Векторные редукции `keel::vmath::max_abs_imag`, `keel::vmath::conj_scale`, `keel::vmath::sum_sq_diff` (вещественный и комплексный).
2. **`modules/value`**:
   - `Value::fromBuffer<Src>(const Dims&, ArrayRef<Src>, ValueType target, Allocator*)` — однострочное создание `Value` любого класса из буфера `f32`/`f64`/`i32`/`u8`/`usize` через SIMD `convert`.
   - `Value::copyTo<Dst>(MutArrayRef<Dst>)` — пакетное чтение `Value` в типизированный буфер `i32`/`f32`/`u8`/`usize` без скалярного цикла `elemAsDouble`.
   - `Value::complexElem(usize i)` — `O(1)` чтение одного комплексного скаляра для любых числовых типов.
3. **`modules/ops`**:
   - `<numkit/ops/slice_iter.hpp>`: `ops::forEachColOrVec`, `ops::forEachSliceAlongDim`, `ops::forEachPage` — устраняет все ветвления `if (isRowVec) ... else ...` и ручную адресную арифметику `s * R + j` / `s + j * R`.
   - Разбиение и дедупликация 4 монолитных detail-заголовков (`matrix_detail.hpp`, `binary_ops_detail.hpp`, `reductions_detail.hpp`, `helpers.hpp`) с переводом их внутренних циклов на `keel::vmath`.
4. **Тотальная зачистка `c64(elemAsDouble)` во всех 38 файлах** → `0` вхождений по всему репозиторию.

---

### Этап A2 — Вынос алгоритмов `dsp` и `linalg` в `keel::fft`, `keel::linalg`, `stem::signal`, `stem::poly`
Превращает базовые математические модули уровня `L1.5` в тонкие адаптеры:
1. **`keel::fft` + `stem::signal` ← `modules/dsp`**:
   - Вынести эрмитово-симметричное восстановление и обратное БПФ (`ifftSymmetric` — пример №2) в `keel::fft::irfft_symmetric_batch`.
   - Вынести `czt` (Bluestein Chirp-Z), `interpft`, `conv_1d`/`conv_2d` (включая комплексный и FFT-путь `convFFT`) и N-D `iir_filter` + `filtfilt` в `stem::signal`.
2. **`keel::linalg` + `stem::poly` ← `modules/linalg`**:
   - Вынести матричные функции (`expm`, `logm`, `sqrtm`, `expmv`, Parlett `funm`), `polyeig` (companion pencil), `ordeig`, сортировку спектра `eigs`/`svds`, оценку нормы Хагера (`normest`/`condest`), `orth`/`null`/`subspace`, `kron`, `cross`/`dot` и батчевые 3-D операции (`pageinv`, `pagesvd`, `pageeig`, `pagepinv`, `pagemldivide`) в **`keel::linalg`**.
   - Вынести восстановление характеристического полинома по корням (`poly_of_matrix`) в **`stem::poly::from_roots`**.

---

### Этап A3 — Дедупликация `*` vs `*_full` и вынос алгоритмов `modules/stats` в `stem::stats` + `stem::optim`
Самый крупный по объёму выигрыш (~12 000–15 000 строк вычислений уходят из `modules/stats`):
1. **Ликвидация двойных реализаций (`*` vs `*_full`)**:
   - Объединить `multivariate.cpp` + `multivariate_detail.hpp` + `mv_full.cpp` (устранив двойной `bivariateCdf`, двойной Холецкий и двойные `mvnrnd`/`mvtrnd`/`mvncdf`) и перенести многомерные сэмплеры, плотности и интегратор **Genz (1992) QMC** в **`stem::stats`**.
   - Объединить дубликаты в `descriptive_extras.cpp` и `descriptive_extras_detail.hpp` (`partialcorr`, `detrend`, `isoutlier`, `filloutliers`).
2. **Вынос таблично-колоночной и оконной статистики в `stem::stats`**:
   - Корреляционные ядра (`corr.cpp`, `partialcorr.cpp`, `sample_corr.cpp`): взвешенная и комплексная корреляция Пирсона (через BLAS `gemm`/`herk`), попарная NaN-корреляция и проекции Хайэма `nearcorr` → **`stem::stats`**.
   - Скользящие окна (`moving_detail.hpp` 759 LOC): `movmean`, `movsum`, `movmin`, `movmax`, `movmedian`, `movvar`, `movstd`, `movmad` → **`stem::stats`**.
   - Пропуски и выбросы (`fillmissing.cpp` 794 LOC, `outliers.cpp` 520 LOC, `missing_rm_detrend.cpp`): интерполяция пропусков, критерии Hampel / MAD / Grubbs / GESD, кусочно-линейный `detrend` → **`stem::stats`**.
   - Регрессия и кластеризация: перевести `nlinfit.cpp` с рукописного `lmStep` ($O(np^2)$ тройным циклом!) на `stem::optim` + `keel::linalg`, вынести `ridge`, `glmval`, `nlparci`, `evalclusters` (Calinski-Harabasz, Davies-Bouldin, Silhouette), `lhsdesign` и взвешенный `randsample` в **`stem::stats`**.

---

### Этап A4 — Вынос алгоритмов `modules/image` в `stem::image`
Сокращает `modules/image` с ~23 500 compute LOC до тонкой классово-сохраняющей обвязки:
1. **Пакетные цветовые ядра (`color.cpp`, `color_extras.cpp` — 3 446 LOC суммарно)**:
   - Вместо попиксельных скалярных вызовов в `numkit` добавить в **`stem::image`** планарные батч-функции (`rgb_to_hsv_planar`, `hsv_to_rgb_planar`, `rgb_to_lab_planar`, wide-gamut `rgb_to_ycbcr_wide`, `cmunique` и др.) с SIMD-векторизацией по плоскостям.
2. **Метрики качества, фильтрация, морфология, сегментация и восстановление**:
   - Вынести `immse`/`psnr` (на `keel::vmath::sum_sq_diff`), `brisque`/`niqe`/`piqe` (`quality.cpp`), `psf2otf`/`otf2psf`/`deconvwnr`/`deconvreg`/`edgetaper`/`normxcorr2` (`transform.cpp`), растрирование полигонов `poly2mask` и геодезические алгоритмы (`segment.cpp`), Freeman chain code и агрегацию `regionprops` (`region.cpp`), `imlincomb`/`imapplymatrix` (`arithmetic.cpp`) в **`stem::image`**.
   - Заменить все ручные циклы конвертации буферов (`imreducehaze.cpp`, `fibermetric.cpp`, `locallapfilt.cpp`, `morph.cpp`) на `Value::fromBuffer` и `Value::copyTo`.

---

### Этап A5 — Вынос алгоритмов `modules/signal` и `modules/audio` в `stem::signal` и `stem::audio`
1. **`stem::signal` ← `modules/signal`**:
   - Вынести `findpeaks_mindist` + `env_peak` из [hilbert.cpp](file:///home/user/Projects/numkit/bundle/modules/signal/src/transforms/hilbert.cpp#L30-L120) в `stem::signal::envelope_peak` (с прямым вызовом `stem::interp`, без создания временных `Value` внутри алгоритма!).
   - Вынести матрично-полиномиальные конверсии фильтров (`sos2tf`, `sos2zp`, `tf2zpk`, `tf2ss`, `ss2tf`, `ss2zp`, `zp2ss`, `sos2ss`, `ss2sos` из `conversions_extras.cpp`), интервальную алгебру ROI (`sigroi.cpp`), кадрирование `buffer.cpp`, `sgolay`, `fwht`/`dct`/`goertzel` по срезам и спектральные метрики (`bandpower`, `obw`, `powerbw`, `enbw`) в **`stem::signal`**.
2. **`stem::audio` ← `modules/audio`**:
   - Вынести STFT-фрейминг с расчётом одностороннего спектра, `spectralFlux` ([shape_descriptors.cpp](file:///home/user/Projects/numkit/bundle/modules/audio/src/spectral/shape_descriptors.cpp)) и вычисление дельта-коэффициентов (`melspec_delta.cpp`) в **`stem::audio`**.

---

### Этап A6 — Вынос алгоритмов `modules/comm`, `modules/wavelet`, `modules/control` в `stem::*`
1. **`stem::comm` ← `modules/comm`**:
   - Встроить таблицу маппинга символов напрямую в `stem::comm::apsk_mod` / `apsk_demod` и `genqam` (убирая пример №4 из обвязки).
   - Вынести кодеки Хаффмана и арифметического кодирования (`huffman.cpp`, `arithcoding.cpp`), генераторы `randsrc`/`randerr`, `de2bi`/`bi2de`, формирование импульсов (`rectpulse`/`intdump`), аналоговую модуляцию (`ammod`/`fmmod`/`pmmod`/`ssbmod`), каналы (`awgn`/`bsc`/Рэлея/Райса) и вычислительные шаги системных объектов `comm.*` в **`stem::comm`**.
2. **`stem::wavelet` ← `modules/wavelet`**:
   - Вынести 1-D/2-D граничные расширения `wkeep`/`wextend` (`wkeep_wextend.cpp`), пофазовый `iswt`/`imodwt` (`swt.cpp`), 1-D/2-D обратный Хаар (`ihaart.cpp`), `dyadup`/`dyaddown` (`dyad.cpp`), `wrev`/`qmf` (`qmf.cpp`) и алгоритмы дерева вейвлет-пакетов (`multilevel.cpp`) в **`stem::wavelet`**.
3. **`stem::control` ← `modules/control`**:
   - Вынести симплектическое масштабирование Риккати (`riccati.cpp`), преобразование подобия `ss2ss`, алгебру соединений систем в пространстве состояний (`series`, `parallel`, `feedback`, `append` в `connect.cpp`) и частотные отклики (`freq.cpp`) в **`stem::control`** (переиспользуя общие `tf↔ss↔zpk` примитивы с `stem::signal`).

---

### Этап A7 — Финальная зачистка `numkit/builtin/register`, `graphics`, `ide_worker` и жёсткие CI-гейты
1. Перевести оставшиеся циклы чтения координат/векторов в `modules/numkit/src/builtin/register/`, `modules/graphics/src/` и `modules/ide_worker/src/` на `Value::viewDouble` / `Value::fromBuffer` / `Value::copyTo`.
2. Зафиксировать **необратимые архитектурные инварианты** в [check_layering.py](file:///home/user/Projects/numkit/bundle/scripts/check_layering.py):
   - **`0` вхождений** ручной комплексной упаковки `c64(.*elemAsDouble` во всём репозитории.
   - **Лимит размера как `.cpp`, так и `.hpp` файлов** в вычислительных тулбоксах (`≤ 500–600` строк; никаких новых монолитных `*_detail.hpp` по 1 000+ строк).
   - **Снижение потолка `.elemAsDouble(` с `2 250` до `< 800`** (только одиночные скалярные чтения опций/индексов `v.elemAsDouble(0)`).
   - **Лимит плотности циклов** в compute-файлах тулбоксов `modules/{dsp,linalg,signal,stats,image,comm,wavelet,control,audio}/src/`, гарантирующий, что новые алгоритмы добавляются только в `keelcpp/*` и `stemcpp/*`.
