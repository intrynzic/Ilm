# Ilm Correctness Report

**Commit reviewed:** `1a559ce` (2026-12-19)
**Environment:** GCC 13.3, Linux. Not tested: clang, MSVC, the module build, examples, the compile-fail runner, benchmarks.

## Verdict

The `Ref`/`WeakRef` core is correct. The counting protocol, memory orderings and type-erased deleter held up under review and testing. `Scope` with a custom deleter, `UnsafeRef`, stream output and `DynamicRefCast` have real bugs, and the test suite doesn't catch any of them.

## What was run

- **ASan + UBSan:** all 51 unit tests pass.
- **TSan:** the concurrency tests and WeakRef tests pass with zero warnings. `StrongAndWeakReleasedOnDifferentThreadsFreesBlockOnce` takes about 20 s under TSan, so lower its iteration count in sanitizer CI.
- **Custom probes:** written to break the library, each checked against the actual compiler or sanitizer output.

## Confirmed bugs

### 1. `Scope<T, CustomD>` is copyable, causing a double free (high)

Inside the class, `Scope<T>` means `Scope<T, DefaultDelete<T>>`, not the current instantiation. For a custom deleter, the "move constructor", "move assignment", deleted copy and `Swap(Scope<T>&)` therefore all take a different type, and the compiler generates a working implicit copy. ASan reported a heap-use-after-free on `Scope<Foo,CD> b = a;`. `a.Swap(b)` doesn't compile at all.

Fix by using the injected class name:

```cpp
Scope(Scope&& s) noexcept ...;
Scope& operator=(Scope&& s) noexcept ...;
Scope(const Scope&)            = delete;
Scope& operator=(const Scope&) = delete;
void Swap(Scope& s) noexcept ...;
```

### 2. `UnsafeRef::Valid()` and `operator bool` cannot compile (medium)

They call `this->Raw()`, which doesn't exist on `UnsafeRef` or `RefBase`. The error only appears on first use. Use `this->GetRaw()`.

`UnsafeRef` is also not copyable or movable, because it inherits the deleted base copy. Only prvalues such as `UnsafeRefCast(r)` work. That may be intended, but `Swap` suggests otherwise.

### 3. `operator<<` on `Ref<char>` / `Ref<unsigned char>` reads the buffer as a C string (medium)

ASan reported a stack-buffer-overflow in `strlen`. Stream `static_cast<const void*>(ptr.Raw())` instead. `Scope`'s `operator<<` and `std::hash` also only match the default deleter.

### 4. `DynamicRefCast` is inconsistent (medium)

On failure, the copy overload returns a handle with a null pointer that still owns the object: `Valid()==false`, `RefCount()==2`, and the original's `Unique()` becomes false. The move overload returns a truly empty `Ref`. `std::dynamic_pointer_cast` returns empty in both cases.

The test `DynamicFailureIsNullAliasingOwner` currently locks the odd behaviour in. Return `nullptr` on failure in the copy overload too.

### 5. Conversion constraints accept invalid conversions (medium)

`DerivedFrom` uses `std::is_base_of`, which ignores cv-qualifiers and access. `is_convertible_v` therefore reports true for:

- `Ref<const Foo>` → `Ref<Foo>`
- `WeakRef<const Foo>` → `WeakRef<Foo>`
- `Ref<PrivateDerived>` → `Ref<Base>`

The compiler does reject them, but only with a hard error from inside the header (`static_cast ... casts away qualifiers`), not a clean constraint failure. This breaks SFINAE and overload resolution for generic code.

Constrain the converting constructors and assignments with `requires std::convertible_to<T2*, T*>`. That replaces both `DerivedFrom` and `AddsConst` there.

### 6. `Reset(T*)` is `noexcept` but allocates (medium)

With a failing `operator new` injected, the constructor path behaves correctly: `bad_alloc` propagates and the object is deleted exactly once. But `Reset(ptr)` is `noexcept`, so the same failure calls `std::terminate`. Drop `noexcept` from the pointer overloads of `Reset`, or document it.

### 7. `WeakRef` identity is the raw address (low to medium)

After the object dies and a new one reuses its address, `expiredWeak == newRef` returned `true` in the probe. The same applies to hashing. `std::weak_ptr` avoids this with `owner_before`, which orders by control block. Consider owner-based comparison for `WeakRef`, or removing its `==`, `<=>` and `hash`.

## Confirmed correct

- Strong and weak count protocol: strong owners collectively hold one weak count, and the block is freed exactly once.
- `TryIncRef` CAS loop, so `Lock()` cannot resurrect an object.
- Memory orders (relaxed increments, `acq_rel` decrements) match standard practice.
- Block allocation failure releases the object through the deleter.
- Deletion through the real allocated type: non-virtual bases, multiple inheritance, aliasing and null aliasing all work.
- Copy-and-swap assignment is safe against self-assignment.
- Handles are 16 bytes and `Scope<T>` is 8 bytes (`[[no_unique_address]]` works).
- Constexpr default/null operations evaluate at compile time.

## Potentially bad or worth deciding

- **`-Wextra` warnings leak into user code:** "base class should be explicitly initialized in the copy constructor" fires at the `Ref` and `WeakRef` copy constructors. Add a protected `RefBase` constructor and call it.
- **Unconstrained aliasing constructors:** `Ref(T2*, const Ref<T3>&)` matches any two arguments and will collide with a future `Ref(T2*, D deleter)`. Constrain `T3` with `RefLike`, or use a tag type.
- **`Ref<void>`:** `is_constructible<Ref<void>, int*>` is true, but construction fails with a `static_assert`. There is no `Ref<int>` → `Ref<void>` conversion, although the type-erased block now makes that safe.
- **`GetWeaks()`:** reads two atomics in unspecified order, and during the final release strongs is 0 before the collective weak is dropped. It is approximate, so label it diagnostic-only.
- **`WeakRef::Unique()`:** returns `RefCount()==1`, which reads oddly for a weak handle.
- **Counters:** `uint32_t` with no overflow guard, the same as libstdc++.
- **Policy difference:** `Scope<Base>` from a derived type needs a virtual destructor, while `Ref<Base>` does not. That is now sound, but document it.
- **Repo:**
  - No `.github`, so no CI yet.
  - The googletest submodule isn't populated in a plain clone.
  - The README says `Ref` is intrusive (it isn't).
  - The README lists `UniquePtr`/`SharedPtr`/`WeakPtr` typedefs that don't exist in the header.
  - The README preset name `vs2026` should be checked against `CMakePresets.json`.
  - The header compiles under C++20 as well, so `cxx_std_23` is only needed for the module.

## Improvements and future work

1. **Single allocation:** a `make_shared`-style `ControlBlock` with inline storage for `CreateRef`. This halves allocations.
2. **Skip the final weak RMW:** in `DecRef`, if `m_Weaks` is 1 on an acquire load, skip the `fetch_sub`, as libstdc++ and libc++ do.
3. **Intrusive variant:** a `RefCounted<T>` base with `IntrusiveRef<T>`, profiled against the current version.
4. **Missing features:**
   - Custom-deleter constructors for `Ref`
   - `Ref<T[]>` / `Scope<T[]>` (`delete[]`)
   - An `enable_shared_from_this` equivalent
   - Atomic `Ref` operations
5. **Tests:**
   - Add regression tests for bugs 1 to 7: copy of `Scope<T,CD>`, `UnsafeRef::Valid`, `Ref<char>` streaming, failed `DynamicRefCast`, `is_convertible` checks, weak ABA.
   - Run ASan/UBSan and TSan in CI on pull requests.
   - Add a clang and MSVC matrix.
