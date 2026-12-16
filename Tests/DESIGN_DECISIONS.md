# Ilm Test Design Decisions

## 1. Public contract over private layout

Tests include the public header and assert observable behaviour. They do not inspect `RefBase` fields, control-block layout, or atomic memory-order details. Internal refactoring should not require rewriting tests when the public contract remains unchanged.

## 2. GoogleTest for runtime checks

GoogleTest provides named tests, useful diagnostics, CI-friendly exit codes, and future parameterized-test support. CMake FetchContent supplies it without vendoring framework source. CMake 3.31 is required for the C++26 language-standard configuration. Compile-time checks remain `static_assert` expressions because failed compile-time contracts must make the translation unit ill-formed.

## 3. CMake for CI, Premake retained

The project already uses Premake for examples and developer workspace generation. GitHub Actions uses a small CMake entry point and CTest for consistent cross-platform execution. The Premake workspace remains available for the existing developer workflow. Its `Ilm-UnitTests` project is enabled when `GTEST_ROOT` points to a separately installed GoogleTest distribution. CMake is the supported turnkey test build because it resolves GoogleTest automatically.

## 4. Isolated compile-fail cases

Every invalid expression is compiled in its own translation unit. This prevents the first compiler diagnostic from masking later cases. The initial runner checks success/failure only; diagnostic text differs across GCC, Clang, and MSVC, so matching requires compiler-specific expectations.

## 5. Sanitizers

ASan detects use-after-free, double-free, and out-of-bounds errors. UBSan detects selected undefined-behaviour classes. They supplement explicit lifetime counters. TSan is separate and should be added with real concurrency tests, not merely because the implementation contains atomics.

## 6. C++26 compiler policy

The suite requests C++26 and does not silently downgrade. CI should use compiler releases that support the language and library features used by Ilm. The compile-fail script currently uses GCC/Clang `-std=c++2c` syntax and is omitted for MSVC; compile-time positive tests still run on MSVC.

## 7. Semantics exposed by the current implementation

The tests intentionally record the following current behaviours. These should be reviewed as API design decisions rather than assumed to be ideal:

- `WeakRef::operator bool()` is defined as `!Expired()`, matching the conventional smart-handle interpretation that a live weak reference is truthy and an expired one is false.
- `WeakRef::Raw()` exposes its stored pointer. After expiration, callers must not dereference it. `Lock()` is the safe access path and returns an empty `Ref` when expired.
- An aliasing `Ref` can have a null stored pointer while still retaining a strong reference to the owner's control block. The control block therefore needs the original allocation pointer separately from the exposed/aliased pointer.
- An rvalue `DynamicRefCast` that fails leaves the source `Ref` unchanged. Moving ownership into a null alias on failure would lose the only pointer capable of deleting the allocation.
- `Ref::Release()` returns the raw pointer and relinquishes the handle's strong ownership without deleting the object. The caller becomes responsible for deletion.
- `UnsafeRef` does not automatically increment/decrement ownership. Its manual operations are intentionally unsafe and tests constrain their use to controlled scenarios.
- `Scope` and `Ref` preserve the original allocation pointer alongside the exposed pointer. This is necessary when a derived object is viewed through a base subobject, particularly with multiple inheritance.
- Array types are explicitly unsupported by `CreateScope` and `CreateRef`.

If the intended API contract differs, update implementation and tests together. The test suite must not silently redefine the library's semantics.

## 8. Known limitations

- The current suite does not establish thread-safety for concurrent mutation of the same handle object. Atomic reference counts alone do not prove that guarantee.
- Compile-fail tests may pass on unrelated compilation errors; minimal source files and positive-build gating reduce but do not eliminate this risk.
- C++ module import semantics are not tested yet.
- The matrix must be exercised on actual current GCC, Clang, and MSVC releases because C++26 support differs by compiler and standard library.
