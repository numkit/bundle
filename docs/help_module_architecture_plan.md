# План архитектуры модуля справки, поиска и верификации вызовов `numkit::help` (`ABI v4`)

> [!IMPORTANT]
> **Ключевая концепция (чистый `L0` поверх `keel` + единый источник правды в `.rodata` и `help/<lang>.json`):**
> 1. **`numkit::help` (`L0`, чистый `keel`: `core`, `utf8`, `json`, `fs` — `0BSD`, Zero-STL)** — **ноль зависимостей от `numkit::Value` и `numkit::Engine`** (`~30 КиБ`). Благодаря этому один и тот же C++20 код каталога, бинарного слепка `FlatHelpBlob`, поиска `Char 3-grams + BM25`, рендера `L1/L2` и валидатора вызовов законно линкуется и в `engine`/`m_lang`, и в изолированный UI-клиент `numkit_ide` (Desktop + WebAssembly), и во внешние сервисы ИИ-агентов (такие как `ai_agent.app` в `cmdeck`) без нарушения графа слоёв.
> 2. **Двухслойный каталог `Base FlatHelpBlob + Runtime Overlay`** — базовый бинарный каталог `catalog.nkhelp` (`~100..150 КиБ`) собирается **на этапе сборки (`build-time`)** и мапится на холодном старте за `< 0.1 мс` **без `dlopen`** ленивых `.dll`/`.so` тулбоксов (`signal`, `control`, `stats`, `cas` и др.), а динамические плагины и пользовательские пакеты `.nkz` (`numkit::pkg`) ложатся поверх него живым оверлеем.
> 3. **Языково-нейтральное ядро с текущим фокусом на `m_lang`** — все 25+ вычислительных и графических модулей описывают в `.rodata` только семантические входы/выходы (`ins`, `outs`, `minPosIn..maxPosIn`, `outMask`, `flags`, `propSchema`) без захардкоженных синтаксических строк конкретного языка. Сейчас синтаксис рендерится через `MSyntaxFormatter` (`langId = "m"`), а подключение альтернативного языка (`ILanguageBackend`) в будущем потребует лишь добавления второго форматтера (`~40 строк C++`) без переделки `ABI v4` и таблиц модулей.

---

## 1. Место в графе слоёв (`check_layering.py` & `check_api.py`)

В соответствии с правилами [check_layering.py](../scripts/check_layering.py) и [check_api.py](../scripts/check_api.py):
- Клиентская часть IDE (`modules/ide`, `numkit_ide.wasm` / Desktop) — чистый клиент `GuiKit + NKIP`, которому запрещено зависеть от `value`, `sys`, `engine` и тулбоксов.
- Изолированные процессы ИИ-агентов (`cmdeck` `ai_agent.app`) также не должны линковать `numkit_engine`, `numkit_value`, FFT и BLAS.
- В публичные заголовки `sys` и `engine` запрещено тянуть `<keel/json.h>` (`RX_SYS_FORBIDDEN_KEEL`, `RX_ENGINE_FORBIDDEN_KEEL`).

Размещение `numkit::help` на уровне **`L0` (pure-`keel`)** решает все три ограничения одновременно:

```mermaid
flowchart TD
    KEEL["keel (core / utf8 / json / fs — 0BSD, Zero-STL)"]
    HELP["L0: modules/help (numkit::help: паспорта, FlatHelpBlob, BM25, L1/L2 Renderer, CallSiteValidator)"]
    SYS["L0: modules/sys (plugin.hpp / bind.hpp / host_hooks.hpp — consteval арность + ABI v4)"]
    MODS["25+ модулей и тулбоксов: <mod>_help.cpp (.rodata) + help/{en,ru}.json + registerPropSchema"]
    PACK["Build-time упаковщик: собирает базовый catalog.nkhelp (FlatHelpBlob ~120 КиБ)"]
    ENG["L1: modules/engine (SessionContext владеет HelpCatalog, старый DynamicHelpTopic удалён)"]
    MLANG["L2: modules/m_lang (help / doc / lookfor / what / AST Call-Site Linter)"]
    IDE["L4: modules/ide (читает FlatHelpBlob через numkit::help: 0 мс тултипы, сигнатуры и поиск)"]
    AGENT["Внешний ИИ-агент (читает FlatHelpBlob из Read-Only Shm / памяти через numkit::help)"]

    KEEL --> HELP
    HELP --> SYS
    SYS --> MODS
    MODS --> PACK
    HELP --> ENG
    PACK -->|"Чтение < 0.1 мс без dlopen тулбоксов"| ENG
    ENG --> MLANG
    HELP --> IDE
    HELP --> AGENT
```

