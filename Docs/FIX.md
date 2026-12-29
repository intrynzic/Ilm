### Known `intr` gaps (not covered by passing tests)

These are defects or missing features. Add tests together with the fix.

- **Mismatched CRTP argument compiles.** `struct B : intr::RefCounted<A>` passes `IntrusivelyCountable`, and the last release deletes a `B` as an `A` (ASan: `new-delete-type-mismatch`). Possible fix: also require `std::derived_from<T, typename T::RefCountedType>` in the concept. This would still not catch every sibling misuse through a shared base.
- **`intr::Ref<const T>` does not compile**, because `AddRef` and `Release` are non-const. Possible fix: make both `const` and the count `mutable`.
- **No comparison, `std::hash` or stream support** for `intr::Ref`.
- **No weak references, aliasing constructors or `*RefCast` helpers.**
- The `ilm` module build does not exercise `intr`.
