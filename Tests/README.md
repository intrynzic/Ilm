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

For AddressSanitizer and UndefinedBehaviorSanitizer:

```sh
# ASan and UBSan aren't available on msvc
cmake --preset clang-cl -DILM_ENABLE_SANITIZERS=ON
cmake --build --preset clang-cl-Debug --parallel
ctest --preset clang-cl-Debug
```

---

## Layout

- `Unit/CompileTimeTests.cpp`: compile-time traits, API expressions, and constexpr null-state checks.
- `Unit/ScopeTests.cpp`: unique ownership, move, reset, release, destruction, alignment, and conversion.
- `Unit/RefTests.cpp`: strong ownership, reference counts, aliasing, conversions, release, and exception safety.
- `Unit/WeakRefTests.cpp`: weak ownership, locking, expiration, and conversions.
- `Unit/CastUtilityTests.cpp`: cast helpers, `UnsafeRef`, comparisons, hashing, and stream output.
- `CompileFail/`: individual translation units expected to be rejected.
- `compile_fail_tests.py`: negative compilation runner.

See [TESTING_PLAN.md](TESTING_PLAN.md).