### Изменения в правилах слоёв:
1. В `check_layering.py`:
   - `help (L0)` разрешены только заголовки `<keel/...>` и `<numkit/help/...>` (`0` зависимостей от `value`, `sys`, `engine`);
   - префикс `"help"` добавляется в `SYS`, `DOMAIN_BASE_PREFIXES`, `ENGINE_ALLOWED_PREFIXES`, `CORE_ALLOWED_PREFIXES` и список разрешённых префиксов `ide` (`{"ide", "help"}`);
   - публичные заголовки `<numkit/help/spec.hpp>` не включают `<keel/json.h>` (парсинг JSON локалей изолирован внутри `modules/help/src/*.cpp`).
2. В `engine` ([session_context.hpp](../modules/engine/include/numkit/engine/spi/session_context.hpp)):
   - устаревшие структуры `DynamicHelpItem` и `DynamicHelpTopic` удаляются полностью без параллельного дублирования состояния.

---

## 2. Паспорт символа в `.rodata`, полиморфизм модулей и связь с `sys::bind.hpp` (`ABI v4`)

### 2.1. Составной ключ символа `(moduleNs, name, scope, ownerClass)`

В `numkit` короткие имена функций пересекаются между модулями и классами:
- `impulse` присутствует и в [dsp/src/module.cpp](../modules/dsp/src/module.cpp) (`impulse(b, a, [n])`, `2..3` позиционных входа), и в [control/src/module.cpp](../modules/control/src/module.cpp) (`impulse(sys, [t])`, `0..2` входа + метод LTI-классов `tf`, `ss`, `zpk`);
- `isstable` и `tf2ss` присутствуют одновременно в `signal` и `control`;
- `hann`, `hamming`, `blackman`, `rms`, `db2mag`, `mag2db` в `dsp` имеют область видимости `NamespaceOnly` (`dsp.hann`), а в тулбоксе `signal` экспортируются глобально.

Поэтому запись в каталоге идентифицируется составным ключом **`(moduleNs, name, scope, ownerClass)`**, никогда не затирая одноимённые символы соседних модулей.

### 2.2. Декларативные `constexpr`-структуры (`include/numkit/help/spec.hpp`)

Секция `.rodata` всех 25+ модулей содержит только компактный языково-независимый скелет (`~20..30 КиБ` суммарно, `0` аллокаций при старте):

