# План: эталонная единая AOT-архитектура для `.nk` и `.m` (нулевой доменный хардкод в `codegen` и `bundle`)

Этот документ — полное самодостаточное ТЗ для доведения регистрации, разрешения имён и сборки AOT-модулей в `numkit` до идеальной чистой архитектуры. Цель — добиться 100% симметрии между VM и AOT, полного паритета между `.nk` и `.m` (включая кросс-языковой single-TU интероп `.nk -> .m`) и полного удаления доменного клея из `codegen` и `bundle`.

---

## 1. Контекст и диагноз текущего состояния

После первичной очистки `modules/nk_codegen` в репозитории остались системные архитектурные дефекты:

1. **Асимметрия VM и AOT (клей в L3 `bundle` + глобальный синглтон в L2 `nk_codegen`)**
   - В **VM** архитектура уже плоская и чистая: контракт `PluginContext` живёт в L0 (`modules/sys/include/numkit/sys/plugin.hpp`), состояние принадлежит экземпляру `Engine` в L1, а каждый доменный модуль (`dsp`, `linalg`, …) и плагин (`signal`, …) регистрирует себя сам в `src/module.cpp`.
   - В **AOT** реестр `AotModuleDef` застрял в L2 (`modules/nk_codegen/include/numkit/nk_codegen/aot_module.hpp`) в виде глобального мьютексного синглтона (`snapshotRegisteredAotModules()`). Из-за этого ни L1 `dsp`, ни L3 `signal` не могут зарегистрировать AOT-описания сами — клей вынесен в `include/numkit/bundle/nk_aot_dsp.hpp` и `include/numkit/bundle/nk_aot_modules.hpp` (`registerStandardAotModules()`).
2. **Небезопасный C++-колбэк через границу модуля и ложная привязка к `nk_codegen`**
   - В `nk_aot_modules.hpp` для `kaiser(..., .beta = ...)` используется указатель на функцию `AotCustomEmitFn` (`emitKaiserAotCall`), вручную склеивающий C++-строку. Передача таких колбэков и owning-контейнеров через границу динамических DLL-плагинов нарушает чистоту ABI.
   - В `nk_aot_dsp.hpp` обёртки `dspFft`/`dspHann`/`dspKaiser` работают поверх общего L1-типа `numkit::codegen::rt::Tensor<T>` (`modules/codegen/include/numkit/codegen/rt_keel.hpp`), но ложно тянут `<numkit/nk_codegen/rt/tensor.hpp>` только ради `raiseError` и `stampRank`.
   - В `modules/codegen/CMakeLists.txt` и `aot_config.hpp.in` в L1 `numkit_codegen_core` зашиты доменные пути и таргеты `keel_fft`, `stem_signal` и `NUMKIT_BUNDLE_INCLUDE_DIR` (включая `PUBLIC` `target_include_directories` и `target_link_libraries`).
3. **Разрыв паритета `.nk` / `.m`, фейковый `signal` и дыры в пайплайне**
   - `bundle` регистрирует `"signal"` полной копией `"dsp"`, хотя `bartlett`/`flattopwin`/`kaiser` принадлежат плагину `modules/signal`, а сам `signal` не входит в `makeStandardEngine()`.
   - В старом `nk_aot_modules.hpp` у `fft`/`ifft` указано `maxArgs = 3`, а у `hann`/`hamming`/`blackman` — `maxArgs = 2`, хотя C++-обёртки принимают только **1 аргумент** (в `.m` вызов `fft(x, 128)` сломал бы компиляцию C++).
   - `m_codegen` вообще не видит `AotModuleDef`: вызовы `fft(x)`, `dsp.hann(8)`, `signal.kaiser(8, 4.0)` в `.m` откатываются на тяжёлый `SdkExecutable` (`Engine`) вместо PureKeel AOT.
   - При кросс-языковой сборке `.nk -> .m` в единый TU (`IAotLanguageBackend::emitForeignModuleToCpp`) список `aotModules` не передаётся в `m_codegen`, а возвращаемый `ForeignAotModuleResult` теряет `#include` и библиотеки (`extraIncludes`, `extraIncludeDirs`, `extraLinkLibs`, `extraWasiSrcDirs`).
   - В `nk_codegen/src/aot_targets.cpp` локально продублирован поиск статических `.lib`/`.a` (`findLibByName`/`searchRoots`), которого нет в `m_codegen/src/driver.cpp`, а в `compileFileToPlugin` дополнительные `includeDirs`/`linkLibs` вообще теряются.

---

## 2. Целевой DAG зависимостей и ключевые архитектурные решения

```
L0: value, sys
    ├─ include/numkit/sys/aot_module.hpp     — ExportScope + AotRetKind + constexpr POD-виды (AotNamedOptView,
    │                                          AotFnView с битовой маской i64ArgMask, AotModuleView)
    │                                          + owning-дескрипторы (AotNamedOptDef, AotFnDef, AotModuleDef)
    └─ include/numkit/sys/plugin.hpp         — PluginContext::registerAotModule(const sys::AotModuleView &)
                                               строго в конце vtable (100% совместимость с Plugin ABI v3)

L1: engine
    ├─ FunctionRegistry                      — хранит keel::Array<sys::AotModuleDef> внутри Engine (0 глобальных синглтонов),
    │                                          проставляет isPlugin / isIsolated синхронно с VM NamespaceMode и prefixNs
    └─ Engine::aotModules()                  — единый источник правды для всех AOT-бэкендов и JIT

L1: codegen (numkit_codegen_core — 0 зависимостей от engine, keel_fft, stem_signal, bundle)
    ├─ rt_keel.hpp                           — общий PureKeel Tensor<T> и rtThrow() для всех языков
    ├─ aot.hpp / aot_profiles.cpp            — единый резолвер aot::appendExtraAotDeps(CompileOptions &, incDirs, linkLibs)
    ├─ aot_call_emit.hpp                     — единый генератор C++-вызова по AotFnDef (i64ArgMask + namedOpts) для .nk и .m
    ├─ lang_aot_backend.hpp                  — AotCliBuildRequest + ForeignAotModuleResult несут AOT-модули и extra-зависимости;
    │                                          runCodegenCli поддерживает --pkg <name>[=<alias>] через ленивый AotCliHost-колбэк
    └─ CMakeLists.txt & aot_config.hpp.in    — ПОЛНОСТЬЮ очищены от KEEL_FFT, STEM_SIGNAL и BUNDLE_INCLUDE_DIR

L1: dsp (и далее по тому же шаблону linalg, math, ...)
    ├─ src/*.cpp                             — VM-обёртки над keel::fft / stem::signal (0 зависимостей от codegen)
    ├─ aot/numkit/dsp/aot.hpp                — header-only PureKeel AOT-обёртки над codegen::rt::Tensor<T>
    ├─ CMakeLists.txt                        — генерирует приватный dsp_aot_paths.hpp + install(DIRECTORY aot/numkit ...)
    └─ src/module.cpp                        — регистрирует VM-функции + AotModuleView("dsp")

L3: signal (динамический плагин-тулбокс)
    ├─ aot/numkit/signal/aot.hpp             — включает <numkit/dsp/aot.hpp> + bartlett, flattopwin, kaiser
    ├─ CMakeLists.txt                        — генерирует приватный signal_aot_paths.hpp + install(DIRECTORY aot/numkit ...)
    └─ src/module.cpp                        — регистрирует VM + AotModuleView("signal") с декларативным namedOpts

L2: nk_codegen & m_codegen
    ├─ nk_codegen                            — работает только от opts.aotModules (удалены синглтон и AotCustomEmitFn),
    │                                          пробрасывает aotModules в emitForeignModuleToCpp и мёрджит extra-зависимости .m
    └─ m_codegen                             — регистрирует aotModules прямо в ProjectGraph::registry (TransferRegistry),
                                               давая межпроцедурный вывод типов, поддержку и bare (fft), и квалифицированных
                                               (dsp.hann, signal.kaiser, sig.kaiser) вызовов в PureKeel без SDK

L3: bundle
    └─ ПОЛНОСТЬЮ ЧИСТЫЙ: удалены nk_aot_dsp.hpp, nk_aot_modules.hpp, registerStandardAotModules();
       CLI-приложения передают в runCodegenCli ленивый провайдер на базе makeStandardEngine() + PluginLoader
```

