#include "TestSupport.hpp"
#include <gtest/gtest.h>
#include <Ilm/Ilm.hpp>
#include <utility>


TEST(WeakRef, DefaultNullAndBooleanSemantics)
{
    ilm::WeakRef<int> a;
    ilm::WeakRef<int> b(nullptr);
    EXPECT_TRUE(a.Expired());
    EXPECT_EQ(a.Lock().Raw(), nullptr);
    EXPECT_FALSE(static_cast<bool>(a));
    EXPECT_TRUE(b.Expired());
    auto strong = ilm::CreateRef<int>(5);
    ilm::WeakRef<int> live(strong);
    EXPECT_TRUE(static_cast<bool>(live));
}

TEST(WeakRef, CopyMoveAndLockCounts)
{
    auto strong = ilm::CreateRef<int>(12);
    ilm::WeakRef<int> weak(strong);
    EXPECT_EQ(weak.RefCount(), 1U);
    EXPECT_FALSE(weak.Expired());
    {
        ilm::WeakRef<int> copy(weak);
        ilm::WeakRef<int> moved(std::move(copy));
        EXPECT_EQ(copy.Raw(), nullptr);
        auto locked = moved.Lock();
        ASSERT_TRUE(locked);
        EXPECT_EQ(*locked, 12);
        EXPECT_EQ(strong.RefCount(), 2U);
    }
    EXPECT_EQ(strong.RefCount(), 1U);
}

TEST(WeakRef, SelfAssignmentAndRepeatedLocking)
{
    auto strong = ilm::CreateRef<int>(44);
    ilm::WeakRef<int> weak(strong);
    weak = weak;
    EXPECT_TRUE(weak);
    weak = std::move(weak);
    EXPECT_TRUE(weak);
    for (int i = 0; i < 1000; ++i)
    {
        auto locked = weak.Lock();
        ASSERT_TRUE(locked);
        EXPECT_EQ(*locked, 44);
        EXPECT_EQ(strong.RefCount(), 2U);
    }
    EXPECT_EQ(strong.RefCount(), 1U);
}

TEST(WeakRef, ExpiresAndCannotResurrect)
{
    test::Lifetime::Reset();
    ilm::WeakRef<test::Lifetime> weak;
    {
        auto strong = ilm::CreateRef<test::Lifetime>();
        weak        = strong;
        EXPECT_FALSE(weak.Expired());
    }
    EXPECT_EQ(test::Lifetime::destructions, 1);
    EXPECT_TRUE(weak.Expired());
    EXPECT_FALSE(static_cast<bool>(weak));
    EXPECT_EQ(weak.Lock().Raw(), nullptr);
}

TEST(WeakRef, AssignmentResetAndConversions)
{
    auto a = ilm::CreateRef<int>(1);
    auto b = ilm::CreateRef<int>(2);
    ilm::WeakRef<int> wa(a), wb(b);
    wa = wb;
    {
        auto locked = wa.Lock();
        EXPECT_EQ(locked.Raw(), b.Raw());
    }
    ilm::WeakRef<int> moved(std::move(wb));
    EXPECT_EQ(wb.Raw(), nullptr);
    EXPECT_FALSE(moved.Expired());
    wa.Reset();
    EXPECT_TRUE(wa.Expired());
    moved = nullptr;
    EXPECT_TRUE(moved.Expired());
    auto derived = ilm::CreateRef<test::Derived>();
    ilm::WeakRef<test::Base> base(derived);
    ilm::WeakRef<const test::Base> cbase(base);
    EXPECT_FALSE(base.Expired());
    EXPECT_FALSE(cbase.Expired());
}

TEST(WeakRef, WeakHandlesKeepControlMetadataAlive)
{
    test::Lifetime::Reset();
    ilm::WeakRef<test::Lifetime> w1;
    {
        auto strong                     = ilm::CreateRef<test::Lifetime>();
        w1                              = strong;
        ilm::WeakRef<test::Lifetime> w2 = w1;
        EXPECT_FALSE(w2.Expired());
    }
    EXPECT_EQ(test::Lifetime::destructions, 1);
    EXPECT_TRUE(w1.Expired());
}