```cpp
namespace numkit::help {

inline constexpr keel::u8  kVariadicArgs = 0xFFu;
inline constexpr keel::u16 kOut0         = 1u << 0;
inline constexpr keel::u16 kOut1         = 1u << 1;
inline constexpr keel::u16 kOut01        = kOut0 | kOut1;
inline constexpr keel::u16 kOut012       = kOut01 | (1u << 2);
inline constexpr keel::u16 kOut0123      = kOut012 | (1u << 3);

enum class HelpKind : keel::u8 {
    Function    = 0u, // Функция: fft, dsp.hann, plot
    Method      = 1u, // Метод класса: tf.bode (вызовы sys.bode(...) и bode(sys, ...))
    Constructor = 2u, // Конструктор класса: tf, ss, table, datetime
    Command     = 3u, // Командная форма: syms, hold, grid, pkg
    Keyword     = 4u, // Ключевое слово / встроенный оператор языка
};

enum class HelpScope : keel::u8 {
    CoreBuiltin   = 0u, // Доступна глобально И через moduleNs.name (напр. fft и dsp.fft)
    NamespaceOnly = 1u, // Доступна только через moduleNs.name (напр. dsp.hann без signal)
    ToolboxGlobal = 2u, // Глобальна в Flat-режиме при активном/доступном тулбоксе + moduleNs.name
};

enum class PosSlotKind : keel::u8 {
    Any      = 0u, // Произвольное выражение (матрица, скаляр, строка, struct, handle)
    FlagOnly = 1u, // Литеральная строка на этой позиции обязана входить в HelpItem::flags
};

enum class HelpPropKind : keel::u8 {
    Any = 0u, Scalar, Vector, Matrix, Logical, String, Enum, Color, Callback, Handle
};

struct HelpPropSpec {
    keel::StringRef                 name{};
    HelpPropKind                    kind = HelpPropKind::Any;
    keel::ArrayRef<keel::StringRef> enumChoices{};
};

struct OverloadSpec {
    keel::StringRef                 id{};             // Стабильный строковый ключ ветки ("base", "state", "econ")
    keel::ArrayRef<keel::StringRef> ins{};            // Канонические имена позиционных входов: {"b", "a", "x", "zi", "dim"}
    keel::ArrayRef<PosSlotKind>     inKinds{};        // Опциональная разметка строго флаговых слотов (FlagOnly)
    keel::ArrayRef<keel::StringRef> outs{};           // Канонические имена выходов: {"y", "zf"}
    keel::u8                        minPosIn = 0u;    // Минимум обязательных позиционных входов
    keel::u8                        maxPosIn = 0u;    // Максимум позиционных входов (или kVariadicArgs)
    keel::u16                       outMask  = kOut01;// Битовая маска допустимых nargout (напр. kOut01 | (1u<<3) у svd)
    bool                            acceptsProps = false; // Допускает ли ветка чётный хвост пар 'Name', Value из propSchema
    bool                            coreL1       = true;  // Включать ли ветку в компактную карточку модуля L1
    keel::StringRef                 syntaxOverride{}; // Непусто только для особых команд/операторов ("syms x y real")
};

struct HelpItem {
    keel::StringRef                 name{};            // Короткое имя: "filter", "hann", "bode"
    keel::StringRef                 ownerClass{};      // "" для функций; "tf" / "table" для методов классов
    HelpKind                        kind  = HelpKind::Function;
    HelpScope                       scope = HelpScope::CoreBuiltin;
    keel::StringRef                 langId{};          // "" = общий API numkit; "m" = специфично для m_lang
    keel::StringRef                 fallbackSummary{}; // Короткая ASCII EN-строка (фолбэк без диска и сети)
    keel::ArrayRef<OverloadSpec>    overloads{};
    keel::ArrayRef<keel::StringRef> flags{};           // Литеральные флаги ("full", "same", "valid", "econ")
    keel::StringRef                 propSchema{};      // Схема пар 'Name', Value ("gfx.Line", "optim.Options")
    keel::ArrayRef<keel::StringRef> seeAlso{};
};

struct HelpTopicDesc {
    keel::StringRef           moduleNs{};        // Канонический неймспейс модуля ("dsp", "signal", "control")
    keel::StringRef           category{};        // Топик справки ("elmat", "elfun", "dsp", "signal")
    keel::StringRef           fallbackTitle{};
    keel::StringRef           langId{};          // "" = общая категория; "m" = специфична для m_lang
    bool                      isToolbox = false;
    keel::ArrayRef<HelpItem>  items{};
};

} // namespace numkit::help
```

### 2.3. Расширение `PluginContext` и `consteval`-сверка с `sys::bind.hpp` (`NUMKIT_PLUGIN_ABI_VERSION 4`)

1. **Автоматическое сохранение C++ арности в `BuiltinEntry` ([plugin.hpp](../modules/sys/include/numkit/sys/plugin.hpp), [bind.hpp](../modules/sys/include/numkit/sys/bind.hpp)):**
   Шаблон `FnTraits<decltype(Fn)>` внутри `sys::entry*<Name, ...>()` уже на этапе компиляции знает точные границы входов/выходов C++ обработчика. Сохраняем эти 3 байта прямо в `BuiltinEntry` (`0` ручных правок в существующих `module.cpp`):
   ```cpp
   struct BuiltinEntry {
       keel::StringRef name;
       BuiltinFn       fn;
       keel::i32       maxOut  = -1;
       keel::u8        minIn   = 0u;
       keel::u8        maxIn   = help::kVariadicArgs;
       bool            hasOpts = false;
   };
   ```
   Это даёт `ctest` объективный compile-time эталон для автоматической сверки каждого `HelpItem::overloads` с реальной C++ сигнатурой функции.