### Почему заголовки лежат в `modules/<domain>/aot/numkit/<domain>/aot.hpp`
1. **Прохождение `validateGeneratedKeelGuidelines()`**: в `modules/codegen/src/aot_profiles.cpp` функция `isAllowedHeader` разрешает в сгенерированном C++ только заголовки с префиксами `keel/`, `numkit/`, `stem/`. Путь `#include <numkit/dsp/aot.hpp>` проходит проверку штатно (в отличие от плоского `<dsp_aot.hpp>`).
2. **Изоляция публичного API домена**: `modules/dsp/include/numkit/` остаётся идеально плоским (содержит только `dsp.hpp`, как требует `check_layering.py`), а сама библиотека `numkit_dsp.lib` не включает `aot.hpp` и не зависит от `numkit_codegen_core`.
3. **Работа из коробки в установленном (hermetic) SDK**: правило `install(DIRECTORY aot/numkit DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})` кладёт заголовок в `<prefix>/include/numkit/dsp/aot.hpp`. Поскольку `defaultKeelCompileOptions()` в hermetic-режиме уже добавляет `<prefix>/include`, установленный SDK на машине пользователя находит `<numkit/dsp/aot.hpp>`, `<keel/fft.h>` и `<stem/signal.h>` автоматически, даже когда пути сборочного дерева разработчика отсутствуют.

### Полная изоморфность разрешения имён `.m` между VM и AOT
На `sys::AotModuleDef` хранятся два хост-флага (`bool isPlugin = false; bool isIsolated = false;`), которые выставляет **только** `FunctionRegistry` / `HostPluginContext` (сам модуль о режиме своей загрузки не знает):

| Сценарий в `Engine` | `isPlugin` | `isIsolated` | `fn.scope` | Квалифицированный вызов в `.m` (`<ns>.<fn>`) | Короткий (bare) вызов в `.m` (`<fn>`) |
|---|---|---|---|---|---|
| L1 ядро (`dsp::fft`, `ifft`) | `false` | `false` | `CoreBuiltin` | `dsp.fft(x)` -> **PureKeel** | `fft(x)` -> **PureKeel** (в т.ч. в `Isolated` mode) |
| L1 ns-extra (`dsp::hann`, …) | `false` | `false` | `NamespaceOnly` | `dsp.hann(8)` -> **PureKeel** | `hann(8)` -> **не** матчится в `dsp` (сохраняет семантику VM/автозагрузки `signal`) |
| Плагин `pkg load signal` (Standard mode) | `true` | `false` | `NamespaceOnly` | `signal.kaiser(8, 4)` -> **PureKeel** | `kaiser(8, 4)`, `bartlett(8)`, `hann(8)` -> **PureKeel** |
| Плагин `pkg load signal as sig` | `true` | `true` | `NamespaceOnly` | `sig.kaiser(8, 4)` -> **PureKeel** | `kaiser(8, 4)` -> **подавлен** (строгая изоляция алиаса) |
| Плагин в `NamespaceMode::Isolated` | `true` | `true` | `NamespaceOnly` | `signal.kaiser(8, 4)` -> **PureKeel** | `kaiser(8, 4)` -> **подавлен** (требуется квалификация) |

В `.nk` модули всегда подключаются явно через `m = use("<name>")` и вызываются квалифицированно (`m.fn(...)`), поэтому `nk_codegen` ищет строго по `mod.name == usePath`.

---

## 3. Жёсткие ограничения и правила проекта

1. **Языковой стандарт и чистота Keel**:
   - Ноль STL-заголовков и `std::`.
   - Ноль сырых C-типов (`int`, `double`, `float`, `size_t`, `const char *`) — только `keel::i32`/`i64`/`u8`/`u32`/`u64`/`usize`/`f32`/`f64`/`StringRef`/`String`/`Array`/`ArrayRef` (единственное исключение — сигнатура `int main(...)` в точках входа).
   - Ноль арифметических `static_cast` — использовать `keel::as<T>`.
   - Ноль `(void)` кастов — использовать `keel::unused(...)` / `keel::discard(...)`.
2. **Бинарная совместимость Plugin ABI v3**:
   - `PackageManager` может загружать предсобранные `numkit_signal.dll` (ABI v3) из `~/.numkit/modules/`.
   - Новый виртуальный метод `PluginContext::registerAotModule(const sys::AotModuleView &)` добавлять **строго в самый конец vtable** (после `registerCoreFunction(...)`).
   - Через границу `registerAotModule` передаются **только** non-owning `constexpr`-совместимые POD-структуры (`AotModuleView`, `AotFnView`, `AotNamedOptView`) — никаких указателей на функции и owning-контейнеров.
3. **Бюджеты строк и правила Clean Flat Modules (`scripts/check_layering.py` и `scripts/check_api.py`)**:
   - `modules/engine/include/numkit/engine/engine.hpp` сейчас занимает **`187 / 190` кодовых строк** (`PUBLIC_HPP_LINE_BUDGETS["engine"] = 190`). Новые объявления в `engine.hpp` уложить в бюджет `<= 190` кодовых строк.
   - `modules/dsp` и `modules/signal` — Clean Flat Modules: в `include/numkit/` разрешён только один плоский заголовок (`dsp.hpp` / `signal.hpp`), в `src/` запрещены поддиректории и сырые циклы `for`/`while`, лимит `.cpp` (`dsp <= 400`, `signal <= 520`), запрещены упоминания названия референсного движка даже в комментариях.
   - В заголовках запрещены анонимные `namespace {` и свободные функции с `[[maybe_unused]]` (`[header-hygiene]`).
4. **Среда сборки (Windows PowerShell 5.1)**:
   - Рабочая директория репозитория бандла: `c:\Users\User\Projects\numkit\bundle`.
   - Не использовать `&&` и `||` — только `;` с проверкой `$LASTEXITCODE`.
   - Не запускать две сборки MSBuild `-- /m:4` параллельно.
