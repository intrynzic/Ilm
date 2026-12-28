# Ilm Test Suite

Contains runtime and compile-time unit tests for Ilm, as well as compile-fail-tests (tests that succeed if compiling their source fails).

---

## Build and run

CMake is the supported turnkey test build:

```sh
# Example using msvc with debug configuration
cmake --preset msvc
cmake --build --preset msvc-Debug --parallel
ctest --preset msvc-Debug
```

### Sanitizers

| Preset | Sanitizers |
| --- | --- |
| `clang-asan-ubsan` | AddressSanitizer (with LeakSanitizer on Linux), UndefinedBehaviorSanitizer |
| `clang-tsan` | ThreadSanitizer |

```sh
cmake --preset clang-asan-ubsan
cmake --build --preset clang-asan-ubsan --config Debug --parallel
ctest --preset clang-asan-ubsan -C Debug
```

> **Note**: MemorySanitizer is not covered: it needs an instrumented standard library.

---

## Layout

- `Unit/CompileTimeTests.cpp`: compile-time traits, API expressions, and constexpr null-state checks.
- `Unit/ScopeTests.cpp`: unique ownership, move, reset, release, destruction, alignment, and conversion.
- `Unit/RefTests.cpp`: strong ownership, reference counts, aliasing, conversions, release, and exception safety.
- `Unit/WeakRefTests.cpp`: weak ownership, locking, expiration, and conversions.
- `Unit/IntrRefTests.cpp`: `intr::Ref` / `intr::RefCounted` ownership, conversions and concurrent release.
- `Unit/CastUtilityTests.cpp`: cast helpers, `UnsafeRef`, comparisons, hashing, and stream output.
- `CompileFail/`: individual translation units expected to be rejected. `Intr*.cpp` covers the `intr` namespace.
- `compile_fail_tests.py`: negative compilation runner.

See [TESTING_PLAN.md](TESTING_PLAN.md).
