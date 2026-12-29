#include "TestSupport.hpp"
#include <Ilm/Ilm.hpp>
#include <gtest/gtest.h>
#include <compare>
#include <sstream>
#include <type_traits>
#include <unordered_set>
#include <utility>


// ----------------------------- Control-block Ref -----------------------------

TEST(RefCasts, StaticAndDynamicCasts)
{
    auto derived = ilm::CreateRef<test::Derived>();
    auto base    = ilm::StaticRefCast<test::Base>(derived);
    EXPECT_EQ(derived.RefCount(), 2U);

    auto moved = ilm::StaticRefCast<test::Derived>(std::move(derived));
    EXPECT_EQ(derived.Raw(), nullptr);
    EXPECT_EQ(moved.RefCount(), 2U);

    ilm::Ref<test::Base> polymorphic = ilm::CreateRef<test::Derived>();
    auto down                        = ilm::DynamicRefCast<test::Derived>(polymorphic);
    ASSERT_TRUE(down);
    EXPECT_EQ(down->derivedValue, 29);
}

TEST(RefCasts, DynamicFailureIsNullAliasingOwner)
{
    ilm::Ref<test::Base> source = ilm::CreateRef<test::Other>();
    auto failed                 = ilm::DynamicRefCast<test::Derived>(source);
    EXPECT_FALSE(failed.Valid());
    EXPECT_EQ(source.RefCount(), 1U);

    ilm::Ref<test::Base> moveSource = ilm::CreateRef<test::Other>();
    auto* original                  = moveSource.Raw();
    auto failedMove                 = ilm::DynamicRefCast<test::Derived>(std::move(moveSource));
    EXPECT_EQ(moveSource.Raw(), original);
    EXPECT_TRUE(moveSource);
    EXPECT_FALSE(failedMove);
    EXPECT_EQ(moveSource.RefCount(), 1U);
}

TEST(RefCasts, ReinterpretConstAndUnsafe)
{
    auto value         = ilm::CreateRef<int>(123);
    auto reinterpreted = ilm::ReinterpretRefCast<unsigned int>(value);
    EXPECT_EQ(value.RefCount(), 2U);

    ilm::Ref<const int> constValue = value;
    auto mutableValue              = ilm::ConstRefCast<int>(constValue);
    EXPECT_EQ(mutableValue.Raw(), value.Raw());

    auto unsafe = ilm::UnsafeRefCast(value);
    EXPECT_EQ(unsafe.RefCount(), value.RefCount());

    unsafe.IncRef();
    EXPECT_EQ(value.RefCount(), 5U);

    unsafe.DecRef();
    unsafe.IncWeakRef();
    EXPECT_EQ(unsafe.WeakRefCount(), 1U);

    unsafe.DecWeakRef();
    EXPECT_EQ(unsafe.WeakRefCount(), 0U);
}

TEST(Handles, ComparisonsHashAndStream)
{
    auto a = ilm::CreateRef<int>(1);
    auto b = a;
    auto c = ilm::CreateRef<int>(2);
    EXPECT_TRUE(a == b);
    EXPECT_FALSE(a == c);
    EXPECT_TRUE(a == a.Raw());
    EXPECT_FALSE(a == nullptr);
    EXPECT_EQ(a <=> b, std::strong_ordering::equal);

    ilm::WeakRef<int> weak(a);
    EXPECT_TRUE(weak == a);
    EXPECT_EQ(std::hash<ilm::Ref<int>>{}(a), std::hash<int*>{}(a.Raw()));
    EXPECT_EQ(std::hash<ilm::WeakRef<int>>{}(weak), std::hash<int*>{}(weak.Raw()));

    std::unordered_set<ilm::Ref<int>> set;
    set.insert(a);
    EXPECT_EQ(set.size(), 1U);

    std::ostringstream actual, expected;
    actual << a;
    expected << a.Raw();
    EXPECT_EQ(actual.str(), expected.str());
}

// ----------------------------- Intrusive Ref -----------------------------

namespace
{
    using namespace ilm;

    TEST(IntrRefCasts, StaticAndDynamicCasts)
    {
        auto derived = intr::CreateRef<test::IntrusiveDerived>();
        auto base    = StaticRefCast<test::IntrusiveBase>(derived);
        EXPECT_EQ(derived.RefCount(), 2U);

        auto moved = StaticRefCast<test::IntrusiveDerived>(std::move(derived));
        EXPECT_EQ(derived.Raw(), nullptr);
        EXPECT_EQ(moved.RefCount(), 2U);

        intr::Ref<test::IntrusiveBase> polymorphic = intr::CreateRef<test::IntrusiveDerived>();
        auto down                                  = DynamicRefCast<test::IntrusiveDerived>(polymorphic);
        ASSERT_TRUE(down);
        EXPECT_EQ(down->DerivedValue, 29);
    }

    TEST(IntrRefCasts, DynamicFailureIsNullAliasingOwner)
    {
        intr::Ref<test::IntrusiveBase> source = intr::CreateRef<test::IntrusiveOther>();
        auto failed                           = DynamicRefCast<test::IntrusiveDerived>(source);
        EXPECT_FALSE(failed.Valid());
        EXPECT_EQ(source.RefCount(), 1U);

        intr::Ref<test::IntrusiveBase> moveSource = intr::CreateRef<test::IntrusiveOther>();
        auto* original                            = moveSource.Raw();
        auto failedMove                           = DynamicRefCast<test::IntrusiveDerived>(std::move(moveSource));
        EXPECT_EQ(moveSource.Raw(), original);
        EXPECT_TRUE(moveSource);
        EXPECT_FALSE(failedMove);
        EXPECT_EQ(moveSource.RefCount(), 1U);
    }

    TEST(IntrRefCasts, ReinterpretAndConstCast)
    {
        auto value         = intr::CreateRef<test::IntrusiveDerived>();
        auto reinterpreted = ReinterpretRefCast<test::IntrusiveBase>(value);
        EXPECT_EQ(value.RefCount(), 2U);

        // TODO(Adam): The const stuff must be fixed! This doesn't compile at the moment.
        // intr::Ref<const test::IntrusiveDerived> constValue = value;
        // auto mutableValue                                  = ConstRefCast<test::IntrusiveDerived>(constValue);
        // EXPECT_EQ(mutableValue.Raw(), value.Raw());
    }

    TEST(IntrHandles, ComparisonsHashAndStream)
    {
        auto a = intr::CreateRef<test::IntrusiveOther>(1);
        auto b = a;
        auto c = intr::CreateRef<test::IntrusiveOther>(2);
        EXPECT_TRUE(a == b);
        EXPECT_FALSE(a == c);
        EXPECT_TRUE(a == a.Raw());
        EXPECT_FALSE(a == nullptr);
        EXPECT_EQ(a <=> b, std::strong_ordering::equal);

        EXPECT_EQ(std::hash<intr::Ref<test::IntrusiveOther>>{}(a), std::hash<test::IntrusiveOther*>{}(a.Raw()));
        std::unordered_set<intr::Ref<test::IntrusiveOther>> set;
        set.insert(a);
        EXPECT_EQ(set.size(), 1U);

        std::ostringstream actual, expected;
        actual << a;
        expected << a.Raw();
        EXPECT_EQ(actual.str(), expected.str());
    }
}  // namespace