5. **Безопасность Git**:
   - **Не трогать и не стейджить** несвязанные локальные правки в `numkit/bundle`: `docs/todo/nk_language_design.md` и `examples/inspect_nde_file.m`.
   - **Не делать `git commit` / `git push`** без явной просьбы пользователя.
   - Помнить, что `modules/{sys,engine,dsp,signal,codegen,nk_codegen,m_codegen}` — отдельные git-подмодули внутри `bundle`.

---

## 4. Пошаговый план реализации (Этапы 1–8)

### Этап 1. L0 (`modules/sys`) — единый ABI-безопасный AOT-контракт

- [ ] Создать `modules/sys/include/numkit/sys/aot_module.hpp`:
  - Вынести сюда `enum class ExportScope : keel::u8 { NamespaceOnly = 0u, CoreBuiltin = 1u };` в `namespace numkit` (чтобы избежать циклических `#include` с `plugin.hpp`) и сделать `using numkit::ExportScope;` в `namespace numkit::sys`.
  - В `namespace numkit::sys` объявить:
    - `enum class AotRetKind : keel::u8 { Any = 0u, F64, I64, Bool, Str, Void, MatF64, MatC64, MatBool };`
    - `inline constexpr keel::u32 kAotCastAllArgsI64 = 0xFFFFFFFFu;`
  - **Non-owning POD-представления для `constexpr`-таблиц и DLL ABI (`structSize` для расширяемости, перегрузки и multi-return):**
      ```cpp
      enum class AotTypeTag : keel::u8 {
          Any = 0u, F64, F32, I64, Bool, Str, Void,
          MatF64, MatF32, MatC64, MatC32, MatI64, MatBool,
          MatRealOrComplexF64, ScalarNumeric
      };
      using AotRetKind = AotTypeTag;

      struct AotNamedOptView {
          keel::StringRef name;
          keel::StringRef defaultCppExpr;
          keel::i32       posIndex  = -1;   // >= 0: может передаваться позиционно под этим индексом
          bool            castToI64 = false;
          AotTypeTag      typeTag   = AotTypeTag::Any;
      };

      struct AotFnView {
          keel::StringRef                 name;
          keel::i32                       minArgs       = 0;
          keel::i32                       maxArgs       = -1;
          AotTypeTag                      retKind       = AotTypeTag::Any;
          keel::StringRef                 cppFuncName;
          keel::u32                       i64ArgMask    = 0u; // бит k => обернуть posArgs[k] в keel::as<keel::i64>(...)
          ExportScope                     scope         = ExportScope::NamespaceOnly;
          keel::ArrayRef<AotNamedOptView> namedOpts{};
          keel::ArrayRef<AotTypeTag>      paramTypes{};
          keel::ArrayRef<AotTypeTag>      extraRetKinds{};
          keel::u32                       structSize    = keel::as<keel::u32>(sizeof(AotFnView));
      };

      struct AotModuleView {
          keel::StringRef                 name;
          keel::ArrayRef<keel::StringRef> includes;
          keel::ArrayRef<keel::StringRef> includeDirs;
          keel::ArrayRef<keel::StringRef> linkLibs;
          keel::ArrayRef<keel::StringRef> wasiSrcDirs;
          keel::ArrayRef<AotFnView>       funcs;
          keel::u32                       structSize = keel::as<keel::u32>(sizeof(AotModuleView));
      };
      ```
    - **Owning-дескрипторы на стороне хоста (`Engine` / `codegen`):**
      - `AotNamedOptDef` (`name`, `defaultCppExpr`, `posIndex`, `castToI64`, копирующий конструктор/`operator=` через `.clone()`, `fromView(...)`).
      - `AotFnDef` (`name`, `minArgs`, `maxArgs`, `retKind`, `cppFuncName`, `i64ArgMask`, `scope`, `namedOpts`, `.clone()`, `castsPosArgToI64(keel::usize idx) const noexcept`).
      - `AotModuleDef`:
        - Поля: `name`, `includes`, `includeDirs`, `linkLibs`, `wasiSrcDirs`, `funcs`, плюс хост-флаги `bool isPlugin = false;` и `bool isIsolated = false;`.
        - Методы: `static AotModuleDef fromView(const AotModuleView &v, keel::Allocator *mr = nullptr)`, `const AotFnDef *findFn(keel::StringRef fnName) const noexcept` (header-inline без отдельного `.cpp`, чтобы L0 `sys` оставался компактным), `.clone()`.
- [ ] В `modules/sys/include/numkit/sys/plugin.hpp`:
  - Включить `#include <numkit/sys/aot_module.hpp>` и убрать локальное дублирование `enum class ExportScope`.
  - **В самый конец** `class PluginContext` (строго после `registerCoreFunction(...)`) добавить:
    ```cpp
    virtual void registerAotModule(const sys::AotModuleView &mod) {
        keel::unused(mod);
    }
    ```
- [ ] В `scripts/check_layering.py`:
  - Добавить `"aot_module.hpp"` в `SYS_ALLOWED_PUBLIC_HEADERS`.

---

### Этап 2. L1 (`modules/engine`) — владение `aotModules` в `Engine` и симметрия `NamespaceMode`

- [ ] В `modules/engine/include/numkit/engine/spi/func_registry.hpp` и `modules/engine/src/engine/func_registry.cpp`:
  - В `FunctionRegistryState` добавить `keel::Array<sys::AotModuleDef> aotModules;`.
  - Реализовать `void registerAotModule(const sys::AotModuleView &view, keel::StringRef prefixNs = "", bool fromPlugin = false)`:
    - Если `view.name.empty() && prefixNs.empty()`, игнорировать.
    - Сконструировать `sys::AotModuleDef def = sys::AotModuleDef::fromView(view, eng_.mr);`.
    - `def.isPlugin = fromPlugin;`
    - Если `!prefixNs.empty()` (`pkg load signal as sig`):
      - `def.name = keel::String::from(prefixNs, eng_.mr);`
      - `def.isIsolated = true;`
      - Для каждой `fn` в `def.funcs`: `fn.scope = ExportScope::NamespaceOnly;`.
    - Иначе:
      - `def.isIsolated = fromPlugin && (state_.namespaceMode == NamespaceMode::Isolated || state_.isolatedPluginNamespaces.contains(def.name.as_ref()));`
    - Если модуль с таким `def.name` уже есть в `state_.aotModules` — заменить запись (upsert без дубликатов), иначе `push_back(keel::move(def))`.
  - В `FunctionRegistry::setNamespaceMode(NamespaceMode mode)` синхронно обновлять `isIsolated` для уже загруженных плагинов:
    - Для каждого `m` в `state_.aotModules`: если `m.isPlugin`, выставлять `m.isIsolated = (mode == NamespaceMode::Isolated) || state_.isolatedPluginNamespaces.contains(m.name.as_ref())`.
  - Добавить геттер `[[nodiscard]] keel::ArrayRef<sys::AotModuleDef> aotModules() const noexcept { return state_.aotModules.as_ref(); }`.
