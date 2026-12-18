# Coding standard

The engine follows the [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines),
with the carve-outs below that suit a game engine. Layout is [STYLE.md](STYLE.md) (`.clang-format`).
The rules are checked by clang-tidy in CI (`.clang-tidy`; warnings are errors), so a new violation
fails the build.

## What is checked

- `cppcoreguidelines-*`, minus the carve-outs below. Examples: owning memory and no malloc/free (R.10,
  R.11), the rule of zero/five (C.21), C arrays (ES.27, use `std::array`), `reinterpret_cast` and
  `const_cast` (Type.1, Type.3), uninitialised members (Type.6), non-const globals (I.2).
- `misc-const-correctness` (Con.1-4) and `modernize-use-nodiscard`.
- `bugprone-*`, `clang-analyzer-*` and `performance-*`, as before.

## Carve-outs (turned off in `.clang-tidy`)

| Check | Why |
|---|---|
| `avoid-magic-numbers` | Too noisy for tuning values, colours and sizes; the compiler and review catch the real cases. |
| `non-private-member-variables-in-classes` | Components and plain structs are data, on purpose. |
| `pro-bounds-constant-array-index` | Wants GSL's `at()`; `std::array` and `std::vector` indexing is the norm here. |
| `pro-bounds-pointer-arithmetic` | Byte-level audio, decoder and pack code. |
| `avoid-do-while` | Used inside the assert macros. |
| `pro-type-vararg` | SDL logging and `snprintf`. Revisit when moving to `std::format`. |
| `avoid-const-or-ref-data-members` | View and handle structs hold references. |
| `macro-usage` | The assert macros need `__FILE__`/`__LINE__`, and the key lists are X-macros. |
| `use-enum-class` | Bit-flag enums (`TileFlag`, `WallSide`) are meant to be unscoped. Newer clang-tidy only. |
| `missing-std-forward` | The check flags callables that are called more than once, where forwarding would be wrong. |
| special member functions: `AllowSoleDefaultDtor`, `AllowMissingMoveFunctionsWhenCopyIsDeleted` | Interface base classes and non-copyable types need no move functions. |

`tests/` has its own `.clang-tidy` that turns the Core Guidelines checks off, so test code stays
easy to write. The bug-finding checks still apply there.

## Game-specific habits

- No exceptions on hot paths; the ECS asserts (`ENGINE_ASSERT`) rather than throws in Release.
- Raw pointers and spans are fine as non-owning views. Owners are `std::unique_ptr`, containers or
  small RAII wrappers.
- No RTTI in engine code paths.

## Allowed exceptions

When a rule is right in general but wrong for one line, suppress it on that line with the check's name,
for example `// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)`. Use it for:

- `reinterpret_cast` between byte types and `char`/`void` for files, SDL and sound devices.
- A `const_cast` that implements the non-const overload through the const one, or hands SDL a read-only buffer.
- Global state that is deliberate: the assert handler, the active asset source, the loaded pack.
- A table of aggregates built from designated initialisers (`constexpr Tone kEat[] = ...`), which
  `std::array` cannot deduce.
