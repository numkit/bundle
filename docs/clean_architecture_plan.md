# План перехода к плоской архитектуре и C++ Value API (`Stage 0 → Stage 6`)

> [!IMPORTANT]
> **Ключевая концепция (двухуровневый C++ API + плоские модули):**
> 1. **`keelcpp/*` и `stemcpp/*`** — **100% математики, алгоритмов и форматов файлов** (низкоуровневый типизированный C++ API: `ArrayRef<f64>`, `MatRef<f64>`, `Options`, `keel::Error`, ноль `Value`).
> 2. **`numkit/value` + `numkit/ops` + `numkit/sys`** — механика `Value` (`ValueOut<N>`), операторы ВМ, SIMD-маршалинг, `argcheck.hpp` и компиляторный адаптер `<numkit/sys/bind.hpp>` для регистрации C++ функций обычными указателями `BuiltinFn`.
> 3. **Каждый модуль `numkit/<mod>`** — полноценная **C++20 `Value`-библиотека** (`#include <numkit/<mod>.hpp>`, `NUMKIT_<MOD>_API`) + встроенная регистрация в движке без `*_reg.cpp`, без отдельных `*_argcheck` и без лямбд.

---

## 1. Пять архитектурных инвариантов

1. **Единый C++ `Value`-интерфейс без дублирования со `stem`/`keel`:**
   Каждая функция модуля объявляется один раз в плоском заголовке `include/numkit/<mod>.hpp` с унифицированной `const Value &` сигнатурой:
   ```cpp
   namespace numkit::audio {
   NUMKIT_AUDIO_API void install(PluginContext &ctx);
   NUMKIT_AUDIO_API Value hz2mel(const Value &hz, keel::Allocator *mr = nullptr);
   NUMKIT_AUDIO_API Value spectralFlux(const Value &x, const Value &f,
                                       keel::ArrayRef<Value> opts = {},
                                       keel::Allocator *mr = nullptr);
   NUMKIT_AUDIO_API void spectralFlux(keel::MutArrayRef<Value> outs,
                                      const Value &x, const Value &f,
                                      keel::ArrayRef<Value> opts = {},
                                      keel::Allocator *mr = nullptr);
   template <keel::usize N> requires (N == 2u)
   inline ValueOut<N> spectralFlux(...); // structured binding в C++: auto [f, fc] = audio::spectralFlux<2>(...)
   }
   ```
   Аргументы I/O принимают `const FsContext *fs = nullptr` (при `nullptr` в чистом C++ без `Engine` автоматически используется `FsContext::defaultNative()`).
   Вся проверка аргументов и делегирование в `keel::*`/`stem::*` живут **внутри самой C++ функции** (ноль `_argcheck` и ноль `_reg`).
   - **Обязательный полный Doxygen (см. `library_api.md` §19–§19a):** каждое объявление в плоском `<numkit/<mod>.hpp>` снабжается полноценной публикационной документацией (`@file`, `@defgroup`/`@ingroup`, `@brief`, математическое описание/размерности без упоминания референсного продукта, полный список Name-Value опций для `opts`, `@param`, `@return`, `@throws`, `@code ... @endcode`, `@see` и `@overload` на мультивыходных перегрузках).
2. **Статическая таблица `BuiltinFn` без лямбд и без `*_reg.cpp`:**
   Регистрация в `src/module.cpp` использует шаблон `<numkit/sys/bind.hpp>` (`&sys::bind`, `&sys::bindMulti`, `&sys::bindMultiFs`, `&sys::bindMultiOpts`), инстанцируемый в обычный указатель `BuiltinFn`. Единственный путь с состоянием — явный `PluginContext::registerHostCallback(...)` для C-ABI хостов и внутренний `Engine::registerDynamicFunction(...)` (только для `classdef`, JIT и скриптов).