- [ ] В `modules/engine/src/engine/plugin_loader.cpp`:
  - В `HostPluginContext` переопределить:
    ```cpp
    void registerAotModule(const sys::AotModuleView &mod) override {
        const keel::StringRef effPrefix = !prefixNs_.empty() ? prefixNs_.as_ref() : keel::StringRef{};
        engineImpl(engine_).funcs->registerAotModule(mod, effPrefix, /*fromPlugin=*/true);
    }
    ```
    (Если `mod.name` пуст, а `defaultNs_` задан и `prefixNs_` пуст — использовать `defaultNs_` как имя модуля.)
- [ ] В `modules/engine/include/numkit/engine/engine.hpp` и `modules/engine/src/engine/engine.cpp`:
  - Добавить в одну строку (чтобы гарантированно уложиться в лимит **`<= 190` кодовых строк** `engine.hpp`):
    ```cpp
    void registerAotModule(const sys::AotModuleView &mod) override; [[nodiscard]] keel::ArrayRef<sys::AotModuleDef> aotModules() const noexcept;
    ```
  - В `engine.cpp` делегировать в `impl_->funcs->registerAotModule(mod, {}, /*fromPlugin=*/false)` и `impl_->funcs->aotModules()`.

---

### Этап 3. L1 (`modules/dsp`) и L3 (`modules/signal`) — перенос AOT-обёрток и путей к владельцам

- [ ] **`modules/dsp`**:
  - Создать `modules/dsp/aot/numkit/dsp/aot.hpp` (header-only, 0 STL, 0 сырых типов, без анонимных namespace):
    - Включает **только** `<keel/fft.h>`, `<stem/signal.h>`, `<numkit/codegen/rt_keel.hpp>`.
    - В `namespace numkit::dsp::aot`:
      - Внутренний `inline`-хелпер `stampRank2D` / выставление `out.explicitRank = keel::as<keel::u8>(x.logicalRank())` напрямую на `numkit::codegen::rt::Tensor<T>`.
      - Ошибки через `numkit::codegen::rt::rtThrow(...)`.
      - Функции:
        - `fft(const Tensor<keel::f64> &x)` -> `Tensor<c128>`
        - `fft(const Tensor<c128> &x)` -> `Tensor<c128>`
        - `ifft(const Tensor<c128> &x)` -> `Tensor<c128>`
        - `ifft(const Tensor<keel::f64> &x)` -> `Tensor<c128>` (вещественный `ifft([1, 2, 3, 4])` в `.m` тоже работает без отката в SDK)
        - `hann(keel::i64 n)` -> `Tensor<keel::f64>` (колонка `n x 1`, `explicitRank = 2u`)
        - `hamming(keel::i64 n)` -> `Tensor<keel::f64>`
        - `blackman(keel::i64 n)` -> `Tensor<keel::f64>`
  - В `modules/dsp/CMakeLists.txt`:
    - Вычислить forward-slash пути (`file(TO_CMAKE_PATH ...)`):
      - `NUMKIT_DSP_AOT_INCLUDE_DIR` -> `${CMAKE_CURRENT_SOURCE_DIR}/aot`
      - `NUMKIT_DSP_KEEL_FFT_INCLUDE_DIR` -> `include` таргета `keel_fft` (`get_target_property(_sd keel_fft SOURCE_DIR)` + fallback на `INTERFACE_INCLUDE_DIRECTORIES`)
      - `NUMKIT_DSP_STEM_SIGNAL_INCLUDE_DIR` -> `include` таргета `stem_signal`
    - Сгенерировать приватный заголовок `${CMAKE_CURRENT_BINARY_DIR}/generated/dsp_aot_paths.hpp` (или `target_compile_definitions(numkit_dsp PRIVATE ...)`) и добавить `${CMAKE_CURRENT_BINARY_DIR}/generated` в `PRIVATE` include dirs `numkit_dsp`.
    - Добавить правило установки `install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/aot/numkit" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")` (под `include(GNUInstallDirs)`).
  - В `modules/dsp/src/module.cpp`:
    - Объявить `constexpr` таблицы с **честными арностями** (`minArgs = 1, maxArgs = 1`!):
      - `fft`, `ifft`: `minArgs = 1, maxArgs = 1, AotRetKind::MatC64, "numkit::dsp::aot::fft" / "ifft", i64ArgMask = 0u, ExportScope::CoreBuiltin`
      - `hann`, `hamming`, `blackman`: `minArgs = 1, maxArgs = 1, AotRetKind::MatF64, "numkit::dsp::aot::hann" / ..., i64ArgMask = 0x1u, ExportScope::NamespaceOnly`
    - `includes = {"<numkit/dsp/aot.hpp>"}`, `includeDirs = {DSP_AOT, KEEL_FFT, STEM_SIGNAL}`, `linkLibs = {"stem_signal", "keel_fft"}`, `wasiSrcDirs = {KEEL_FFT, STEM_SIGNAL}` (отфильтровав пустые строки, если какой-то макрос пуст в installed-сборке).
    - Вызвать `ctx.registerAotModule(...)` внутри `dsp::install(PluginContext &ctx)`.

- [ ] **`modules/signal` (плагин)**:
  - Создать `modules/signal/aot/numkit/signal/aot.hpp`:
    - Включает `<numkit/dsp/aot.hpp>`, `<stem/signal.h>`, `<numkit/codegen/rt_keel.hpp>`.
    - В `namespace numkit::signal::aot`:
      - `using numkit::dsp::aot::fft; using numkit::dsp::aot::ifft; using numkit::dsp::aot::hann; using numkit::dsp::aot::hamming; using numkit::dsp::aot::blackman;`
      - `inline Tensor<keel::f64> bartlett(keel::i64 n)`
      - `inline Tensor<keel::f64> flattopwin(keel::i64 n)`
      - `inline Tensor<keel::f64> kaiser(keel::i64 n, keel::f64 beta = 0.5)`
  - В `modules/signal/CMakeLists.txt`:
    - Вычислить forward-slash пути к `modules/signal/aot`, `modules/dsp/aot` (`get_target_property(_dsp_sd numkit_dsp SOURCE_DIR)` + sibling fallback `../dsp/aot`), `keel_fft/include` (`TARGET keel_fft` + sibling fallback `keelcpp/fft/include`), `stem_signal/include`.
    - Передать их `PRIVATE` в `numkit_signal` (через приватный generated header `signal_aot_paths.hpp`).
    - Добавить `install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/aot/numkit" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")`.
  - В `modules/signal/src/module.cpp`:
    - Объявить `constexpr sys::AotNamedOptView kKaiserOpts[] = {{"beta", "0.5", 1, false}};`.
    - Объявить `constexpr sys::AotFnView kSignalAotFns[]`:
      - `fft`, `ifft` (`1, 1, MatC64, i64ArgMask = 0u`)
      - `hann`, `hamming`, `blackman`, `bartlett`, `flattopwin` (`1, 1, MatF64, i64ArgMask = 0x1u`)
      - `kaiser` (`minArgs = 1, maxArgs = 2, MatF64, "numkit::signal::aot::kaiser", i64ArgMask = 0x1u, ExportScope::NamespaceOnly, kKaiserOpts`) — обратить внимание: **`i64ArgMask = 0x1u` обязателен**, чтобы 0-й аргумент `n` кастовался к `keel::i64`, а `beta` оставался `keel::f64`!
    - `includes = {"<numkit/signal/aot.hpp>"}`, `linkLibs = {"stem_signal", "keel_fft"}`.
    - Вызвать `ctx.registerAotModule(...)` внутри `signal::install(PluginContext &ctx)`.

