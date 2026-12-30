### Known `intr` gaps (not covered by passing tests)

These are defects or missing features. Add tests together with the fix.

- **`intr::Ref<const T>` does not compile**, because `AddRef` and `Release` are non-const. Possible fix: make both `const` and the count `mutable`.
