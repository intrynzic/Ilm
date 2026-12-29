// BuildModule test: names and instantiates the public Ilm API through `import ilm;`
// Performs a coverage test over the public API and fully-instantiates all templates.
import std;
import ilm;


namespace
{
    int g_failures = 0;
    int g_alive    = 0;

    void Check(bool ok, std::source_location at = std::source_location::current())
    {
        if (ok)
            return;

        ++g_failures;
        std::cerr << "FAILED at " << at.file_name() << ':' << at.line() << '\n';
    }

    struct Base
    {
        int value = 1;
        Base() { ++g_alive; }
        virtual ~Base() { --g_alive; }
    };

    struct Derived : Base
    {
    };

    struct Other : Base
    {
    };

    struct CountingDeleter
    {
        int* calls = nullptr;
        void operator()(int* p) const noexcept
        {
            if (calls)
                ++*calls;

            delete p;
        }
    };

    struct Node : ilm::intr::RefCounted<Node>
    {
        int value = 1;
        Node() { ++g_alive; }
        virtual ~Node() { --g_alive; }
    };

    struct NodeChild : Node
    {
    };

    // Covers the `final` branch of the destructor requirement
    struct Leaf final : ilm::intr::RefCounted<Leaf>
    {
        Leaf() { ++g_alive; }
        ~Leaf() { --g_alive; }
    };

    static_assert(!std::is_copy_constructible_v<ilm::Scope<int>>);
    static_assert(!std::is_copy_assignable_v<ilm::Scope<int>>);
    static_assert(!std::is_copy_constructible_v<ilm::Scope<int, CountingDeleter>>);
    static_assert(!std::is_copy_constructible_v<ilm::UnsafeRef<int>>);
    static_assert(!std::is_assignable_v<ilm::UnsafeRef<int>&, const ilm::Ref<int>&>);
    static_assert(std::is_same_v<ilm::AutoRef<Node>, ilm::intr::Ref<Node>>);
    static_assert(std::is_same_v<ilm::AutoRef<int>, ilm::Ref<int>>);
    static_assert(!std::is_constructible_v<ilm::intr::Ref<NodeChild>, const ilm::intr::Ref<Node>&>);

    void TestDefaultDelete()
    {
        ilm::DefaultDelete<Derived> derived;
        ilm::DefaultDelete<Base> base = derived;
        base(new Derived);
        ilm::DefaultDelete<int>{}(new int(1));
    }

    void TestScope()
    {
        ilm::Scope<int> empty;
        ilm::Scope<int> null = nullptr;
        Check(!empty && !null.Valid());

        auto a = ilm::CreateScope<int>(1);
        Check(a && a.Valid() && *a == 1 && a.Raw() != nullptr);

        ilm::Scope<int> b = std::move(a);
        a                 = std::move(b);
        a.Swap(b);
        Check(!a && *b == 1);

        b.Reset(new int(2));
        Check(*b == 2);
        int* raw = b.Release();
        ilm::Scope<int> adopted(raw);
        adopted.Reset();
        adopted = nullptr;
        Check(!adopted);

        ilm::Scope<Base> fromRaw(new Derived);
        fromRaw.Reset(new Derived);
        ilm::Scope<Base> converted = ilm::CreateScope<Derived>();
        converted                  = ilm::CreateScope<Derived>();
        Check(converted->value == 1);
        Check(ilm::GetScopeBaseTypePtr<Base>(converted) == converted.Raw());

        converted.GetDeleter()(converted.Release());
        (void)std::as_const(converted).GetDeleter();

        int calls = 0;
        {
            ilm::Scope<int, CountingDeleter> c(new int(3), CountingDeleter{ &calls });
            auto d = std::move(c);
            c      = std::move(d);
            c.Swap(d);
            d.Reset(new int(4));
            Check(calls == 1 && ilm::GetScopeBaseTypePtr<int>(d) == d.Raw());
            std::ostringstream out;
            out << d;
            Check(std::hash<decltype(d)>{}(d) == std::hash<int*>{}(d.Raw()));
            d = nullptr;
            Check(calls == 2);
        }
        Check(calls == 2);
    }