- [ ] **Правила слоистости для `modules/*/aot/` в `scripts/check_layering.py`**:
  - Не добавлять `"aot"` в общий `iter_source_files` вслепую (чтобы `DOMAIN_BASE_PREFIXES` и `PLUGIN_TOOLBOXES` не ругались на `<numkit/codegen/rt_keel.hpp>`), а добавить отдельную проверку AOT-заголовков для всех `modules/*/aot/`:
    1. Каждый `.hpp` обязан лежать по каноническому пути `modules/<mod>/aot/numkit/<mod>/*.hpp`.
    2. Разрешённые `#include <numkit/...>`: только `<numkit/codegen/rt_keel*.hpp>`, заголовки `<numkit/<mod>/aot*.hpp>` своего модуля и (для плагина `signal`) `<numkit/dsp/aot.hpp>`. Запрещены `value`, `sys`, `engine`, `m_lang`, `nk_lang`, `m_codegen`, `nk_codegen`, `bundle`, `graphics`, `ide`.
    3. Прогонять те же проверки `[header-hygiene]` (нет `namespace {`, нет `[[maybe_unused]]` свободных функций, бюджет `<= 300` кодовых строк) и отсутствие STL.

---

### Этап 4. L1 (`modules/codegen`) — полная очистка от доменов, единые хелперы и CLI-контракт

- [ ] **Полная вычистка доменных зависимостей из `modules/codegen`**:
  - Из `modules/codegen/aot_config.hpp.in` удалить `NUMKIT_CODEGEN_KEEL_FFT_INCLUDE_DIR`, `NUMKIT_CODEGEN_STEM_SIGNAL_INCLUDE_DIR`, `NUMKIT_CODEGEN_BUNDLE_INCLUDE_DIR`.
  - Из `modules/codegen/CMakeLists.txt` удалить:
    - вызовы `_nk_find_dep_inc` для `NUMKIT_KEEL_FFT_INCLUDE_DIR` и `NUMKIT_STEM_SIGNAL_INCLUDE_DIR`, а также `NUMKIT_BUNDLE_INCLUDE_DIR`;
    - строки `$<$<BOOL:${NUMKIT_KEEL_FFT_INCLUDE_DIR}>:...>` и `$<$<BOOL:${NUMKIT_STEM_SIGNAL_INCLUDE_DIR}>:...>` из `target_include_directories(numkit_codegen_core PUBLIC ...)`;
    - строки `$<$<TARGET_EXISTS:keel_fft>:keel_fft>` и `$<$<TARGET_EXISTS:stem_signal>:stem_signal>` из `target_link_libraries(numkit_codegen_core PUBLIC ...)`.
- [ ] **Единый резолвер внешних AOT-библиотек и путей в `numkit::codegen::aot`**:
  - В `modules/codegen/include/numkit/codegen/aot.hpp` и `modules/codegen/src/aot_profiles.cpp` добавить:
    ```cpp
    void appendExtraAotDeps(CompileOptions &opts,
                            keel::ArrayRef<keel::String> extraIncludeDirs,
                            keel::ArrayRef<keel::String> extraLinkLibs);
    ```
  - Внутри `aot_profiles.cpp` переиспользовать `detectPrefix()`, `collectSearchRoots()` и `findStaticLib()` (поддерживая как короткие имена вроде `"stem_signal"` / `"keel_fft"`, так и уже готовые пути к существующим файлам `.lib`/`.a`).
- [ ] **Единый генератор декларативного вызова `AotFnDef`**:
  - Создать `modules/codegen/include/numkit/codegen/aot_call_emit.hpp` в `namespace numkit::codegen`:
    - `struct AotCallNamedArg { keel::StringRef name; keel::StringRef cppExpr; };`
    - `inline keel::String emitAotFnCallCpp(const sys::AotFnDef &fn, keel::ArrayRef<keel::String> posArgs, keel::ArrayRef<AotCallNamedArg> namedArgs = {})`:
      1. Определяет `basePosCount`: минимальный `opt.posIndex >= 0` среди `fn.namedOpts` (или `posArgs.size()`, если `fn.namedOpts.empty()` или все `opt.posIndex < 0`).
      2. Для `i` от `0` до `keel::min(basePosCount, posArgs.size())`: эмитит `posArgs[i]`, оборачивая в `keel::as<keel::i64>(...)`, если `fn.castsPosArgToI64(i)`.
      3. Для каждого `opt` в `fn.namedOpts`:
         - если в `namedArgs` найден `opt.name` -> берёт его `cppExpr`;
         - иначе если `opt.posIndex >= 0 && keel::as<keel::usize>(opt.posIndex) < posArgs.size()` -> берёт `posArgs[keel::as<keel::usize>(opt.posIndex)]`;
         - иначе -> берёт `opt.defaultCppExpr`.
         - Если `opt.castToI64` (или `opt.posIndex >= 0 && fn.castsPosArgToI64(keel::as<keel::usize>(opt.posIndex))`) -> оборачивает в `keel::as<keel::i64>(...)`.
      4. Возвращает `keel::format("{}({})", fn.cppFuncName, argList)`.
- [ ] **Расширение `lang_aot_backend.hpp` и `driver_cli.cpp` (включая кросс-языковой интероп и `--pkg`)**:
  - В `ForeignAotModuleResult` добавить `extraIncludes`, `extraIncludeDirs`, `extraLinkLibs`, `extraWasiSrcDirs` (`keel::Array<keel::String>`, с `.clone()` в copy-ctor/`operator=`).
  - В `IAotLanguageBackend::emitForeignModuleToCpp` добавить 4-й параметр `keel::ArrayRef<sys::AotModuleDef> aotModules = {}`.
  - В `AotCliBuildRequest` добавить `keel::Array<sys::AotModuleDef> aotModules;` (с `.clone()`).
  - Для `driver::runCodegenCli` добавить легковесный L1-колбэк провайдера модулей (без зависимости `codegen -> engine`!):
    ```cpp
    struct AotPackageSpec {
        keel::String name;
        keel::String alias; // пусто => обычная загрузка; непусто => аналог `pkg load <name> as <alias>`
    };
    using AotModulesProviderFn = keel::Array<sys::AotModuleDef> (*)(
        keel::ArrayRef<AotPackageSpec> requestedPkgs,
        void *userData);
    ```
  - В `driver_cli.cpp`:
    - Поддержать флаг `--pkg <name>` и `--pkg <name>=<alias>` (может повторяться несколько раз; добавить строку в `--help`).
    - Поддержать прозрачную ленивую автоподгрузку `AotAutoloadFn` (`findPackageLibrary` на `use("<mod>")` в `.nk` и `tryAutoLoadForFunction` по `pg.unresolvedCalls` в `.m` в Standard mode), чтобы `numkit --aot script.nk` / `numkit build script.m` работали без ручного `--pkg`.
    - Вызывать `initModules(requestedPkgs.as_ref(), req.aotModules, userData)` **только после** обработки `--help` и валидации аргументов (нулевой оверхед на `numkit_codegen --help`!).

