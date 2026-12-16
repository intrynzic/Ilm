#include <Ilm/Ilm.hpp>
#include <concepts>
#include <type_traits>
#include <utility>


namespace
{
    using ilm::Ref;
    using ilm::Scope;
    using ilm::WeakRef;

    struct Base {};
    struct Derived : Base {};

    static_assert(!std::is_copy_constructible_v<Scope<int>>);
    static_assert(!std::is_copy_assignable_v<Scope<int>>);
    static_assert(std::is_move_constructible_v<Scope<int>>);
    static_assert(std::is_move_assignable_v<Scope<int>>);
    static_assert(std::is_nothrow_move_constructible_v<Scope<int>>);
    static_assert(std::is_nothrow_move_assignable_v<Scope<int>>);
    static_assert(std::is_copy_constructible_v<Ref<int>>);
    static_assert(std::is_copy_assignable_v<Ref<int>>);
    static_assert(std::is_move_constructible_v<Ref<int>>);
    static_assert(std::is_move_assignable_v<Ref<int>>);
    static_assert(std::is_nothrow_move_constructible_v<Ref<int>>);
    static_assert(std::is_nothrow_move_assignable_v<Ref<int>>);
    static_assert(std::is_copy_constructible_v<WeakRef<int>>);
    static_assert(std::is_copy_assignable_v<WeakRef<int>>);
    static_assert(std::is_move_constructible_v<WeakRef<int>>);
    static_assert(std::is_move_assignable_v<WeakRef<int>>);
    static_assert(std::is_constructible_v<Scope<Base>, Derived*>);
    static_assert(std::is_constructible_v<Scope<Base>, Scope<Derived>&&>);
    static_assert(!std::is_constructible_v<Scope<Derived>, Base*>);
    static_assert(std::is_constructible_v<Ref<Base>, const Ref<Derived>&>);
    static_assert(std::is_constructible_v<Ref<const int>, const Ref<int>&>);
    static_assert(std::is_constructible_v<Ref<const Base>, const Ref<Base>&>);
    static_assert(!std::is_constructible_v<Ref<Derived>, const Ref<Base>&>);
    static_assert(std::is_constructible_v<WeakRef<Base>, const Ref<Derived>&>);
    static_assert(std::is_constructible_v<WeakRef<const int>, const Ref<int>&>);
    static_assert(std::is_constructible_v<WeakRef<const Base>, const Ref<Base>&>);
    static_assert(requires(Scope<int>& p) { p.Raw(); p.Valid(); p.Release(); p.Reset(); });
    static_assert(requires(Ref<int>& p) { p.Raw(); p.Valid(); p.RefCount(); p.Unique(); p.Release(); p.Reset(); });
    static_assert(requires(WeakRef<int>& p) { p.Raw(); p.RefCount(); p.Expired(); p.Lock(); p.Reset(); });
    constexpr bool ScopeNullState() { Scope<int> a; Scope<int> b(std::move(a)); return !a && !b; }
    constexpr bool RefNullState() { Ref<int> a; Ref<int> b(nullptr); a.Reset(); return !a && !b && a.RefCount() == 0; }
    constexpr bool WeakNullState() { WeakRef<int> a; WeakRef<int> b(nullptr); a.Reset(); return a.Expired() && b.Expired() && !static_cast<bool>(a) && !a.Lock(); }
    static_assert(ScopeNullState());
    static_assert(RefNullState());
    static_assert(WeakNullState());
    static_assert(std::same_as<decltype(std::declval<Scope<int>&>().Raw()), int*>);
    static_assert(std::same_as<decltype(std::declval<const Ref<int>&>().Raw()), int*>);
    static_assert(noexcept(std::declval<Scope<int>&>().Reset()));
    static_assert(noexcept(std::declval<Ref<int>&>().Reset()));
    static_assert(noexcept(std::declval<WeakRef<int>&>().Reset()));
}
