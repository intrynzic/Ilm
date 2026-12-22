#include "TestSupport.hpp"
#include <gtest/gtest.h>
#include <Ilm/Ilm.hpp>
#include <cstdint>
#include <utility>


TEST(Scope, DefaultNullAndFactory)
{
    ilm::Scope<int> empty;
    ilm::Scope<int> null(nullptr);
    EXPECT_FALSE(empty);
    EXPECT_EQ(null.Raw(), nullptr);
    auto p = ilm::CreateScope<int>(42);
    ASSERT_TRUE(p);
    EXPECT_EQ(*p, 42);
}

TEST(Scope, ExactlyOnceDestruction)
{
    test::Lifetime::Reset();
    {
        auto p = ilm::CreateScope<test::Lifetime>(7);
        EXPECT_EQ(p->payload, 7);
        EXPECT_EQ(test::Lifetime::alive, 1);
    }
    EXPECT_EQ(test::Lifetime::constructions, 1);
    EXPECT_EQ(test::Lifetime::destructions, 1);
    EXPECT_EQ(test::Lifetime::alive, 0);
}

TEST(Scope, MoveAndDerivedToBasePreserveDeleter)
{
    test::Base::destructions    = 0;
    test::Derived::destructions = 0;
    {
        ilm::Scope<test::Derived> d(new test::Derived);
        ilm::Scope<test::Base> b(std::move(d));
        EXPECT_EQ(d.Raw(), nullptr);
        EXPECT_NE(b.Raw(), nullptr);
    }
    EXPECT_EQ(test::Derived::destructions, 1);
    EXPECT_EQ(test::Base::destructions, 1);
}

TEST(Scope, MultipleInheritanceAndDerivedResetUseOriginalAllocationPointer)
{
    test::MultipleInheritance::destructions = 0;
    ilm::Scope<test::Base> owner;
    owner.Reset(new test::MultipleInheritance);
    EXPECT_NE(
        static_cast<void*>(owner.Raw()),
        static_cast<void*>(static_cast<test::MultipleInheritance*>(owner.Raw()))
    );
    owner.Reset();
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
}

TEST(Scope, AssignmentResetSwapReleaseAndNull)
{
    test::Lifetime::Reset();
    auto a   = ilm::CreateScope<test::Lifetime>();
    auto b   = ilm::CreateScope<test::Lifetime>();
    auto* ar = a.Raw();
    auto* br = b.Raw();
    a.Swap(b);
    EXPECT_EQ(a.Raw(), br);
    EXPECT_EQ(b.Raw(), ar);
    a.Reset();
    EXPECT_EQ(test::Lifetime::destructions, 1);
    auto* released = b.Release();
    EXPECT_EQ(b.Raw(), nullptr);
    EXPECT_EQ(test::Lifetime::destructions, 1);
    delete released;
    EXPECT_EQ(test::Lifetime::destructions, 2);
    a = nullptr;
    EXPECT_FALSE(a);
}

TEST(Scope, AlignmentForwardingAndBasePointerHelper)
{
    auto aligned = ilm::CreateScope<test::OverAligned>();
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(aligned.Raw()) % alignof(test::OverAligned), 0U);
    auto value = ilm::CreateScope<test::NoDefault>(19);
    EXPECT_EQ(value->value, 19);
    ilm::Scope<const int> constValue(new const int(27));
    EXPECT_EQ(*constValue, 27);
    auto derived = ilm::CreateScope<test::Derived>();
    EXPECT_EQ(ilm::GetScopeBaseTypePtr<test::Base>(derived), static_cast<test::Base*>(derived.Raw()));
}