---

### Этап 5. L2 (`modules/nk_codegen`) — переход на `sys::AotModuleDef` и полный кросс-языковой мёрдж

- [ ] **Удалить** `modules/nk_codegen/include/numkit/nk_codegen/aot_module.hpp` и `modules/nk_codegen/src/aot_module.cpp`.
- [ ] В `modules/nk_codegen/include/numkit/nk_codegen/aot.hpp` и `src/aot_internal.hpp`:
  - Подключить `<numkit/sys/aot_module.hpp>`.
  - В `AotOptions` заменить `extraModules` на `keel::Array<sys::AotModuleDef> aotModules;`.
- [ ] В `src/aot_analyze.cpp`, `src/aot_emit_types.cpp`, `src/aot_emit_mod.cpp`:
  - Полностью убрать `snapshotRegisteredAotModules()` — использовать только `opts.aotModules`.
  - В `aotRegistryInspectAdapter` (`src/aot_emit_mod.cpp`) выставлять `outSig.acceptsNamedOpts = !af->namedOpts.empty();`.
  - При вызове `foreign->emitForeignModuleToCpp(rm.canonicalPath.as_ref(), mf.argSpecs.as_ref(), LowerMode::PureKeel, plan.aotModules.as_ref())` в `src/aot_emit_mod.cpp`:
    - Собирать foreign-модули **до** эмиссии шапки `#include` (либо вставлять `em.extraIncludes` в общий список `emittedIncs`), чтобы `#include <numkit/dsp/aot.hpp>`, использованный внутри `.m`-модуля, гарантированно попал в верхнюю часть единого C++ TU!
    - Мёрджить `em.extraIncludeDirs`, `em.extraLinkLibs`, `em.extraWasiSrcDirs` в `AotResult &res`.
- [ ] В `src/aot_emit_std_ui.cpp`:
  - Удалить ветку `if (af->customEmit) ...` и ручной цикл `castArgsToI64`; вызывать единый `numkit::codegen::emitAotFnCallCpp(*af, posArgs.as_ref(), namedPairs.as_ref())`.
- [ ] В `src/aot_targets.cpp` и `src/aot_backend.cpp`:
  - В `aot_targets.cpp` заменить локальные `findLibByName` / `searchRoots` на вызов `numkit::codegen::aot::appendExtraAotDeps(opts, res.extraIncludeDirs.as_ref(), res.extraLinkLibs.as_ref())`.
  - В `aot_backend.cpp`:
    - Копировать `req.aotModules` в `AotOptions::aotModules`.
    - В `compileFileToPlugin` при `!nr.requiresSdk` также вызывать `aot::appendExtraAotDeps(copts, nr.extraIncludeDirs.as_ref(), nr.extraLinkLibs.as_ref())`.

---

### Этап 6. L2 (`modules/m_codegen`) — нативная интеграция через `ProjectGraph` и `TransferRegistry`

Интегрировать `aotModules` в существующую архитектуру `ProjectOptions -> ProjectGraph (TransferRegistry) -> lowerProjectToIr -> IrModule -> emitKeelCpp` без протаскивания глобального состояния или поломки сигнатур `inferExpr`:

- [ ] **`ProjectOptions` и `ProjectGraph` (`include/numkit/m_codegen/project_graph.hpp`, `src/project_graph.cpp`)**:
  - Добавить `keel::Array<sys::AotModuleDef> aotModules;` в `ProjectOptions` (с `.clone()`) и в `ProjectGraph`.
  - Добавить методы поиска на `ProjectGraph`:
    - `findQualifiedAotFn(keel::StringRef modName, keel::StringRef fnName, keel::usize nArgs) const noexcept` -> проверяет `mod.name == modName`, наличие `fn` и арность `[minArgs, maxArgs]`.
    - `findBareAotFn(keel::StringRef fnName, keel::usize nArgs) const noexcept` -> ищет среди `aotModules` функцию подходящей арности, где `(!mod.isIsolated) && (fn.scope == ExportScope::CoreBuiltin || mod.isPlugin)` (с приоритетом у `!mod.isPlugin && fn.scope == ExportScope::CoreBuiltin`, как в `FunctionRegistry`).
  - В `buildProjectGraphImpl` скопировать `opts.aotModules` в `pg.aotModules` и **перед** `registerUserFunctions` / `registerClassConstructors` вызвать `registerAotModuleTransfers(pg.registry, pg.aotModules.as_ref())`:
    - Регистрирует в `pg.registry` правила вывода типа как для квалифицированного ключа `"<mod>.<fn>"`, так и для допустимых bare-ключей `"<fn>"` (не перезаписывая встроенные базовые трансферы `zeros`/`ones`/`sin`/... из `registerStandardTransfers`, если они уже есть в `pg.registry`).
    - Маппинг `AotRetKind -> InferredType` (при условии, что все входные `ArgInfo` конкретны и совместимы, а арность лежит в `[minArgs, maxArgs]`):
      - `MatC64` -> `InferredType::concrete(ValueType::COMPLEX, shape)` (для 1-аргументного тензорного входа сохранять `args[0].type.shape`, для скалярного входа — `Shape::scalar()` / `Shape::unknown()`);
      - `MatF64` -> `InferredType::concrete(ValueType::DOUBLE, shape)` (если 0-й аргумент имеет `i64ArgMask & 1u` и известную неотрицательную константу `n`, можно сразу выводить точный `Shape::dims(n, 1u)`, иначе `Shape::colVector()`);
      - `MatBool` -> `InferredType::concrete(ValueType::LOGICAL, Shape::unknown())`;
      - `F64` -> `InferredType::scalar(ValueType::DOUBLE)`;
      - `I64` -> `InferredType::scalar(ValueType::INT64)`;
      - `Bool` -> `InferredType::scalar(ValueType::LOGICAL)`;
      - `Str` -> `InferredType::concrete(ValueType::STRING, Shape::scalar())`;
      - `Void` -> `InferredType::scalar(ValueType::EMPTY)` (обрабатывается как `IrType::voidType()` при lowering).
- [ ] **Вывод типов для квалифицированного вызова `<mod>.<fn>(...)` в `src/inference_expr.cpp`**:
  - В `NodeType::CALL`, ветка `callee.type == NodeType::FIELD_ACCESS`: если `callee.children[0]` — это `IDENTIFIER` `<mod>`, которого **нет** в `env` (`!env.has(modName)`), и `reg.has(keel::format("{}.{}", modName, callee.strValue))`, возвращать `{reg.apply(qualKey, argInfos), ConstVal::unknown()}`!
  - Благодаря этому межпроцедурный вывод типов в пользовательских `.m`-функциях и методах классов автоматически работает и для `fft(x)`, и для `dsp.hann(8)` / `signal.kaiser(8, 4.0)`!
