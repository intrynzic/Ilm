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


// intr namespace
namespace
{
    namespace intr = ilm::intr;

    struct Counted final : intr::RefCounted<Counted>
    {
    };

    struct CountedBase : intr::RefCounted<CountedBase>
    {
        virtual ~CountedBase() = default;
    };

    struct CountedDerived final : CountedBase
    {
    };

    struct SelfReferential final : intr::RefCounted<SelfReferential>
    {
        // Ref must accept an incomplete type here.
        intr::Ref<SelfReferential> Next;
    };

    // Concept checks
    static_assert(ilm::detail::IntrusivelyCountable<Counted>);
    static_assert(ilm::detail::IntrusivelyCountable<const Counted>);
    static_assert(ilm::detail::IntrusivelyCountable<CountedDerived>);
    static_assert(!ilm::detail::IntrusivelyCountable<int>);
    static_assert(!ilm::detail::IntrusivelyCountable<Base>);

    // intr::Ref
    static_assert(sizeof(intr::Ref<Counted>) == sizeof(void*));
    static_assert(!std::is_polymorphic_v<Counted>);
    static_assert(!std::is_destructible_v<intr::RefCounted<Counted>>);
    static_assert(std::is_constructible_v<intr::Ref<CountedBase>, const intr::Ref<CountedDerived>&>);
    static_assert(!std::is_constructible_v<intr::Ref<CountedDerived>, const intr::Ref<CountedBase>&>);
    static_assert(!std::is_constructible_v<Ref<Counted>, const intr::Ref<Counted>&>);
    static_assert(!std::is_constructible_v<intr::Ref<Counted>, const Ref<Counted>&>);
    static_assert(!std::is_constructible_v<intr::Ref<Counted>, Counted*, const intr::Ref<Counted>&>);  // No aliasing!
    static_assert(!std::is_constructible_v<intr::Ref<Counted>, Counted*, intr::Ref<Counted>&&>);
    static_assert(!std::is_copy_constructible_v<Counted>);
    static_assert(!std::is_copy_assignable_v<Counted>);
    static_assert(std::is_nothrow_copy_constructible_v<intr::Ref<Counted>>);
    static_assert(std::is_nothrow_move_constructible_v<intr::Ref<Counted>>);
    static_assert(std::is_nothrow_move_assignable_v<intr::Ref<Counted>>);
    static_assert(!std::is_convertible_v<Counted*, intr::Ref<Counted>>);
    static_assert(requires(intr::Ref<int>& p) {
        p.Raw();
        p.Valid();
        p.RefCount();
        p.Unique();
        p.Reset();
    });
    static_assert(std::same_as<decltype(std::declval<intr::Ref<Counted>&>().Raw()), Counted*>);
    static_assert(std::same_as<decltype(*std::declval<intr::Ref<Counted>&>()), Counted&>);
    static_assert(noexcept(std::declval<intr::Ref<Counted>&>().Reset(std::declval<Counted*>())));
    static_assert(noexcept(std::declval<intr::Ref<Counted>&>().Reset()));
    static_assert( // intr::Ref null state
        []() consteval -> bool
        {
            intr::Ref<Counted> a;
            intr::Ref<Counted> b(nullptr);
            a.Reset();
            return !a && !b && a.RefCount() == 0;
        }()
    );

    // Create functions
    static_assert(!noexcept(intr::CreateRef<Counted>()));

    // AutoRef
    static_assert(std::same_as<ilm::AutoRef<Counted>, intr::Ref<Counted>>);
    static_assert(std::same_as<ilm::AutoRef<CountedDerived>, intr::Ref<CountedDerived>>);
    static_assert(std::same_as<ilm::AutoRef<int>, ilm::Ref<int>>);
}  // namespace