    void TestRef()
    {
        ilm::Ref<int> empty;
        ilm::Ref<int> null = nullptr;
        Check(!empty && !null.Valid() && empty.RefCount() == 0);

        ilm::Ref<int> raw(new int(1));
        auto a = ilm::CreateRef<int>(2);
        Check(a.Unique() && *a == 2 && a.Raw() != nullptr);

        ilm::Ref<int> copy  = a;
        ilm::Ref<int> moved = std::move(copy);
        Check(a.RefCount() == 2);
        copy  = moved;
        moved = std::move(copy);
        a.Swap(raw);
        a.Swap(raw);
        moved.Reset(new int(3));
        moved.Reset();
        moved = a;
        moved = nullptr;
        Check(a.Unique());

        ilm::Ref<const int> constant = a;
        constant                     = a;
        Check(*constant == 2);

        ilm::Ref<Derived> derived = ilm::CreateRef<Derived>();
        ilm::Ref<Base> base       = derived;
        base                      = derived;
        ilm::Ref<Base> movedBase  = ilm::Ref<Derived>(derived);
        movedBase                 = ilm::Ref<Derived>(derived);
        ilm::Ref<Base> fromRaw(new Derived);
        fromRaw.Reset(new Derived);
        Check(base->value == 1 && (*movedBase).value == 1);
        Check(ilm::GetRefBaseTypePtr<Base>(derived) == derived.Raw());

        // Aliasing: copy and move
        ilm::Ref<int> member(&derived->value, derived);
        ilm::Ref<Base> owner = derived;
        ilm::Ref<int> taken(&owner->value, std::move(owner));
        Check(!owner && taken == member);
    }

    void TestCasts()
    {
        ilm::Ref<Base> base = ilm::CreateRef<Derived>();

        auto s = ilm::StaticRefCast<Derived>(base);
        auto d = ilm::DynamicRefCast<Derived>(base);
        Check(s == base && d == base);
        Check(!ilm::DynamicRefCast<Other>(base));

        // A failed move cast must leave the source alone
        auto failed = ilm::DynamicRefCast<Other>(std::move(base));
        Check(!failed && base);

        auto s2 = ilm::StaticRefCast<Derived>(std::move(base));
        Check(!base && s2);
        ilm::Ref<Base> again = s2;
        auto d2              = ilm::DynamicRefCast<Derived>(std::move(again));
        Check(!again && d2);

        auto number                  = ilm::CreateRef<int>(5);
        auto bytes                   = ilm::ReinterpretRefCast<std::byte>(number);
        auto back                    = ilm::ReinterpretRefCast<int>(std::move(bytes));
        ilm::Ref<const int> constant = back;
        auto mutableCopy             = ilm::ConstRefCast<int>(constant);
        auto mutableMove             = ilm::ConstRefCast<int>(std::move(constant));
        Check(mutableCopy == number && mutableMove == number && !constant);
    }

    void TestWeakRef()
    {
        ilm::WeakRef<int> empty;
        ilm::WeakRef<int> null = nullptr;
        Check(!empty && null.Expired() && !null.Lock());

        auto strong             = ilm::CreateRef<int>(1);
        ilm::WeakRef<int> weak  = strong;
        ilm::WeakRef<int> copy  = weak;
        ilm::WeakRef<int> moved = std::move(copy);
        copy                    = moved;
        moved                   = std::move(copy);
        moved                   = strong;
        moved.Swap(empty);
        moved.Swap(empty);
        moved.Reset();
        moved = nullptr;
        Check(weak && weak.Unique() && weak.RefCount() == 1 && weak.Raw() == strong.Raw());

        ilm::WeakRef<const int> constant = weak;
        Check(constant.Raw() == strong.Raw());

        ilm::Ref<int> locked = weak.Lock();
        ilm::Ref<int> direct(weak);
        Check(*locked == 1 && direct == locked);

        ilm::Ref<Derived> derived         = ilm::CreateRef<Derived>();
        ilm::WeakRef<Derived> weakDerived = derived;
        ilm::WeakRef<Base> weakBase       = derived;
        weakBase                          = derived;
        weakBase                          = weakDerived;
        ilm::WeakRef<Base> converted      = weakDerived;
        weakBase                          = ilm::WeakRef<Derived>(derived);
        ilm::WeakRef<Base> movedBase      = ilm::WeakRef<Derived>(derived);
        ilm::Ref<Base> fromWeak(weakDerived);
        Check(converted.Lock() == fromWeak && movedBase.Lock() == weakBase.Lock());

        strong = locked = direct = nullptr;
        Check(weak.Expired() && !weak.Lock() && constant.Expired());
    }