2. **Методы регистрации в `PluginContext`:**
   - `virtual void registerHelpTopic(const help::HelpTopicDesc &topic);`
   - `virtual void registerPropSchema(keel::StringRef schemaId, keel::ArrayRef<help::HelpPropSpec> props);`
     - модуль `graphics` при инициализации одним проходом экспортирует проекцию своих таблиц [property_schema.hpp](../modules/graphics/include/numkit/graphics/property_schema.hpp) (`"gfx.Line"`, `"gfx.Axes"`, `"gfx.Figure"`, `"gfx.Surface"`, `"gfx.Histogram"` и др.) без нарушения слоёв;
     - свои схемы опций аналогично регистрируют `ode`, `optim`, `io` и `table`.

---

## 3. Шов языковой независимости (фокус на `m_lang` сейчас, 0 трения в будущем)

1. **Фильтрация по `langId` (`""` vs `"m"`):**
   - Все вычислительные, графические и системные модули имеют `langId = ""` (общий API `numkit`).
   - Конструкции и встроенные функции конкретного языка (`function`, `parfor`, `varargin`, `nargout`, `syms` и др.) регистрируются модулем `m_lang` с `langId = "m"`.
   - Запросы к `HelpCatalog` принимают `activeLangId` (по умолчанию `"m"`) и возвращают записи с `item.langId.empty() || item.langId == activeLangId`.
2. **Форматирование сигнатур через `IHelpSyntaxFormatter`:**
   - Если `ov.syntaxOverride` пуст (~98% функций), строка вызова строится форматтером активного языка из `(item.name, ov.ins, ov.outs, ov.minPosIn, ov.maxPosIn, ov.acceptsProps)`.
   - Сейчас реализуется **`MSyntaxFormatter` (`langId = "m"`)**:
     - `0` выходов -> `plot(x, y, [fmt], 'Name', Value)`
     - `1` выход -> `y = fft(x, [n, dim])`
     - `>1` выходов -> `[y, zf] = filter(b, a, x, [zi, dim])`
   - При появлении второго языка в будущем достаточно реализовать второй `IHelpSyntaxFormatter`, не меняя ни одной строчки в `*_help.cpp` и `help/<lang>.json` 25+ модулей.
3. **Интроспекция пользовательских `.m`-файлов и скриптовых пакетов `.nkz` (`numkit::pkg`):**
   - Для скриптовых функций `Engine` извлекает параметры и арность через уже существующий языково-нейтральный контракт `ILanguageBackend::inspectModuleExports` -> `ForeignModuleSig` ([lang_backend.hpp](../modules/engine/include/numkit/engine/lang_backend.hpp)) + ведущий блок комментариев, формируя динамические записи в `Runtime Overlay` каталога.

---

## 4. Многоязычные пакеты `help/<lang>.json` (`i18n`) и доставка ресурсов

Человеческие тексты хранятся отдельно от `.rodata` в директории каждого модуля: `<module>/help/en.json`, `<module>/help/ru.json` (и других языках).

### 4.1. Схема `<module>/help/<lang>.json`

Привязка текстов выполняется исключительно по **стабильным строковым ключам** (`item.name` / `ownerClass.name`, `OverloadSpec::id`, имена параметров из `ins` и `outs`), поэтому добавление и перестановка перегрузок в C++ никогда не сдвигают переводы:

