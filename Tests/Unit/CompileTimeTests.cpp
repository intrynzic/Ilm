#include <Ilm/Ilm.hpp>
#include <concepts>
#include <type_traits>
#include <utility>


namespace
{
    using ilm::CreateRef;
    using ilm::CreateScope;
    using ilm::Ref;
    using ilm::Scope;
    using ilm::WeakRef;

    struct Base
    {
    };

    struct Derived : Base
    {
    };

    struct Priv : private Base
    {
    };

    // Scope
    static_assert(std::is_constructible_v<Scope<Base>, Derived*>);
    static_assert(std::is_constructible_v<Scope<Base>, Scope<Derived>&&>);
    static_assert(!std::is_constructible_v<Scope<Derived>, Base*>);
    static_assert(!std::is_copy_constructible_v<Scope<int>>);
    static_assert(!std::is_copy_assignable_v<Scope<int>>);
    static_assert(std::is_move_constructible_v<Scope<int>>);
    static_assert(std::is_move_assignable_v<Scope<int>>);
    static_assert(std::is_nothrow_move_constructible_v<Scope<int>>);
    static_assert(std::is_nothrow_move_assignable_v<Scope<int>>);
    static_assert(requires(Scope<int>& p) {
        p.Raw();
        p.Valid();
        p.Release();
        p.Reset();
    });
    static_assert(std::same_as<decltype(std::declval<Scope<int>&>().Raw()), int*>);
    static_assert(noexcept(std::declval<Scope<int>&>().Reset(std::declval<int*>())));
    static_assert(noexcept(std::declval<Scope<int>&>().Reset()));
    static_assert( // Scope null state
        []() consteval -> bool
        {
            Scope<int> a;
            Scope<int> b(std::move(a));
            return !a && !b;
        }()
    );

    // Ref
    static_assert(std::is_constructible_v<Ref<Base>, const Ref<Derived>&>);
    static_assert(std::is_constructible_v<Ref<const int>, const Ref<int>&>);
    static_assert(std::is_constructible_v<Ref<const Base>, const Ref<Base>&>);
    static_assert(!std::is_constructible_v<Ref<Derived>, const Ref<Base>&>);
    static_assert(std::is_copy_constructible_v<Ref<int>>);
    static_assert(std::is_copy_assignable_v<Ref<int>>);
    static_assert(std::is_move_constructible_v<Ref<int>>);
    static_assert(std::is_move_assignable_v<Ref<int>>);
    static_assert(std::is_nothrow_move_constructible_v<Ref<int>>);
    static_assert(std::is_nothrow_move_assignable_v<Ref<int>>);
    static_assert(!std::is_convertible_v<Ref<const Base>, Ref<Base>>);
    static_assert(!std::is_convertible_v<Ref<Priv>, Ref<Base>>);
    static_assert(std::is_convertible_v<Ref<Base>, Ref<const Base>>);
    static_assert(std::is_convertible_v<Ref<int>, Ref<const int>>);
    static_assert(requires(Ref<int>& p) {
        p.Raw();
        p.Valid();
        p.RefCount();
        p.Unique();
        p.Reset();
    });
    static_assert(std::same_as<decltype(std::declval<const Ref<int>&>().Raw()), int*>);
    static_assert(!noexcept(std::declval<Ref<int>&>().Reset(std::declval<int*>())));
    static_assert(noexcept(std::declval<Ref<int>&>().Reset()));
    static_assert( // Ref null state
        []() consteval -> bool
        {
            Ref<int> a;
            Ref<int> b(nullptr);
            a.Reset();
            return !a && !b && a.RefCount() == 0;
        }()
    );

    // WeakRef
    static_assert(std::is_constructible_v<WeakRef<Base>, const Ref<Derived>&>);
    static_assert(std::is_constructible_v<WeakRef<const int>, const Ref<int>&>);
    static_assert(std::is_constructible_v<WeakRef<const Base>, const Ref<Base>&>);
    static_assert(std::is_copy_constructible_v<WeakRef<int>>);
    static_assert(std::is_copy_assignable_v<WeakRef<int>>);
    static_assert(std::is_move_constructible_v<WeakRef<int>>);
    static_assert(std::is_move_assignable_v<WeakRef<int>>);
    static_assert(!std::is_convertible_v<WeakRef<const Base>, WeakRef<Base>>);
    static_assert(requires(WeakRef<int>& p) {
        p.Raw();
        p.RefCount();
        p.Expired();
        p.Lock();
        p.Reset();
    });
    static_assert(noexcept(std::declval<WeakRef<int>&>().Reset()));
    static_assert( // WeakRef null state
        []() consteval -> bool
        {
            WeakRef<int> a;
            WeakRef<int> b(nullptr);
            a.Reset();
            return a.Expired() && b.Expired() && !static_cast<bool>(a) && !a.Lock();
        }()
    );

    // Create functions & RAII
    static_assert(!noexcept(CreateScope<int>(1)));
    static_assert(!noexcept(CreateRef<int>(1)));
}  // namespace
