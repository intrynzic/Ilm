# Ilm Unit Testing Plan

## 1. Goals

Validate the public behaviour of Ilm's C++23 single-header lifetime-management API. The suite targets ownership transfer, destruction, reference-count transitions, weak-reference expiration, conversions, compile-time contracts, and utility operators. It is not a benchmark; performance work remains in `Benchmarks/`.

---

## 2. Test layers

### 2.1 Compile-time contract tests

Use `static_assert`, type traits, concepts, and `requires` expressions. Compile-time coverage includes:

- `Scope<T>` non-copyability, move construction/assignment, and `noexcept` move guarantees.
- `Ref<T>` and `WeakRef<T>` copy/move properties.
- Derived-to-base and mutable-to-const conversions, plus rejection of invalid reverse conversions.
- Public API expression availability and result types.
- Constant evaluation of supported default/null states and operations.
- `noexcept` only where explicitly promised by the declarations.

Do not assume every function declared `constexpr` is usable with non-null resources in constant evaluation. Allocation, atomics, and type-erased deleters constrain what can be evaluated. The tests exercise the valid constexpr subset rather than asserting impossible behaviour.

### 2.2 Runtime unit tests

GoogleTest tests observable behaviour and uses lifetime counters instead of inspecting private implementation layout.

#### Scope

- Default/null/raw/factory construction and validity.
- Exactly-once destruction.
- Move construction/assignment and derived-to-base transfer, including preservation of the derived deleter.
- Reset, swap, release, and null assignment.
- Dereference and arrow operators.
- Constructor forwarding, over-aligned allocation, and `GetScopeBaseTypePtr`.

#### Ref

- Default/null/raw/factory construction.
- Copy/move reference-count transitions.
- Copy/move assignment and releasing previous owners.
- Reset, null assignment, uniqueness, and last-owner destruction.
- Aliasing constructors, including empty-owner aliasing, null aliases, and move aliasing.
- Derived-to-base and mutable-to-const conversions.
- `GetRefBaseTypePtr`.
- Constructor exceptions do not leak.

#### WeakRef

- Default/null construction.
- Construction from `Ref`, weak copy/move.
- Lock while alive and lock after expiration; boolean conversion reflects lockability.
- Expiration after the final strong reference is released.
- Assignment, reset, derived conversion, and const conversion.
- Control-block metadata lifetime while weak handles remain.

#### UnsafeRef and casts

- `UnsafeRefCast` non-owning view semantics.
- Manual strong/weak increments and decrements.
- Static, dynamic, reinterpret, and const casts.
- Dynamic-cast failure and move overload behaviour.

#### Utilities

- Equality and three-way comparisons among handles and against raw pointers/null.
- `std::hash` specializations.
- Stream insertion.

### 2.3 Compile-fail tests

Each negative case is a separate translation unit. The initial cases reject:

- Copy construction of `Scope`.
- Array creation through `CreateRef`.
- Invalid base-to-derived `Ref` construction.
- Assignment of a `Ref` into `UnsafeRef`.
- Dereferencing `Ref<void>`.

The runner currently checks only whether compilation fails. This can misclassify unrelated compiler errors as expected rejection, so each source must remain minimal and the positive unit-test target must compile first. A future refinement should match diagnostic fragments per compiler.

### 2.4. Sanitizers

ASan detects use-after-free, double-free, and out-of-bounds errors. UBSan detects selected undefined-behaviour classes. They supplement explicit lifetime counters. TSan is separate and should be added with real concurrency tests, not merely because the implementation contains atomics.

---

## 3. Coverage matrix

| Area | Compile-time | Runtime | Compile-fail |
| --- | ---: | ---: | ---: |
| Scope | Yes | Yes | Yes |
| Ref | Yes | Yes | Yes |
| WeakRef | Yes | Yes | - |
| UnsafeRef | API/type checks | Yes | Yes |
| Cast helpers | Conversion checks | Yes | Invalid conversion |
| Factories | - | Yes | Array rejection |
| Comparisons | Expression checks | Yes | - |
| Hashing/streaming | - | Yes | - |
| Exception behaviour | - | Yes | - |

## 4. Lifetime instrumentation

`Unit/TestSupport.hpp` supplies:

- `Lifetime`, with atomic construction, destruction, and alive counters.
- Polymorphic `Base`, `Derived`, and `Other` types for RTTI and conversion checks.
- An over-aligned type, a throwing constructor, and a non-default-constructible type.

Reset counters before each scenario and assert exact destruction counts. Avoid sharing mutable counters between concurrently executing tests. GoogleTest runs serially unless parallel execution is explicitly introduced.

## 5. CI strategy

Run on every pull request targeting `master` and every push to `master`:

| OS | Compiler | Configuration |
| --- | --- | --- |
| Ubuntu 24.04 | GCC 15 | Debug |
| Ubuntu 24.04 | Clang 21 | Debug |
| Ubuntu 24.04 | GCC 15 | Release |
| Windows 2025 | MSVC | Debug |
| Windows 2025 | MSVC | Release |

Run ASan + UBSan as a separate Ubuntu/Clang Debug job. ThreadSanitizer is a separate future job because it is incompatible with ASan and requires dedicated concurrency tests.

## 6. Planned extensions

1. Concurrent independent `Ref` copies and `WeakRef::Lock` stress tests, with ThreadSanitizer.
2. High-iteration randomized state-machine tests for strong/weak count transitions.
3. Module-interface compilation tests for `Ilm.ixx` and `ILM_BUILD_MODULE`.
4. More aliasing/cast cases, including multiple inheritance and null alias pointers.
5. Additional compiler versions and standard-library implementations.
6. Allocation-failure injection if allocator customization is introduced.

---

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