```json
{
  "formatVersion": 1,
  "locale": "ru",
  "moduleNs": "dsp",
  "category": "dsp",
  "title": "Цифровая обработка сигналов (базовые преобразования и фильтры)",
  "items": {
    "filter": {
      "summary": "Одномерный цифровой БИХ/КИХ-фильтр в прямой форме II (транспонированной)",
      "details": "Фильтрует данные вектора или N-мерного массива x рациональной передаточной функцией с числителем b и знаменателем a.",
      "args": {
        "b": "Коэффициенты числителя передаточной функции",
        "a": "Коэффициенты знаменателя (a(1) != 0)",
        "x": "Входной сигнал (вектор или массив)",
        "zi": "Начальные состояния задержек длины max(length(a), length(b)) - 1",
        "dim": "Размерность, вдоль которой выполняется фильтрация"
      },
      "outs": {
        "y": "Отфильтрованный сигнал размера size(x)",
        "zf": "Конечные состояния задержек фильтра"
      },
      "overloads": {
        "base": "Фильтрация с нулевыми начальными условиями вдоль первой неединичной размерности",
        "state": "Непрерывная потоковая фильтрация с передачей вектора состояния zi -> zf",
        "dim": "Фильтрация вдоль явно заданной размерности dim"
      },
      "example": "[b, a] = butter(4, 0.2);\ny = filter(b, a, x);"
    }
  }
}
```

### 4.2. Доставка на целевых платформах и фолбэки
- **Цепочка фолбэков текста:** `activeLocale` (`ru`) -> `en` -> `HelpItem::fallbackSummary` (из `.rodata`).
- **Desktop CLI / IDE:** `<prefix>/share/numkit/help/catalog.nkhelp` + `<prefix>/share/numkit/help/<lang>/*.json`.
- **WebAssembly (`numkit_ide` / `numkit_worker`):** базовый `en`-каталог сразу в памяти без сетевых запросов; расширенные локализованные описания и примеры подтягиваются лениво через ресурсные бандлы `.nkpack` в VFS (`/usr/share/numkit/help/<lang>/`).
- **Пакеты `numkit::pkg` (`.nkz`):** `<pkg_dir>/help/<lang>.json` (с фолбэком на `docs/*.md` и ведущие `%`-комментарии `.m`) автоматически подключаются к `Runtime Overlay` при `pkg load <name>`.
- **`cmdeck`:** `/data/share/help/<lang>/*.json` собираются в `FlatHelpBlob` внутри `Read-Only ShmObject` для мгновенного Zero-Copy чтения процессом `ai_agent.app`.

---

## 5. Внутренние сервисы модуля `modules/help` (`numkit::help`)

Все публичные функции `numkit::help`, выделяющие память, принимают `keel::Allocator *mr = nullptr` строго последним параметром и помечены `[[nodiscard]]`.

### 5.1. `HelpCatalog` (`Base FlatHelpBlob + Runtime Overlay`)
- Обеспечивает `O(1)` поиск по квалифицированному имени (`"dsp.hann"`), короткому имени (`"impulse"` -> список всех кандидатов из активных модулей и классов) и алиасам категорий (`"matrix"` -> `"elmat"`, `"strings"` -> `"strfun"`).
- Отслеживает статус модуля-провайдера (`Core`, `LoadedPlugin`, `AvailableUnloadedPlugin`, `UserPackage`), позволяя `help butter` и `CallSiteValidator` полноценно работать даже до первой загрузки `numkit_signal.dll`.

### 5.2. `HelpSearchIndex` (`Char 3-grams + BM25`)
Компактный индекс символьных UTF-8 триграмм (устойчивый к падежным окончаниям и опечаткам в 1–2 буквы) сразу по `en` и активной локали пользователя:
1. **Консоль `m>` (`m_lang`):** новая встроенная команда **`lookfor`** (например, `lookfor("спектрограмма")`, `lookfor("riccati")`).
2. **`numkit_ide`:** мгновенный нечёткий поиск функций, классов и графических свойств в UI без обращения к воркеру.
3. **Маршрутизатор `T0` ИИ-агента (`Context Slicing`):** метод `selectRelevantCategories(query, astSymbols, workspaceClasses, topK, mr)` за `< 0.1 мс` выбирает 1–3 релевантных модуля для промпта.