    void TestUnsafeRef()
    {
        auto strong = ilm::CreateRef<int>(1);
        auto u      = ilm::UnsafeRefCast<int>(strong);
        Check(u.RefCount() == 1 && u.WeakRefCount() == 0);

        u.IncRef();
        Check(strong.RefCount() == 2);
        u.DecRef();
        u.IncWeakRef();
        Check(u.WeakRefCount() == 1);
        u.DecWeakRef();
    }

    void TestIntrusiveRef()
    {
        ilm::intr::Ref<Node> empty;
        ilm::intr::Ref<Node> null = nullptr;
        Check(!empty && !null.Valid() && empty.RefCount() == 0);

        ilm::intr::Ref<Node> raw(new Node);
        auto a = ilm::intr::CreateRef<Node>();
        Check(a.Unique() && a->value == 1 && (*a).value == 1);

        ilm::intr::Ref<Node> copy  = a;
        ilm::intr::Ref<Node> moved = std::move(copy);
        Check(!copy && a.RefCount() == 2);
        copy  = moved;
        moved = std::move(copy);
        a.Swap(raw);
        a.Swap(raw);
        moved.Reset(new Node);
        moved.Reset();
        moved = a;
        moved = nullptr;
        Check(a.Unique());

        // The count lives in the object, so re-wrapping a raw pointer is safe
        {
            ilm::intr::Ref<Node> second(a.Raw());
            Check(a.RefCount() == 2);
        }
        a->AddRef();
        Check(a.RefCount() == 2);
        a->Release();
        Check(a.Unique());

        // Derived -> Base conversions
        auto child                     = ilm::intr::CreateRef<NodeChild>();
        ilm::intr::Ref<Node> base      = child;
        base                           = child;
        ilm::intr::Ref<Node> movedBase = ilm::intr::Ref<NodeChild>(child);
        movedBase                      = ilm::intr::Ref<NodeChild>(child);
        Check(child.RefCount() == 3 && base == child && movedBase == child);

        ilm::intr::Ref<Node> fromRaw(new NodeChild);
        fromRaw.Reset(new NodeChild);

        auto leaf = ilm::intr::CreateRef<Leaf>();
        Check(leaf.Unique());

        // Operators and hash
        Node* p = a.Raw();
        Check(a == p && p == a && a != empty);
        Check((a <=> a) == 0 && (a <=> p) == 0);
        Check(empty == nullptr && nullptr == empty && a != nullptr);
        Check((empty <=> nullptr) == 0);

        std::ostringstream actual, expected;
        actual << a;
        expected << p;
        Check(actual.str() == expected.str());
        Check(std::hash<ilm::intr::Ref<Node>>{}(a) == std::hash<Node*>{}(p));
    }

    void TestOperatorsAndHash()
    {
        auto r              = ilm::CreateRef<int>(1);
        ilm::WeakRef<int> w = r;
        ilm::Ref<int> none;
        int* p = r.Raw();

        Check(r == w && w == r && r == p && p == r && r != none);
        Check((r <=> w) == 0 && (r <=> p) == 0 && (w <=> p) == 0);
        Check(none == nullptr && nullptr == none && r != nullptr);
        Check((none <=> nullptr) == 0);

        auto s = ilm::CreateScope<int>(1);
        std::ostringstream actual, expected;
        actual << s << r << w;
        expected << s.Raw() << p << p;
        Check(actual.str() == expected.str());

        const auto hashed = std::hash<int*>{}(p);
        Check(std::hash<ilm::Ref<int>>{}(r) == hashed);
        Check(std::hash<ilm::WeakRef<int>>{}(w) == hashed);
        Check(std::hash<ilm::Scope<int>>{}(s) == std::hash<int*>{}(s.Raw()));
    }
}  // namespace

int main()
{
    TestDefaultDelete();
    TestScope();
    TestRef();
    TestCasts();
    TestWeakRef();
    TestUnsafeRef();
    TestIntrusiveRef();
    TestOperatorsAndHash();
    Check(g_alive == 0);

    std::println("BuildModule test: {} failure(s)", g_failures);
    return g_failures == 0 ? 0 : 1;
}
