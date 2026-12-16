# Ilm Unit Testing Plan

## 1. Goals

Validate the public behaviour of Ilm's C++26 single-header lifetime-management API. The suite targets ownership transfer, destruction, reference-count transitions, weak-reference expiration, conversions, compile-time contracts, and utility operators. It is not a benchmark; performance work remains in `Benchmarks/`.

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

**Scope**
- Default/null/raw/factory construction and validity.
- Exactly-once destruction.
- Move construction/assignment and derived-to-base transfer, including preservation of the derived deleter.
- Reset, swap, release, and null assignment.
- Dereference and arrow operators.
- Constructor forwarding, over-aligned allocation, and `GetScopeBaseTypePtr`.

**Ref**
- Default/null/raw/factory construction.
- Copy/move reference-count transitions.
- Copy/move assignment and releasing previous owners.
- Reset, null assignment, uniqueness, and last-owner destruction.
- Aliasing constructors, including empty-owner aliasing, null aliases, and move aliasing.
- Derived-to-base and mutable-to-const conversions.
- `GetRefBaseTypePtr`.
- Constructor exceptions do not leak.

**WeakRef**
- Default/null construction.
- Construction from `Ref`, weak copy/move.
- Lock while alive and lock after expiration; boolean conversion reflects lockability.
- Expiration after the final strong reference is released.
- Assignment, reset, derived conversion, and const conversion.
- Control-block metadata lifetime while weak handles remain.

**UnsafeRef and casts**
- `UnsafeRefCast` non-owning view semantics.
- Manual strong/weak increments and decrements.
- Static, dynamic, reinterpret, and const casts.
- Dynamic-cast failure and move overload behaviour.

**Utilities**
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

## 3. Coverage matrix

| Area | Compile-time | Runtime | Compile-fail |
|---|---:|---:|---:|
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
|---|---|---|
| Ubuntu 24.04 | GCC 14 | Debug |
| Ubuntu 24.04 | Clang 19 | Debug |
| Ubuntu 24.04 | GCC 14 | Release |
| Windows 2025 | MSVC | Debug |
| Windows 2025 | MSVC | Release |

Run ASan + UBSan as a separate Ubuntu/GCC Debug job. ThreadSanitizer is a separate future job because it is incompatible with ASan and requires dedicated concurrency tests.

CMake/CTest is the cross-platform CI entry point. Premake remains in the repository for the existing developer workflow and IDE integration.

## 6. Planned extensions

1. Concurrent independent `Ref` copies and `WeakRef::Lock` stress tests, with ThreadSanitizer.
2. High-iteration randomized state-machine tests for strong/weak count transitions.
3. Module-interface compilation tests for `Ilm.ixx` and `ILM_BUILD_MODULE`.
4. More aliasing/cast cases, including multiple inheritance and null alias pointers.
5. Additional compiler versions and standard-library implementations.
6. Allocation-failure injection if allocator customization is introduced.