### 5.3. `HelpRenderer` (3 режима представления)
1. **`Terminal / Markdown` (`help`, `doc`):** локализованная карточка функции со всеми перегрузками, аргументами, выходами, допустимыми `flags`, схемой свойств, примером, `See also` и списком перегрузок в других тулбоксах/классах (`Overloaded in: control/impulse, tf/impulse`).
2. **`IDE Signature & Hover Card`:** структурированная выдача активной перегрузки и текущего подсвеченного параметра при вводе `(` и `,` в редакторе, а также автодополнение ключей и `enumChoices` схемы `propSchema`.
3. **`AI L1 / L2 Cards` (всегда на компактном `en` для экономии BPE-токенов):**
   - **Этаж `L1` (~200–350 токенов на модуль):** сводка основных сигнатур (`coreL1 == true`) всех функций модуля + компактные определения `@PropSchema`.
   - **Этаж `L2` (~80–150 токенов на функцию):** полный паспорт всех веток `OverloadSpec`, `outMask`, `flags` и параметров для инструмента `m_docs_lookup("func")` и автоматических диагностик `Fixer`.

### 5.4. `CallSiteValidator` (статическая проверка вызовов с `0%` ложных срабатываний)

Фронтенд языка (`m_lang::Parser`) передаёт в `CallSiteValidator` структуру `CallSiteFacts` только для тех узлов `callee(a_0, ..., a_{n-1})`, где `callee` гарантированно не является локальной переменной, входным параметром или массивом `Workspace` и среди аргументов нет распаковки `cell{:}` / `varargin{:}`.

Алгоритм проверки в `numkit::help::CallSiteValidator`:
1. **Разрешение символа и `T0 Quick-Fix`:**
   - Если символ не найден в глобальной области, проверяет `NamespaceOnly`-записи (`hann` -> подсказка `dsp.hann` при выключенном `signal`) и ищет кандидатов с расстоянием **Левенштейна `= 1`** (`linspase` -> `linspace`).
2. **Объединение полиморфных кандидатов:**
   - Для квалифицированного вызова (`dsp.impulse(...)`) проверяются только перегрузки указанного `moduleNs`.
   - Для неквалифицированного вызова (`impulse(...)`) собирается **объединение всех перегрузок** активных/доступных модулей и одноимённых методов классов (`HelpKind::Method`, с учётом передачи `self` первым аргументом). Ошибка фиксируется **только если ни один кандидат из объединения не подходит**.
3. **Точное правило разреза `p` (позиционный префикс + хвост `'Name', Value`):**
   Перегрузка `ov` совместима с `n` аргументами и `nargout` выходами, если `(ov.outMask & (1u << nargout)) != 0` и **существует индекс разреза `p` (`ov.minPosIn <= p <= min(n, ov.maxPosIn)`)**, такой что:
   - для всех `i < p`: если `ov.inKinds[i] == PosSlotKind::FlagOnly` и `a_i` — строковый литерал, он входит в `item.flags`;
   - хвост `[p .. n)` либо пуст (`p == n`), либо `ov.acceptsProps == true`, длина `(n - p)` **чётная**, и в каждой паре `(a_k, a_{k+1})` константный строковый ключ `a_k` принадлежит `propSchema` (регистронезависимо), а константное строковое значение `Enum`-свойства принадлежит `enumChoices` (переменные и неконстантные выражения на любых позициях всегда пропускаются без ошибок).
   - *Следствие:* валидный вызов `plot(x, y, 'r--', 'LineWidth', 2)` чисто проходит при `p = 3`, а опечатка `plot(x, y, 'r--', 'LineWidht', 2)` безошибочно отлавливается на 4-м аргументе с автоприкреплением подсказки `'LineWidth'` и карточки `L2`.

### 5.5. Бинарный формат `FlatHelpBlob` (`~100..150 КиБ`)

Позиционно-независимый бинарный буфер (выравнивание 8 байт, только `u32`-смещения и индексы, `0` сырых указателей):

```text
+-------------------------------------------------------------------+
| Header (64 B): magic "NKHP", version=1, localeCode, totalBytes,   |
|                offsets/counts секций, CRC-32 / SHA-256            |
+-------------------------------------------------------------------+
| Topics Table      (HelpTopicEntry[])                              |
| Items Table       (HelpItemEntry[] — индекс по name и moduleNs)   |
| Overloads Table   (OverloadEntry[] + срезы ins / inKinds / outs)  |
| PropSchemas Table (PropSchemaEntry[] + PropFieldEntry[])          |
| Trigram Index     (отсортированные 24-битные триграммы + postings)|
| UTF-8 String Pool (дедуплицированный пул всех строк)              |
+-------------------------------------------------------------------+
```

