#include "TestSupport.hpp"
#include <gtest/gtest.h>
#include <Ilm/Ilm.hpp>
#include <utility>


TEST(Ref, NullRawAndFactoryConstruction)
{
    ilm::Ref<int> a;
    ilm::Ref<int> b(nullptr);
    EXPECT_EQ(a.RefCount(), 0U);
    EXPECT_FALSE(b);
    ilm::Ref<int> raw(new int(8));
    EXPECT_EQ(*raw, 8);
    EXPECT_EQ(raw.RefCount(), 1U);
    auto p = ilm::CreateRef<int>(21);
    EXPECT_EQ(*p, 21);
    EXPECT_TRUE(p.Unique());
}

TEST(Ref, CopyMoveAndAssignmentCounts)
{
    auto a = ilm::CreateRef<int>(1);
    EXPECT_EQ(a.RefCount(), 1U);
    {
        ilm::Ref<int> b(a);
        EXPECT_EQ(a.RefCount(), 2U);
        ilm::Ref<int> c(std::move(b));
        EXPECT_EQ(b.Raw(), nullptr);
        EXPECT_EQ(c.RefCount(), 2U);
    }
    EXPECT_TRUE(a.Unique());
    auto x = ilm::CreateRef<int>(2);
    a = x;
    EXPECT_EQ(x.RefCount(), 2U);
    auto y = ilm::CreateRef<int>(3);
    a = std::move(y);
    EXPECT_EQ(y.Raw(), nullptr);
    EXPECT_EQ(*a, 3);
    EXPECT_EQ(x.RefCount(), 1U);
}

TEST(Ref, SelfCopyAndSelfMoveAssignmentRemainValid)
{
    auto owner = ilm::CreateRef<int>(91);
    owner = owner;
    EXPECT_EQ(owner.RefCount(), 1U);
    owner = std::move(owner);
    EXPECT_TRUE(owner.Valid());
    EXPECT_EQ(*owner, 91);
    EXPECT_EQ(owner.RefCount(), 1U);
}

TEST(Ref, RepeatedCopyMoveResetTransitions)
{
    auto owner = ilm::CreateRef<int>(13);
    for (int i = 0; i < 1000; ++i)
    {
        ilm::Ref<int> copy = owner;
        ilm::Ref<int> moved = std::move(copy);
        EXPECT_EQ(owner.RefCount(), 2U);
        moved.Reset();
        EXPECT_TRUE(owner.Unique());
    }
}

TEST(Ref, LastOwnerResetAndRelease)
{
    test::Lifetime::Reset();
    {
        auto a = ilm::CreateRef<test::Lifetime>();
        auto b = a;
        a.Reset();
        EXPECT_EQ(test::Lifetime::destructions, 0);
        b = nullptr;
        EXPECT_EQ(test::Lifetime::destructions, 1);
    }
    EXPECT_EQ(test::Lifetime::alive, 0);
    test::Lifetime::Reset();
    auto p = ilm::CreateRef<test::Lifetime>();
    auto* raw = p.Release();
    EXPECT_EQ(p.RefCount(), 0U);
    EXPECT_EQ(test::Lifetime::destructions, 0);
    delete raw;
    EXPECT_EQ(test::Lifetime::destructions, 1);
}

TEST(Ref, AliasingAndEmptyAliasing)
{
    struct Pair { int x = 1; int y = 2; };
    auto owner = ilm::CreateRef<Pair>();
    ilm::Ref<int> alias(&owner->y, owner);
    EXPECT_EQ(alias.Raw(), &owner->y);
    EXPECT_EQ(*alias, 2);
    EXPECT_EQ(owner.RefCount(), 2U);
    alias.Reset();
    EXPECT_TRUE(owner.Unique());
    ilm::Ref<int> empty;
    ilm::Ref<int> nonOwningAlias(reinterpret_cast<int*>(0x1), empty);
    EXPECT_EQ(nonOwningAlias.RefCount(), 0U);
    nonOwningAlias.Reset();
}

TEST(Ref, MoveAliasingAndConversions)
{
    struct Pair { int x = 73; };
    auto owner = ilm::CreateRef<Pair>();
    auto* member = &owner->x;
    ilm::Ref<int> alias(member, std::move(owner));
    EXPECT_EQ(owner.Raw(), nullptr);
    EXPECT_EQ(*alias, 73);
    EXPECT_EQ(alias.RefCount(), 1U);
    auto derived = ilm::CreateRef<test::Derived>();
    ilm::Ref<test::Base> base = derived;
    ilm::Ref<const test::Base> cbase = base;
    EXPECT_EQ(derived.RefCount(), 3U);
    EXPECT_EQ(cbase.Raw(), base.Raw());
    auto scalar = ilm::CreateRef<int>(6);
    ilm::Ref<const int> constScalar = scalar;
    EXPECT_EQ(*constScalar, 6);
    EXPECT_EQ(ilm::GetRefBaseTypePtr<test::Base>(derived), static_cast<test::Base*>(derived.Raw()));
}

TEST(Ref, NullAliasingHandleRetainsAndEventuallyDeletesOwner)
{
    test::Lifetime::Reset();
    {
        auto owner = ilm::CreateRef<test::Lifetime>();
        ilm::Ref<int> alias(static_cast<int*>(nullptr), std::move(owner));
        EXPECT_EQ(owner.Raw(), nullptr);
        EXPECT_EQ(alias.Raw(), nullptr);
        EXPECT_EQ(alias.RefCount(), 1U);
        EXPECT_EQ(test::Lifetime::destructions, 0);
        alias.Reset();
        EXPECT_EQ(test::Lifetime::destructions, 1);
    }
}

TEST(Ref, MultipleInheritanceConversionDeletesOriginalDerivedAllocation)
{
    test::MultipleInheritance::destructions = 0;
    {
        ilm::Ref<test::Base> base(new test::MultipleInheritance);
        EXPECT_NE(static_cast<void*>(base.Raw()), static_cast<void*>(static_cast<test::MultipleInheritance*>(base.Raw())));
    }
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
}

TEST(Ref, DerivedPointerResetPreservesOriginalDeleter)
{
    test::MultipleInheritance::destructions = 0;
    ilm::Ref<test::Base> owner;
    owner.Reset(new test::MultipleInheritance);
    EXPECT_NE(static_cast<void*>(owner.Raw()), static_cast<void*>(static_cast<test::MultipleInheritance*>(owner.Raw())));
    owner.Reset();
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
}

TEST(Ref, ThrowingConstructionDoesNotLeak)
{
    EXPECT_THROW(((void)ilm::CreateRef<test::ThrowingConstructor>()), std::runtime_error);
}