3. **Плоская структура каждого модуля:**
   ```text
   modules/<mod>/
     CMakeLists.txt               # единый таргет numkit_<mod> (без промежуточного *_core)
     manifest.json                # для динамических плагинов
     include/numkit/
       <mod>.hpp                  # плоский публичный C++ Value API + install(PluginContext &)
       <mod>/c_api.h              # опционально: C-ABI заголовок
     src/
       module.cpp                 # таблица BuiltinEntry[] + install() + numkit_plugin_init
       c_api.cpp                  # опционально: C-ABI мост
       <topic>.cpp                # плоские файлы реализации (без подпапок и *_reg.cpp)
       <mod>_internal.hpp         # только при наличии общих внутренних хелперов
     tests/
       *_test.cpp                 # тесты движка + cpp_api_test.cpp (прямой C++ без Engine)
   ```
4. **Плоское пространство имён при регистрации:**
   Модуль регистрирует функции в единый плоский namespace `<mod>` (`"audio"`, `"wavelet"`, `"signal"`, ...), без искусственной вложенности `signal.transforms.*` / `audio.scale.*`.
5. **Автоматическая блокировка регрессий в CI:**
   Пройденные модули фиксируются в `CLEAN_FLAT_MODULES` внутри [check_layering.py](file:///C:/Users/User/Projects/numkit/bundle/scripts/check_layering.py) и [check_api.py](file:///C:/Users/User/Projects/numkit/bundle/scripts/check_api.py) (обязателен `<numkit/<mod>.hpp>`, запрет `library.hpp` и подпапок в `include`/`src`, запрет `*_reg.cpp`, `_reg`/`_argcheck` и лямбд в `registerFunction`). Лимит `HPP_LINE_BUDGETS` в [check_layering.py](file:///C:/Users/User/Projects/numkit/bundle/scripts/check_layering.py) считает **только строки кода** без комментариев, поэтому подробный Doxygen никогда не ограничивается по объёму.

---

## 2. Поэтапная дорожная карта

| Этап | Модули | Содержание работ |
|---|---|---|
| **Stage 0** | `sys`, `value`, `numkit`, `codegen`, `graphics`, все `c_api.cpp` | `BuiltinFn` + `BuiltinEntry` + `registerHostCallback`; `ValueOut<N>` + `checkNargout` + `<numkit/sys/bind.hpp>`; `FsContext::defaultNative()` и `PluginContext::fsContextPtr()`; запрет лямбд в `registerFunction`. |
| **Stage 1 (Эталон)** | **`audio`** | Плоский `#include <numkit/audio.hpp>` (`NUMKIT_AUDIO_API`), единый `SHARED` таргет `numkit_audio` (без `*_core` и `library.hpp`), регистрация через `<numkit/sys/bind.hpp>` в `src/module.cpp`, плоский `src/`, прямые C++ тесты `cpp_api_test.cpp` без `Engine`, включение `audio` в `CLEAN_FLAT_MODULES`. |
| **Stage 2 (L1.5 ядро)** | `dsp`, `ode`, `optim`, `linalg` | Довынос остатков математики в `keelcpp`/`stemcpp`, плоский `<numkit/<mod>.hpp>` над `Value`, перенос регистрации из `modules/numkit/src/builtin/register/` внутрь модулей через `sys::bind`, уплощение каталогов. |
| **Stage 3 (Плагины I)** | `wavelet`, `control` | Перевод оставшихся ядер в `stemcpp`, единый `SHARED` таргет + `<numkit/<mod>.hpp>` + `sys::bind`, удаление `*_reg.cpp` и промежуточных заголовков, уплощение `src/`. |
| **Stage 4 (Плагины II)** | `comm`, `signal` | Вынос оставшейся математики и DSP-конверсий в `stemcpp`, `<numkit/<mod>.hpp>`, удаление `*_reg.cpp`, уплощение `src/` и табличная регистрация. |
| **Stage 5 (Плагины III)** | `image`, `stats` | Завершение выноса алгоритмов в `stem::image` / `stem::stats`, слияние `*` и `*_full`, `<numkit/<mod>.hpp>`, удаление `*_reg.cpp`, уплощение `src/`. |
| **Stage 6 (Ядро и граф)** | `cas`, `graphics`, `ops`, `numkit` (`io`, `strfun`, `timefun`, `builtin`) | `<numkit/<mod>.hpp>`, уплощение подпапок регистрации, очистка одноразовых `_reg`/`_argcheck`, вынос `ops`-алгоритмов в `keel::vmath` / `keel::linalg`. |