- [ ] **IR и Lowering (`include/numkit/m_codegen/ir.hpp`, `src/ir/ir_lower_expr.cpp`)**:
  - В `IrExprKind` добавить `AotCall` (или хранить метаданные вызова на `IrExpr`: `strVal = fn.cppFuncName`, `bitsVal = fn.i64ArgMask`, плюс индекс дескриптора `(modIdx, fnIdx)` или развёрнутый список аргументов с подставленными `defaultCppExpr`).
  - В `IrModule` добавить списки использованных AOT-зависимостей: `aotIncludes`, `extraIncludeDirs`, `extraLinkLibs`, `extraWasiSrcDirs` (`keel::Array<keel::String>`).
  - В `lowerCallNode` (`src/ir/ir_lower_expr.cpp`):
    1. В ветке `callee.type == NodeType::IDENTIFIER` (после пользовательских функций и базовых `isPureNativeBuiltin`, **до** `lowerSdkCall`): если все `irArgs` конкретны (`!a->type.isDynamic()`) и `ctx.ms.project.findBareAotFn(name, irArgs.size())` нашёл `(mod, fn)`, создавать `IrExprKind::AotCall` с конкретным `IrType`, регистрировать зависимости `mod` в `ctx.ms.mod` и **не** вызывать `noteSdk(...)` (`requiresSdk = false`).
    2. В ветке `callee.type == NodeType::FIELD_ACCESS`: если `callee.children[0]` — `IDENTIFIER` `modName`, которого нет в `ctx.vars` и нет среди классов, проверить `ctx.ms.project.findQualifiedAotFn(modName, callee.strValue, nArgs)`. Если найден и все аргументы конкретны — аналогично понижать в `IrExprKind::AotCall` без `noteSdk(...)`!
- [ ] **Генерация C++ (`include/numkit/m_codegen/keel_emitter.hpp`, `src/emit/emit_module.cpp`, `src/emit/emit_expr.cpp`)**:
  - В `KeelEmitResult` добавить `extraIncludes`, `extraIncludeDirs`, `extraLinkLibs`, `extraWasiSrcDirs` (`keel::Array<keel::String>`).
  - В `emitKeelCpp` (`src/emit/emit_module.cpp`): сразу после `#include <numkit/codegen/rt_keel_math.hpp>` (строго **снаружи** `namespace {`!) эмитить все уникальные `#include ...` из `mod.aotIncludes`, а списки `mod.aotIncludes`, `mod.extraIncludeDirs`, `mod.extraLinkLibs`, `mod.extraWasiSrcDirs` копировать в `KeelEmitResult`.
  - В `emit_expr.cpp`: для `IrExprKind::AotCall` вызывать единый `numkit::codegen::emitAotFnCallCpp(...)`.
- [ ] **Драйвер и бэкенд (`include/numkit/m_codegen/driver.hpp`, `src/driver.cpp`, `src/aot_backend.cpp`)**:
  - Добавить `keel::Array<sys::AotModuleDef> aotModules;` в `driver::BuildOptions` (с `.clone()`) и пробрасывать в `toProjectOptions(opts)`.
  - В `driver::compileFileToExecutable` и `driver::compileFileToPlugin`: если `!em.requiresSdk`, вызывать `numkit::codegen::aot::appendExtraAotDeps(copts, em.extraIncludeDirs.as_ref(), em.extraLinkLibs.as_ref())`.
  - В `m_codegen/src/aot_backend.cpp`:
    - В `toBuildOpts(req)` копировать `req.aotModules`.
    - В `emitForeignModuleToCpp(..., aotModules, autoloadFn, autoloadCtx)` передавать `aotModules` и колбэк автоподгрузки в `ProjectOptions` и копировать `em.extraIncludes`, `em.extraIncludeDirs`, `em.extraLinkLibs`, `em.extraWasiSrcDirs` в `ForeignAotModuleResult`.
- [ ] **Tiered Native JIT (`include/numkit/m_codegen/jit.hpp`, `src/jit.cpp`)**:
  - Пробрасывать `engine.aotModules()` в `ProjectOptions` и в `computeCacheKey(...)` (отпечаток состава и режимов `isPlugin`/`isIsolated` активных AOT-модулей в SHA-256 ключе кэша).
  - При `!irMod.requiresSdk` подмешивать `numkit::codegen::aot::appendExtraAotDeps(...)` перед `compileToSharedLibrary(...)`.

---

### Этап 7. L3 (`bundle` и CLI) — полная зачистка клея и ленивая загрузка плагинов

- [ ] **Удалить файлы**:
  - `include/numkit/bundle/nk_aot_dsp.hpp`
  - `include/numkit/bundle/nk_aot_modules.hpp`
- [ ] В `apps/numkit_codegen/main.cpp` и `apps/numkit/main.cpp`:
  - Убрать `#include <numkit/bundle/nk_aot_modules.hpp>` и вызов `numkit::registerStandardAotModules()`.
  - Передавать в `numkit::codegen::driver::runCodegenCli(...)` ленивый `AotModulesProviderFn`:
    1. Создаёт `auto eng = numkit::makeStandardEngine();`.
    2. Для каждого запрошенного пакета из `--pkg <name>[=<alias>]`: находит библиотеку через `eng->pluginLoader().findPackageLibrary(pkg.name)` (или пробует `loadModule(pkg.name, pkg.alias)`) и загружает плагин в `eng` (при ошибке загрузки бросает понятный `keel::Exception`).
    3. Возвращает копию `eng->aotModules()`.
- [ ] Проверить `CMakeLists.txt`, `cmake/numkitSdkConfig.cmake` и `include/numkit/bundle/standard_library.hpp` в `bundle` на отсутствие упоминаний `nk_aot_dsp` / `nk_aot_modules` / `registerStandardAotModules` (при этом экспорт самих `keel_fft` и `stem_signal` в `numkitSdkConfig.cmake` для SDK оставить, так как они нужны `numkit_dsp`).

---

### Этап 8. Тесты и комплексная верификация

- [ ] **Автономные тесты L2 без `Engine`**:
  1. `modules/nk_codegen/tests/aot_e2e_test.cpp`:
     - Перевести `opts.extraModules` на `opts.aotModules` (`numkit::sys::AotModuleDef`).
     - Добавить кейс с декларативным `namedOpts` + `i64ArgMask = 0x1u` (проверка позиционной, именованной и дефолтной подстановки без `AotCustomEmitFn`).
  2. `modules/m_codegen/tests/...` (например в `wave_c2_ir_test.cpp` или новом `aot_module_test.cpp`):
     - Автономный тест без `Engine`, передающий тестовый `sys::AotModuleDef` в `driver::BuildOptions::aotModules`: проверка вывода типов в пользовательской `.m`-функции, генерации `#include <numkit/...>` и флага `requiresSdk == false` как для bare `CoreBuiltin`, так и для квалифицированного `<mod>.<fn>(...)`, плюс проверка подавления bare-вызова при `isIsolated = true`.