Используется одновременно:
- как prebuilt-файл `catalog.nkhelp` для мгновенного холодного старта `Engine` без загрузки `.dll` тулбоксов;
- как однократный кадр синхронизации `ide_worker -> numkit_ide` по протоколу NKIP (`0 мс` локальные тултипы и автодополнение в редакторе);
- как содержимое `Read-Only ShmObject` для ИИ-агента `cmdeck`;
- как прямой источник документации в `numkit_pack` (полная замена хрупкого парсера [doxygen_extractor.hpp](../apps/numkit_pack/doxygen_extractor.hpp)).

---

## 6. Поэтапный план реализации и инварианты `ctest`

1. **Этап 1 — Модуль `L0` `modules/help` и `NUMKIT_PLUGIN_ABI_VERSION 4`:**
   - реализация `numkit::help` (`spec.hpp`, `HelpCatalog`, `MSyntaxFormatter`, `LocaleBundleLoader`, `HelpSearchIndex`, `HelpRenderer`, `CallSiteValidator`, `FlatHelpBlob`);
   - добавление `consteval`-полей `minIn`, `maxIn`, `hasOpts` в `BuiltinEntry` ([bind.hpp](../modules/sys/include/numkit/sys/bind.hpp)) и методов `registerHelpTopic(const HelpTopicDesc &)` / `registerPropSchema(...)` в [plugin.hpp](../modules/sys/include/numkit/sys/plugin.hpp);
   - замена `DynamicHelpTopic` в `SessionContext` на `HelpCatalog` и обновление [help_builtins.cpp](../modules/m_lang/src/lang/help_builtins.cpp) (`help`, `doc`, `lookfor`, `what`, `builtins`, `categories`) + обновление `check_layering.py` и `check_api.py`.
2. **Этап 2 — Экспорт схем свойств и наполнение паспортов 25+ модулей:**
   - экспорт `graphics::PropertySpec` в `registerPropSchema("gfx.*", ...)` и схем опций `ode`, `optim`, `io`, `table`;
   - генерация `<mod>/src/<mod>_help.cpp` и `<mod>/help/{en,ru}.json` по C++ сигнатурам всех базовых модулей, 8 тулбоксов, `graphics`, `m_ui` и `m_lang`, сборка стартового `catalog.nkhelp`.
3. **Этап 3 — Автоматический контроль целостности в `ctest` (`help_integrity_test`):**
   - **100% покрытие:** каждый символ из `FunctionRegistry`, каждый метод зарегистрированных `BuiltinClass` и каждый элемент `exports` во всех `modules/*/manifest.json` обязан иметь `HelpItem`;
   - **Compile-time согласие с C++ кодом:** автоматическая сверка `OverloadSpec` (`minPosIn`, `maxPosIn`, `outMask`) с `BuiltinEntry` (`minIn`, `maxIn`, `hasOpts`, `maxOut`) из `sys::bind.hpp`;
   - **Целостность `i18n` и схем:** 100% совпадение имён `ins` / `outs` и `OverloadSpec::id` между C++ и всеми файлами `help/<lang>.json`, а также существование всех целевых `propSchema`;
   - **Верификация `CallSiteValidator` и `FlatHelpBlob`:** round-trip сериализации блоба и эталонный набор тестов линтера (полиморфные `impulse`/`isstable`, дырявые `outMask` вроде `[U, S] = svd(A)`, разрезы `plot(x, y, 'r--', 'LineWidth', 2)` vs `'LineWidht'`).
4. **Этап 4 — Интеграция с `ide_worker` / `numkit_ide` и `numkit_pack`:**
   - передача `FlatHelpBlob` по NKIP в `numkit_ide` для локальных signature/hover-тултипов и автокомплита свойств;
   - перевод `numkit_pack` на `HelpCatalog` с удалением `doxygen_extractor.hpp`.
