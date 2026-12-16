# Ilm Test Suite

The new test suite lives in `Tests/Unit`. The previous memory-leak demo executables have been removed from the test workspace; they were small demonstrations rather than a maintainable unit-test suite.

## Build and run

CMake is the supported turnkey test build. GoogleTest is acquired with FetchContent:

```sh
cmake -S Tests -B build/tests -DCMAKE_BUILD_TYPE=Debug
cmake --build build/tests --parallel
ctest --test-dir build/tests --output-on-failure
```

For AddressSanitizer and UndefinedBehaviorSanitizer:

```sh
cmake -S Tests -B build/tests-asan -DCMAKE_BUILD_TYPE=Debug -DILM_ENABLE_SANITIZERS=ON
cmake --build build/tests-asan --parallel
ctest --test-dir build/tests-asan --output-on-failure
```

The repository's root Premake script still includes the `Tests` workspace. Its `Ilm-UnitTests` target is enabled when `GTEST_ROOT` points to a separately installed GoogleTest distribution containing `include/` and `lib/`. CMake is the authoritative turnkey route because it resolves GoogleTest automatically.

## Layout

- `Unit/CompileTimeTests.cpp`: compile-time traits, API expressions, and constexpr null-state checks.
- `Unit/ScopeTests.cpp`: unique ownership, move, reset, release, destruction, alignment, and conversion.
- `Unit/RefTests.cpp`: strong ownership, reference counts, aliasing, conversions, release, and exception safety.
- `Unit/WeakRefTests.cpp`: weak ownership, locking, expiration, and conversions.
- `Unit/CastUtilityTests.cpp`: cast helpers, `UnsafeRef`, comparisons, hashing, and stream output.
- `CompileFail/`: individual translation units expected to be rejected.
- `Scripts/RunCompileFailTests.py`: negative compilation runner.

See [TESTING_PLAN.md](TESTING_PLAN.md) and [DESIGN_DECISIONS.md](DESIGN_DECISIONS.md).
