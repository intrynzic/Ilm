# Ilm Unit Testing Plan

## Goals

Validate the public behaviour of Ilm's C++23 single-header lifetime-management API. The suite targets ownership transfer, destruction, reference-count transitions, weak-reference expiration, conversions, compile-time contracts, and utility operators. It is not a benchmark; performance work remains in `Benchmarks/`.

---

## Test layers

### Compile-time contract tests

Use `static_assert`, type traits, concepts, and `requires` expressions. Compile-time coverage includes:

- `Scope<T>` non-copyability, move construction/assignment, and `noexcept` move guarantees.
- `Ref<T>` and `WeakRef<T>` copy/move properties.
- Derived-to-base and mutable-to-const conversions, plus rejection of invalid reverse conversions.
- Public API expression availability and result types.
- Constant evaluation of supported default/null states and operations.
- `noexcept` only where explicitly promised by the declarations.
- `AutoRef` selection.

Do not assume every function declared `constexpr` is usable with non-null resources in constant evaluation. Allocation, atomics, and type-erased deleters constrain what can be evaluated. The tests exercise the valid constexpr subset rather than asserting impossible behaviour.

### Runtime unit tests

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

#### intr::Ref and intr::RefCounted

- Empty-handle safety (copy, move, reset, `RefCount`, `Unique`).
- Factory and raw-pointer construction sharing one intrusive count.
- Copy/move/assignment/self-assignment, reset and swap.
- Exactly-once destruction, including derived-to-base with multiple inheritance.
- Over-aligned objects and throwing constructors.
- Concurrent copies with the final release on a worker thread (meaningful under TSan).

#### UnsafeRef and casts

- `UnsafeRefCast` non-owning view semantics.
- Manual strong/weak increments and decrements.
- Static, dynamic, reinterpret, and const casts.
- Dynamic-cast failure and move overload behaviour.

#### Utilities

- Equality and three-way comparisons among handles and against raw pointers/null.
- `std::hash` specializations.
- Stream insertion.

### Compile-fail tests

Each negative case is a separate translation unit. The initial cases reject:

- Copy construction of `Scope`.
- Array creation through `CreateRef`.
- Invalid base-to-derived `Ref` construction.
- Assignment of a `Ref` into `UnsafeRef`.
- Dereferencing `Ref<void>`.
- `intr::CreateRef` with a type that is not intrusively-countable.
- A non-`final` counted type without a virtual destructor.
- Invalid base-to-derived `intr::Ref` conversion.
- Implicit raw-pointer to `intr::Ref` conversion.
- Deleting a counted object through `RefCounted<T>*`.

The runner currently checks only whether compilation fails. This can misclassify unrelated compiler errors as expected rejection, so each source must remain minimal and the positive unit-test target must compile first. A future refinement should match diagnostic fragments per compiler.

### Sanitizers

ASan detects use-after-free, double-free, and out-of-bounds errors. UBSan detects selected undefined-behaviour classes. They supplement explicit lifetime counters. TSan is separate and should be added with real concurrency tests, not merely because the implementation contains atomics.

---

## Coverage matrix

| Area | Compile-time | Runtime | Compile-fail |
| --- | ---: | ---: | ---: |
| Scope | Yes | Yes | Yes |
| Ref | Yes | Yes | Yes |
| WeakRef | Yes | Yes | - |
| UnsafeRef | API/type checks | Yes | Yes |
| intr::Ref / RefCounted | Yes | Yes | Yes |
| Cast helpers | Conversion checks | Yes | Invalid conversion |
| Factories | - | Yes | Array rejection |
| Comparisons | Expression checks | Yes | - |
| Hashing/streaming | - | Yes | - |
| Exception behaviour | - | Yes | - |

---

## Lifetime instrumentation

`Unit/TestSupport.hpp` supplies:

- `Lifetime`, with atomic construction, destruction, and alive counters.
- Polymorphic `Base`, `Derived`, and `Other` types for RTTI and conversion checks.
- An over-aligned type, a throwing constructor, and a non-default-constructible type.

Reset counters before each scenario and assert exact destruction counts. Avoid sharing mutable counters between concurrently executing tests. GoogleTest runs serially unless parallel execution is explicitly introduced.

---

## Semantics exposed by the current implementation

The tests intentionally record the following current behaviours. These should be reviewed as API design decisions rather than assumed to be ideal:

- `WeakRef::Raw()` exposes its stored pointer. After expiration, callers must not dereference it. `Lock()` is the safe access path and returns an empty `Ref` when expired.
- `UnsafeRef` does not automatically increment/decrement ownership. Its manual operations are intentionally unsafe and tests constrain their use to controlled scenarios.
- Array types are explicitly unsupported by `CreateScope` and `CreateRef`.

If the intended API contract differs, update implementation and tests together. The test suite must not silently redefine the library's semantics.