- [ ] **Интеграционные E2E-тесты в `bundle` (`tests/nk_m_aot_interop_test.cpp`)**:
  1. `.nk` PureKeel AOT с `eng->aotModules()` от `makeStandardEngine()`: `dsp.hann(8)` + `dsp.fft(w)` (`requiresSdk == false`, в C++ включён `<numkit/dsp/aot.hpp>`, бинарник компилируется и выдаёт точный результат).
  2. `.m` PureKeel AOT с `eng->aotModules()` от `makeStandardEngine()`:
     - `y = fft(x)` (`requiresSdk == false`, компилируется и численно совпадает с эталоном);
     - квалифицированный `w = dsp.hann(8)` (`requiresSdk == false`);
     - bare `hann(8)` без загруженного `signal` уходит в `requiresSdk == true` (сохранение семантики VM).
  3. Кросс-языковой single-TU `.nk -> .m` PureKeel AOT: `.nk` вызывает `.m`-функцию, внутри которой вызывается `fft(x)` — весь объединённый TU остаётся PureKeel (`requiresSdk == false`), содержит `<numkit/dsp/aot.hpp>`, линкует `keel_fft` и выполняется с кодом `0`!
  4. Динамический плагин `signal` (если `numkit_signal` собран / доступен через `PluginLoader`):
     - После `eng->pluginLoader().loadModule(sigLib)` и в `.nk` (`signal.kaiser(8, .beta = 4.0)`, `signal.bartlett(8)`), и в `.m` (`kaiser(8, 4.0)`, `bartlett(8)`) компилируется в чистый PureKeel (`requiresSdk == false`).
     - После изолированной загрузки `eng->pluginLoader().loadModule(sigLib, "sig")` вызов `sig.kaiser(8, 4.0)` компилируется в PureKeel, а bare `kaiser(8, 4.0)` в `.m` не промоутится в глобальную область (`requiresSdk == true`).
- [ ] **Обязательные команды проверки (Windows PowerShell 5.1 из `c:\Users\User\Projects\numkit\bundle`)**:
  1. Проверка отсутствия старого хардкода и удалённых символов:
     ```powershell
     Select-String -Path "apps\*\*.cpp","include\numkit\bundle\*.hpp","modules\codegen\aot_config.hpp.in","modules\codegen\CMakeLists.txt","modules\codegen\include\numkit\codegen\*.hpp","modules\codegen\src\*.cpp","modules\nk_codegen\include\numkit\nk_codegen\*.hpp","modules\nk_codegen\src\*.cpp","modules\m_codegen\include\numkit\m_codegen\*.hpp","modules\m_codegen\src\*.cpp","modules\m_codegen\src\*\*.cpp" -Pattern "dspFft|dspHann|dspKaiser|KEEL_FFT|STEM_SIGNAL|BUNDLE_INCLUDE_DIR|registerStandardAotModules|nk_aot_dsp|nk_aot_modules|AotCustomEmitFn|snapshotRegisteredAotModules"
     ```
     Ожидается: **0 совпадений**.
  2. Архитектурные линтеры:
     ```powershell
     python scripts/check_layering.py; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
     python scripts/check_api.py; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
     ```
  3. Сборка и прогон тест-сьютов `numkit/bundle`:
     ```powershell
     cmake --build build --config Release -- /m:4; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
     .\build\modules\dsp\Release\numkit_dsp_test.exe
     .\build\modules\codegen\Release\numkit_codegen_test.exe
     .\build\modules\nk_lang\Release\numkit_nk_lang_test.exe
     .\build\modules\nk_codegen\Release\numkit_nk_codegen_test.exe
     .\build\modules\m_lang\Release\numkit_m_lang_test.exe
     .\build\modules\m_codegen\Release\numkit_m_codegen_test.exe
     .\build\Release\numkit_bundle_test.exe --gtest_filter=*Nk*:*Namespace*:*Plugin*:*Aot*
     ```
     (Плюс `numkit_m_codegen_e2e_test.exe` и `numkit_signal_test.exe`, если соответствующие таргеты включены в `build`.)
  4. Сборка и регрессия `cmdeck/bundle` (**строго после** завершения MSBuild в `numkit`):
     ```powershell
     cmake --build c:\Users\User\Projects\cmdeck\bundle\build --config Release -- /m:4; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
     ctest --test-dir c:\Users\User\Projects\cmdeck\bundle\build -C Release --output-on-failure
     ```

---

## 5. Критерии приёмки (Definition of Done)

- [ ] Удалены `include/numkit/bundle/nk_aot_dsp.hpp`, `include/numkit/bundle/nk_aot_modules.hpp`, `modules/nk_codegen/include/numkit/nk_codegen/aot_module.hpp` и `modules/nk_codegen/src/aot_module.cpp`.
- [ ] В `modules/codegen/CMakeLists.txt` и `aot_config.hpp.in` нет ни одного упоминания `keel_fft`, `stem_signal`, `KEEL_FFT`, `STEM_SIGNAL`, `BUNDLE_INCLUDE_DIR`.
- [ ] В L0 `modules/sys/include/numkit/sys/aot_module.hpp` живёт единый ABI-безопасный контракт с битовой маской `i64ArgMask` и декларативными `namedOpts` (ноль C++-колбэков, `PluginContext::registerAotModule` строго в конце vtable ABI v3).
- [ ] `modules/dsp` и `modules/signal` владеют заголовками `aot/numkit/<domain>/aot.hpp` (проходящими `validateGeneratedKeelGuidelines` и готовыми к `cmake --install`), честными арностями `minArgs`/`maxArgs` и регистрируют свои AOT-описания в `src/module.cpp`.
- [ ] В L1 `modules/codegen` работают общие `aot::appendExtraAotDeps(...)` и `emitAotFnCallCpp(...)` (без дублирования между `nk_codegen` и `m_codegen`), а `runCodegenCli` поддерживает `--pkg <name>[=<alias>]` через ленивый провайдер без оверхеда на `--help`.
- [ ] `m_codegen` интегрирует `aotModules` через `ProjectGraph` + `TransferRegistry`, компилируя и bare (`fft(x)`, `kaiser(8, 4.0)`), и квалифицированные (`dsp.hann(8)`, `sig.kaiser(8, 4.0)`) вызовы в чистый **PureKeel** (`requiresSdk == false`) с полной изоморфностью `NamespaceMode` и изолированных алиасов VM.
- [ ] Кросс-языковой single-TU интероп `.nk -> .m` (`emitForeignModuleToCpp`) пробрасывает `aotModules` и корректно мёрджит `#include` и линкуемые библиотеки.
- [ ] `check_layering.py` (включая новый гейт `modules/*/aot/` и лимит `engine.hpp <= 190`) — 0 нарушений; `check_api.py` — 0 нарушений; все тесты `numkit` и `cmdeck` (`9/9`) — 100% зелёные.
- [ ] Несвязанные локальные файлы (`docs/todo/nk_language_design.md`, `examples/inspect_nde_file.m`) не затронуты.
