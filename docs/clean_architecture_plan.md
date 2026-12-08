# План перехода к плоской архитектуре и C++ Value API (`Stage 0 → Stage 6`)

> [!IMPORTANT]
> **Ключевая концепция (двухуровневый C++ API + плоские модули):**
> 1. **`keelcpp/*` и `stemcpp/*`** — **100% математики, алгоритмов и форматов файлов** (низкоуровневый типизированный C++ API: `ArrayRef<f64>`, `MatRef<f64>`, `Options`, `keel::Error`, ноль `Value`).
> 2. **`numkit/value` + `numkit/ops` + `numkit/sys`** — механика `Value` (`ValueOut<N>`), операторы ВМ, SIMD-маршалинг, `argcheck.hpp`, `ArgParser`/`SlotParser` и адаптер `<numkit/sys/bind.hpp>` для табличной регистрации через `BuiltinFn`.
> 3. **Каждый модуль `numkit/<mod>`** — полноценная **C++20 `Value`-библиотека** (`#include <numkit/<mod>.hpp>`, `NUMKIT_<MOD>_API`) + встроенная регистрация в движке без `*_reg.cpp`, без отдельных `*_argcheck`, без циклов `for`/`while` в `src/` и без лямбд.

---

## 1. Восемь архитектурных инвариантов (единый эталон)

1. **Канонический порядок аргументов C++ API:**
   `(positional const Value & / FnHandle ..., [keel::ArrayRef<Value> opts = {}], [Ctx *ctx = nullptr], [keel::MutArrayRef<Value> outs], keel::Allocator *mr = nullptr)`
   - `keel::Allocator *mr` — **всегда строго последний** (`params[-1]`, передаётся по указателю, в публичных заголовках по умолчанию `= nullptr`; единственное исключение во всём API — `void install(PluginContext &ctx)`).
   - `keel::MutArrayRef<Value> outs` — **всегда строго перед `mr`** (`params[-2]`), возвращаемый тип функции — строго `void`.
   - Указатель контекста (`const FsContext *`, `ops::RngContext *` или `PluginContext *`), если присутствует, располагается непосредственно перед `outs` (или перед `mr` у одно-/безвыходных функций).
   ```cpp
   namespace numkit::audio {
   NUMKIT_AUDIO_API void install(PluginContext &ctx);
   [[nodiscard]] NUMKIT_AUDIO_API Value hz2mel(const Value &hz, keel::Allocator *mr = nullptr);
   [[nodiscard]] NUMKIT_AUDIO_API Value spectralFlux(const Value &x, const Value &f,
                                                     keel::ArrayRef<Value> opts = {},
                                                     keel::Allocator *mr = nullptr);
   NUMKIT_AUDIO_API void spectralFlux(const Value &x, const Value &f,
                                      keel::ArrayRef<Value> opts,
                                      keel::MutArrayRef<Value> outs,
                                      keel::Allocator *mr = nullptr);
   template <keel::usize N> requires (N == 2u)
   [[nodiscard]] inline ValueOut<N> spectralFlux(const Value &x, const Value &f,
                                                 keel::ArrayRef<Value> opts = {},
                                                 keel::Allocator *mr = nullptr);
   }
   ```
   Аргументы I/O принимают `const FsContext *fs = nullptr` (при `nullptr` в чистом C++ без `Engine` автоматически используется `FsContext::defaultNative()`).

2. **Запрет `nargout` и позиционных «мешков» `ArrayRef<Value> args`:**
   - Параметр `nargout` **запрещён** во всех публичных C++ заголовках: объём вычисляемых выходов определяется исключительно через `outs.size()`, а срез `outs.slice(0, want)` выполняет адаптер `sys::bind` на границе ВМ.
   - Функции с фиксированной максимальной арностью обязаны объявлять явные позиционные `const Value &` параметры (с `= Value()` для опциональных), а не нетипизированный `ArrayRef<Value> args`. В одной сигнатуре допускается не более одного `keel::ArrayRef<Value>` строго в позиции вариадического хвоста/опций (перед `[Ctx *]`, `[outs]`, `mr`), а любая `MutArrayRef<Value>`-функция обязана иметь хотя бы один позиционный аргумент до `opts`/`ctx`/`outs`/`mr`.

3. **Триада перегрузок и тотальный `[[nodiscard]]`:**
   - **Каждая** функция и шаблон функции, возвращающие `Value` или `ValueOut<N>`, обязаны иметь атрибут `[[nodiscard]]`.
   - Каждая мультивыходная `void fn(..., keel::MutArrayRef<Value> outs, keel::Allocator *mr = nullptr)` обязана иметь в том же заголовке возвращающие по значению перегрузки: `[[nodiscard]] inline ValueOut<N> fn(...)` для structured bindings в C++20 (`auto [a, b] = mod::fn<2>(...)`) и `[[nodiscard]] Value fn(...)` для 1-выходного вызова (если только сам шаблон `ValueOut<N>` не предоставляет значение по умолчанию `N = ...` для `1 <= N <= MaxOuts`, как `ode45`/`ode23`).

