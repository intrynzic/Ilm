# Ilm Correctness Report

Claude · 25 December 2026 · commit `ede7137`

## Verdict

Ilm is in much better shape than at `1a559ce`. Six of the seven earlier bugs are fixed, `CreateRef` now makes one allocation, and there is CI. It is not fully correct yet: **converting a `WeakRef` across a virtual base after the object has died is undefined behaviour**, and `Scope` with a function-pointer deleter can call a null pointer. Both were already there at `1a559ce`. My last report missed them, so its claim that the `Ref`/`WeakRef` core was correct was too strong.

## What was run

| Check | Result |
| --- | --- |
| 51 unit tests, GCC 14 and Clang 18 (`-O2`) | All pass |
| Unit tests under ASan + UBSan (Clang 18) | All pass |
| Unit tests under TSan (Clang 18) | All pass, about 19 s in total |
| Compile-fail tests, GCC 14 and Clang 18 | All 6 rejected. Under GCC, each for the intended reason |
| CMake Release build (Clang 18) and `ctest` | Pass, with module scanning switched off because the local scan tool was missing |
| Install, then `find_package` from a consumer (GCC 14) | Works |
| GitHub Actions on `ede7137` | Reported success |
| Custom probes written to break the library | Findings below |

Not tested locally: MSVC, clang-cl and the module build. I did not review the benchmark code or results.

## Status of the earlier bugs

| Earlier finding | Now |
| --- | --- |
| 1. `Scope` with a custom deleter was copyable | Fixed |
| 2. `UnsafeRef::Valid()` did not compile | Fixed (removed) |
| 3. `operator<<` read `Ref<char>` as a C string | Fixed, and `Scope` streaming and hashing now cover custom deleters |
| 4. `DynamicRefCast` failure was inconsistent | Fixed |
| 5. Constraints accepted const and private-base conversions | Fixed for `Ref` and `WeakRef` conversions |
| 6. `Reset(T*)` was `noexcept` but allocates | Fixed |
| 7. `WeakRef` identity is the raw address | **Still open** |

## Confirmed bugs

### A. Expired `WeakRef` conversion to a virtual base (high)

`WeaklyConstructFrom` runs `static_cast<T*>(ptr.m_Ptr)` without checking that the object is alive. Converting to a virtual base has to read the object’s vtable pointer.

```cpp
struct V { virtual ~V() = default; };
struct D : virtual V {};

ilm::WeakRef<D> w;
{ ilm::Ref<D> r(new D); w = r; }
ilm::WeakRef<V> b = w;   // reads a destroyed object
```

Sanitizers report a heap-use-after-free or an invalid virtual-base cast. With `CreateRef` the memory is still allocated but the object is destroyed, so it is still undefined and ASan alone may not see it. An unsanitized `-O2` GCC build happened to survive, which makes this easy to miss.

The fix is to hold a strong reference while converting, as `std::weak_ptr` effectively does:

```cpp
m_Block = ptr.m_Block;
IncWeakRefImpl();
m_Ptr = nullptr;
if (m_Block && m_Block->TryIncRef())
{
    m_Ptr = static_cast<T*>(ptr.m_Ptr);
    m_Block->DecRef();
}
```

I applied this to a scratch copy and the probe was clean on both compilers, for both ways of creating the `Ref`. The converting **move** constructor goes through `MoveConstructFrom`, which has the same cast, so it needs the same guard for `WeakRef` sources.

### B. Function-pointer deleters can be null (medium)

```cpp
ilm::Scope<int, void(*)(int*)> s(new int(1));   // compiles without warning
```

The deleter is value-initialised to null, and the destructor calls it. ASan reports a SEGV in `~Scope`. `std::unique_ptr` rejects this at compile time. Constrain `Scope()`, `Scope(std::nullptr_t)` and the one-argument pointer constructors with `std::is_default_constructible_v<D> && !std::is_pointer_v<D>`.

### C. `WeakRef` compares equal to unrelated objects (low to medium)

After an object dies and its address is reused, the expired `WeakRef` compares equal to the new `Ref`. The probe hit this on the first iteration. Hashing has the same problem, so `WeakRef` is unsafe as a map or set key. Compare and hash by control block, or remove these operators for `WeakRef`.

## Potentially bad

- **Traits that say yes, then fail hard.** `is_constructible` is true for all of these, though some or all uses cannot compile: the aliasing constructor with `const int*` or `float*` into `Ref<int>`; `Scope<B>` from `D*` or `Scope<D>` without a virtual destructor; `Ref<void>` from `int*`. Move these checks from `static_assert` and `static_cast` into `requires` clauses.
- **Unconstrained aliasing constructors.** `Ref(T2*, const Ref<T3>&)` will also collide with a future `Ref(T2*, Deleter)`.
- **`Ref<int>` converts to `Ref<void>`** implicitly. This is safe with the type-erased block, but `Ref<void>(new int)` still fails. Decide what `Ref<void>` should support and document it.
- **`CreateRef` memory lifetime.** The object is destroyed with the last `Ref`, but its storage now stays allocated until the last `WeakRef` goes. This is the normal single-allocation trade-off and matters for large objects.
- **GCC `-Wextra` warnings reach user code** from the `Ref` and `WeakRef` copy constructors. Initialise `RefBase` explicitly.
- **Language standard mismatch.** The README says C++20 is the minimum, and a header syntax check passed under C++20, but the `ilm` CMake target requires `cxx_std_23`.
- **Smaller points.** `GetWeaks()` reads two atomics separately, so treat it as diagnostic only. `WeakRef::Unique()` reads oddly. `Scope(Scope&) = delete` should take `const Scope&` by convention. The test name `DynamicFailureIsNullAliasingOwner` describes the old behaviour.

## What looks correct

- The strong and weak count protocol, the `TryIncRef` loop and the memory orderings.
- `CreateRef` makes exactly one allocation and `Ref(new T)` makes two.
- `CreateRef<const T>` works.
- Failed dynamic casts leave the source untouched.
- Const-removing conversions are now rejected cleanly.

## Improvements, in order

1. Fix A and B, each with a regression test.
2. Add a virtual-inheritance case to the unit tests. The sanitizer jobs can only catch what the tests exercise.
3. Decide `WeakRef` identity (C).
4. Turn the hard errors into constraints and add matching `static_assert(!std::is_constructible_v<...>)` checks.
5. Make the compile-fail runner check for an expected diagnostic, so a typo cannot count as a pass.

## Future considerations

- Custom-deleter constructors for `Ref`. The control block already supports them.
- Array support for `Scope` and `Ref`.
- An `enable_shared_from_this` equivalent.
- Atomic `Ref` operations.
- An intrusive variant, profiled against the current one.
- Skipping the final weak decrement when `m_Weaks` is already 1.