4. **Плоский модуль, полный Doxygen и табличная регистрация `sys::entry*`:**
   - Единый плоский заголовок `include/numkit/<mod>.hpp` (`NUMKIT_<MOD>_API`) и опциональный `include/numkit/<mod>/c_api.h`; единый CMake-таргет `numkit_<mod>` (без промежуточного `*_core` и без `library.hpp`).
   - Плоский `src/` без подпапок, без `*_reg.cpp` и `*_argcheck`.
   - Регистрация в `src/module.cpp` использует `constexpr BuiltinEntry[]` с шаблонами `sys::entry*<"fn", &fn>()` из `<numkit/sys/bind.hpp>` и `ctx.registerFunctions(...)` (имя функции пишется один раз, ноль сырых пар `{"fn", &...}`, ноль лямбд, полное 1-к-1 совпадение с `manifest.json`). Единственный путь с состоянием — явный `PluginContext::registerHostCallback(...)` для C-ABI хостов и внутренний `Engine::registerDynamicFunction(...)` (только для `classdef`, JIT и скриптов).
   - Плоский namespace при регистрации: функции плагина живут в `<mod>` (`"audio"`, `"wavelet"`, `"signal"`, ...), без искусственной вложенности `signal.transforms.*` / `audio.scale.*`.
   - **Полный Doxygen в `<numkit/<mod>.hpp>`:** `@file`, `@defgroup`/`@addtogroup`, `///`-блок с `@brief` или `@overload` перед каждым публичным объявлением, имена и порядок `@param` точно совпадают с параметрами C++ (включая `@param outs` строго перед `@param mr`), ноль упоминаний имени референсного продукта. Лимит `HPP_LINE_BUDGETS` в [check_layering.py](file:///C:/Users/User/Projects/numkit/bundle/scripts/check_layering.py) считает только строки кода без комментариев.

5. **Правило нуля циклов (`for` / `while` = сигнал выноса):**
   - В `modules/<mod>/src/*.cpp` допускается **0 циклов `for` / `while`**. Вся математика, алгоритмы, кодеки/парсеры форматов файлов, генераторы последовательностей и матричная упаковка выносятся в `keelcpp/*` или `stemcpp/*` (типизированные `ArrayRef`/`MatRef`, ноль `Value`), а переиспользуемая механика над `Value` — в `numkit/value`, `numkit/ops` или `numkit/sys`.

6. **Полная инкапсуляция буферов `Value`:**
   - Запрещены поштучные `.elemAsDouble(` / `.elemAsComplex(`, сырые `.rawData(` / `elementSize(`, ручные лестницы `switch (ValueType)` и ручные поэлементные циклы преобразований / `+1`-индексации. Используются только `Value::toScalar()`, `Value::toComplexScalar()`, `Value::viewDouble(scratch)` / `viewComplex(scratch)`, `Value::to*Array`, `Value::fromBuffer`, `Value::like*`, `Value::tryTransformSameRealNumeric`, `Value::transformByElemWidth` и `keel::vmath`.

7. **Декларативный парсинг и единый `argcheck`:**
   - Name-Value опции парсятся через `argcheck::ArgParser` (без ручных `+= 2` циклов); позиционные опциональные/полиморфные аргументы — через `argcheck::SlotParser` (без `const Value *extras[]`); валидация и вызов колбэков — строго через `argcheck::require*`, `Dims` и `PluginContext` (`requireContext`, `requireFuncHandle`, `callFunctionHandle*`), без локальных дубликатов `requireFloat*`, `scalarToComplex`, `resolveDefaultDim`, `isVectorValue` и `throwInputType`.

8. **Keel-чистота, прямые C++ тесты и CI-блокировка:**
   - Запрещены заголовки/типы STL из списка `check_api.py` и сырые C-типы (`size_t`, `ptrdiff_t`, `uint*_t`) вне C-ABI границ — только `keel::*`.
   - Обязателен тест `tests/cpp_api_test.cpp`, проверяющий `<numkit/<mod>.hpp>` напрямую в C++ без `Engine` (включая structured bindings).
   - Завершённый модуль добавляется в `CLEAN_FLAT_MODULES` обоих скриптов: [check_api.py](file:///C:/Users/User/Projects/numkit/bundle/scripts/check_api.py) и [check_layering.py](file:///C:/Users/User/Projects/numkit/bundle/scripts/check_layering.py). Для предварительной оценки долга по всем немигрированным модулям используется:
     ```bash
     python scripts/check_api.py --audit-all
     python scripts/check_layering.py --audit-all
     ```

### Эталонная структура модуля
```text
modules/<mod>/
  CMakeLists.txt               # единый таргет numkit_<mod> (без промежуточного *_core)
  manifest.json                # для динамических плагинов
  include/numkit/
    <mod>.hpp                  # плоский публичный C++ Value API + install(PluginContext &)
    <mod>/c_api.h              # опционально: C-ABI заголовок
  src/
    module.cpp                 # таблица BuiltinEntry[] (sys::entry*) + install() + numkit_plugin_init
    c_api.cpp                  # опционально: C-ABI мост
    <topic>.cpp                # плоские файлы реализации (0 циклов, без подпапок и *_reg.cpp)
    <mod>_internal.hpp         # только при наличии общих внутренних хелперов
  tests/
    *_test.cpp                 # тесты движка + cpp_api_test.cpp (прямой C++ без Engine)
```

---

## 2. Поэтапная дорожная карта

| Этап | Модули | Статус и содержание работ |
|---|---|---|
| **Stage 0** | `sys`, `value`, `numkit`, `codegen`, `graphics`, все `c_api.cpp` | **Завершён.** `BuiltinFn` + `BuiltinEntry` + `sys::entry*`; `ValueOut<N>` + `checkNargout` + `<numkit/sys/bind.hpp>`; `ArgParser`/`SlotParser`/`argcheck::require`; `FsContext::defaultNative()`; запрет лямбд в `registerFunction`. |
| **Stage 1 (Эталон)** | **`audio`** | **В `CLEAN_FLAT_MODULES`.** Плоский `<numkit/audio.hpp>` (`NUMKIT_AUDIO_API`), единый `SHARED` таргет `numkit_audio`, `sys::entry*` в `src/module.cpp`, плоский `src/`, `0` циклов и `0` `.elemAs*`, `cpp_api_test.cpp`. |
| **Stage 2 (L1.5 ядро)** | **`dsp`**, **`ode`**, **`optim`**, **`linalg`** | **Готово.** Все 4 модуля в **`CLEAN_FLAT_MODULES`** (`dsp`, `ode`, `optim`, `linalg`): математика в `keelcpp`, плоские заголовки/исходники, `sys::entry*`, `cpp_api_test.cpp`, линтеры зелёные. |
| **Stage 3 (Плагины I)** | **`control`**, **`wavelet`** | **Готово.** Оба модуля в **`CLEAN_FLAT_MODULES`** (`control`, `wavelet`): математика в `stem::control` / `stem::wavelet`, плоские `<numkit/<mod>.hpp>`, единые `SHARED` таргеты, `sys::entry*`, `cpp_api_test.cpp`, линтеры зелёные. |
| **Stage 4 (Плагины II)** | **`comm`**, **`signal`** (готово) | Оба в **`CLEAN_FLAT_MODULES`** (`stem::comm` / `stem::signal`, `<numkit/comm.hpp>` / `<numkit/signal.hpp>`, без `*_core`, `sys::entry*`, 0 циклов, `cpp_api_test.cpp`). |
| **Stage 5 (Плагины III)** | **`image`** (готово), **`stats`** (готово) | **`image`** и **`stats`** в **`CLEAN_FLAT_MODULES`** (`stem::image` / `stem::stats`, `<numkit/image.hpp>` / `<numkit/stats.hpp>`, единые `SHARED` таргеты, `sys::entry*`, 0 циклов, `cpp_api_test.cpp`). |
| **Stage 6 (Ядро и граф)** | **`cas`** (готово), **`ops`** (готово), **`graphics`** (готово), `numkit` (`io`, `strfun`, `timefun`, `builtin`) | **`cas`** в **`CLEAN_FLAT_MODULES`** (`stem::cas::toolbox`, `<numkit/cas.hpp>`, единый `SHARED numkit_cas`, `sys::entry*`, 0 циклов, `cpp_api_test.cpp`). **`ops`** завершён как чистый L1-слой (`<numkit/ops.hpp>`, `[[nodiscard]]`, Doxygen, `gcd<N>`, `numkit_ops_test`, `0` `.elemAs*` в `src/`). **`graphics`** завершён как чистый L3-слой (`<numkit/graphics.hpp>`, `[[nodiscard]]`, `scene_helpers.hpp`, `figure_export.cpp`, `0` `.elemAs*`/`*_reg`/ручных `isText`, `numkit_graphics_test`, гейты `check_api.py` и `check_layering.py`). Далее: `numkit` (`<numkit/numkit.hpp>`, `sys::entry*`, уплощение подпапок регистрации, `0` `.elemAs*`). |
