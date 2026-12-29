#include "TestSupport.hpp"
#include <Ilm/Ilm.hpp>
#include <gtest/gtest.h>
#include <memory>
#include <utility>


TEST(Ref, HandlesAreTwoPointersWide)
{
    // The deleter lives in the control block, not in every handle.
    EXPECT_EQ(sizeof(ilm::Ref<int>), 2 * sizeof(void*));
    EXPECT_EQ(sizeof(ilm::WeakRef<int>), 2 * sizeof(void*));
}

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
    a      = x;
    EXPECT_EQ(x.RefCount(), 2U);
    auto y = ilm::CreateRef<int>(3);
    a      = std::move(y);
    EXPECT_EQ(y.Raw(), nullptr);
    EXPECT_EQ(*a, 3);
    EXPECT_EQ(x.RefCount(), 1U);
}

TEST(Ref, SelfCopyAndSelfMoveAssignmentRemainValid)
{
    auto owner = ilm::CreateRef<int>(91);
    owner      = owner;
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
        ilm::Ref<int> copy  = owner;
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
    p.Reset();
    EXPECT_EQ(p.RefCount(), 0U);
    EXPECT_EQ(test::Lifetime::destructions, 1);
}

TEST(Ref, AliasingAndEmptyAliasing)
{
    struct Pair
    {
        int x = 1;
        int y = 2;
    };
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
    struct Pair
    {
        int x = 73;
    };

    auto owner   = ilm::CreateRef<Pair>();
    auto* member = &owner->x;
    ilm::Ref<int> alias(member, std::move(owner));
    EXPECT_EQ(owner.Raw(), nullptr);
    EXPECT_EQ(*alias, 73);
    EXPECT_EQ(alias.RefCount(), 1U);
    auto derived                     = ilm::CreateRef<test::Derived>();
    ilm::Ref<test::Base> base        = derived;
    ilm::Ref<const test::Base> cbase = base;
    EXPECT_EQ(derived.RefCount(), 3U);
    EXPECT_EQ(cbase.Raw(), base.Raw());
    auto scalar                     = ilm::CreateRef<int>(6);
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
        EXPECT_NE(
            static_cast<void*>(base.Raw()),
            static_cast<void*>(static_cast<test::MultipleInheritance*>(base.Raw()))
        );
    }
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
}

TEST(Ref, DerivedPointerResetPreservesOriginalDeleter)
{
    test::MultipleInheritance::destructions = 0;
    ilm::Ref<test::Base> owner;
    owner.Reset(new test::MultipleInheritance);
    EXPECT_NE(
        static_cast<void*>(owner.Raw()),
        static_cast<void*>(static_cast<test::MultipleInheritance*>(owner.Raw()))
    );
    owner.Reset();
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
}

TEST(Ref, ThrowingConstructionDoesNotLeak)
{
    EXPECT_THROW(((void)ilm::CreateRef<test::ThrowingConstructor>()), std::runtime_error);
}

// ---------- Deleter correctness (type-erased, owned by the block) ----------

TEST(Ref, NonVirtualDestructorBaseDeletesThroughRealType)
{
    test::NonVirtualDerived::destructions = 0;
    {
        ilm::Ref<test::NonVirtualBase> base(new test::NonVirtualDerived);
        ilm::Ref<test::NonVirtualBase> copy = base;
        base.Reset();
        EXPECT_EQ(test::NonVirtualDerived::destructions, 0);
    }
    EXPECT_EQ(test::NonVirtualDerived::destructions, 1);
}

TEST(Ref, LastOwnerBeingBaseHandleStillDeletesDerived)
{
    test::MultipleInheritance::destructions = 0;
    ilm::Ref<test::Base> base;
    {
        ilm::Ref<test::MultipleInheritance> derived(new test::MultipleInheritance);
        base = derived;
    }
    EXPECT_EQ(test::MultipleInheritance::destructions, 0);
    base.Reset();
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
}

TEST(Ref, AliasBeingLastOwnerDeletesWholeObject)
{
    test::Lifetime::Reset();
    ilm::Ref<int> alias;
    {
        auto owner = ilm::CreateRef<test::Owner>();
        alias      = ilm::Ref<int>(&owner->member, owner);
    }
    EXPECT_EQ(test::Lifetime::destructions, 0);
    EXPECT_EQ(*alias, 7);
    alias.Reset();
    EXPECT_EQ(test::Lifetime::destructions, 1);
    EXPECT_EQ(test::Lifetime::alive, 0);
}

TEST(Ref, VoidAliasKeepsOwnerAliveAndDeletesCorrectly)
{
    test::Lifetime::Reset();
    {
        auto owner = ilm::CreateRef<test::Lifetime>();
        ilm::Ref<void> erased(static_cast<void*>(owner.Raw()), std::move(owner));
        EXPECT_EQ(test::Lifetime::destructions, 0);
        EXPECT_EQ(erased.RefCount(), 1U);
    }
    EXPECT_EQ(test::Lifetime::destructions, 1);
}

TEST(Ref, StaticCastChainDeletesOnce)
{
    test::MultipleInheritance::destructions = 0;
    {
        auto derived = ilm::CreateRef<test::MultipleInheritance>();
        auto base    = ilm::StaticRefCast<test::Base>(derived);
        derived.Reset();
        EXPECT_EQ(test::MultipleInheritance::destructions, 0);
        auto back = ilm::StaticRefCast<test::MultipleInheritance>(base);
        base.Reset();
        EXPECT_EQ(test::MultipleInheritance::destructions, 0);
    }
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
}

// ---------- Custom deleters (requires Ref(T2*, D) constructor) ----------
// TODO(Adam): Implement the required ctors in Ref.
/*
TEST(Ref, CustomDeleterRunsOnceOnLastOwner)
{
    int calls = 0;
    {
        ilm::Ref<int>
            a(new int(5),
              [&](int* p)
              {
                  ++calls;
                  delete p;
              });
        auto b = a;
        a.Reset();
        EXPECT_EQ(calls, 0);
    }
    EXPECT_EQ(calls, 1);
}

TEST(Ref, CustomDeleterReceivesOriginalAllocationType)
{
    int calls = 0;
    {
        ilm::Ref<test::Base> base(
            new test::MultipleInheritance,
            [&](test::MultipleInheritance* p)
            {
                ++calls;
                delete p;
            }
        );
        EXPECT_EQ(calls, 0);
    }
    EXPECT_EQ(calls, 1);
}

TEST(Ref, CustomDeleterNotCalledForNullptr)
{
    int calls = 0;
    {
        ilm::Ref<int> r(static_cast<int*>(nullptr), [&](int*) { ++calls; });
        EXPECT_FALSE(r);
    }
    EXPECT_EQ(calls, 0);
}

TEST(Ref, CustomDeleterSurvivesAliasAndWeakRef)
{
    int calls = 0;
    ilm::WeakRef<int> weak;
    {
        ilm::Ref<int> owner(
            new int(1),
            [&](int* p)
            {
                ++calls;
                delete p;
            }
        );
        weak = owner;
        ilm::Ref<int> alias(owner.Raw(), owner);
        owner.Reset();
        EXPECT_EQ(calls, 0);
    }
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(weak.Expired());
}
*/

// ---------- Strong/weak count bookkeeping ----------

TEST(WeakRef, WeakCountExcludesCollectiveStrongHold)
{
    auto owner                 = ilm::CreateRef<int>(1);
    ilm::UnsafeRef<int> counts = ilm::UnsafeRefCast(owner);
    EXPECT_EQ(counts.WeakRefCount(), 0U);
    {
        ilm::WeakRef<int> w1(owner);
        EXPECT_EQ(counts.WeakRefCount(), 1U);
        ilm::WeakRef<int> w2 = w1;
        EXPECT_EQ(counts.WeakRefCount(), 2U);
        ilm::WeakRef<int> w3 = std::move(w2);
        EXPECT_EQ(counts.WeakRefCount(), 2U);
    }
    EXPECT_EQ(counts.WeakRefCount(), 0U);
    EXPECT_EQ(owner.RefCount(), 1U);
}

TEST(WeakRef, WeakRefsDoNotChangeStrongCount)
{
    auto owner = ilm::CreateRef<int>(1);
    std::vector<ilm::WeakRef<int>> weaks(10, ilm::WeakRef<int>(owner));
    EXPECT_EQ(owner.RefCount(), 1U);
    EXPECT_TRUE(owner.Unique());
}

// ---------- Object / block lifetime ordering ----------

TEST(WeakRef, ObjectDestroyedAtLastStrongEvenIfWeakAlive)
{
    test::Lifetime::Reset();
    ilm::WeakRef<test::Lifetime> weak;
    {
        auto owner = ilm::CreateRef<test::Lifetime>();
        weak       = owner;
    }
    EXPECT_EQ(test::Lifetime::destructions, 1);
    EXPECT_TRUE(weak.Expired());
    EXPECT_FALSE(weak);
    EXPECT_FALSE(weak.Lock());
    EXPECT_EQ(weak.RefCount(), 0U);
}

TEST(WeakRef, WeakOutlivesStrongThenBlockFreedOnce)
{
    // Run under ASan/TSan: a double free or leak of the block fails here.
    for (int i = 0; i < 100; ++i)
    {
        ilm::WeakRef<int> weak;
        {
            auto owner = ilm::CreateRef<int>(i);
            weak       = owner;
        }
        EXPECT_TRUE(weak.Expired());
        weak.Reset();
    }
}

TEST(WeakRef, StrongOutlivesWeakThenBlockFreedOnce)
{
    auto owner = ilm::CreateRef<int>(1);
    {
        ilm::WeakRef<int> w(owner);
    }
    EXPECT_EQ(owner.RefCount(), 1U);
    EXPECT_EQ(*owner, 1);
}

TEST(WeakRef, MultipleWeaksReleasedAfterStrongsGone)
{
    test::Lifetime::Reset();
    std::vector<ilm::WeakRef<test::Lifetime>> weaks;
    {
        auto owner = ilm::CreateRef<test::Lifetime>();
        for (int i = 0; i < 5; ++i)
            weaks.emplace_back(owner);
    }
    EXPECT_EQ(test::Lifetime::destructions, 1);
    for (auto& w : weaks)
        EXPECT_TRUE(w.Expired());
    weaks.clear();
}

// ---------- Lock semantics (TryIncRef) ----------

TEST(WeakRef, LockSucceedsWhileAliveAndFailsAfter)
{
    ilm::WeakRef<int> weak;
    auto owner = ilm::CreateRef<int>(9);
    weak       = owner;
    {
        auto locked = weak.Lock();
        ASSERT_TRUE(locked);
        EXPECT_EQ(*locked, 9);
        EXPECT_EQ(owner.RefCount(), 2U);
    }
    EXPECT_EQ(owner.RefCount(), 1U);
    owner.Reset();
    auto locked = weak.Lock();
    EXPECT_FALSE(locked);
    EXPECT_EQ(locked.RefCount(), 0U);
}

TEST(WeakRef, LockedRefKeepsObjectAlive)
{
    test::Lifetime::Reset();
    ilm::Ref<test::Lifetime> locked;
    ilm::WeakRef<test::Lifetime> weak;
    {
        auto owner = ilm::CreateRef<test::Lifetime>();
        weak       = owner;
        locked     = weak.Lock();
    }
    EXPECT_EQ(test::Lifetime::destructions, 0);
    EXPECT_FALSE(weak.Expired());
    locked.Reset();
    EXPECT_EQ(test::Lifetime::destructions, 1);
    EXPECT_TRUE(weak.Expired());
}

TEST(WeakRef, LockOnDefaultAndNullWeakIsEmpty)
{
    ilm::WeakRef<int> a;
    ilm::WeakRef<int> b(nullptr);
    EXPECT_FALSE(a.Lock());
    EXPECT_FALSE(b.Lock());
    EXPECT_TRUE(a.Expired());
}

TEST(WeakRef, ExplicitRefFromWeakDoesNotResurrect)
{
    ilm::WeakRef<int> weak;
    {
        auto owner = ilm::CreateRef<int>(1);
        weak       = owner;
    }
    ilm::Ref<int> r(weak);
    EXPECT_FALSE(r);
    EXPECT_EQ(r.Raw(), nullptr);
}

TEST(WeakRef, ConvertsDerivedToBaseAndLocksToBase)
{
    test::MultipleInheritance::destructions = 0;
    ilm::WeakRef<test::Base> weak;
    {
        auto derived = ilm::CreateRef<test::MultipleInheritance>();
        weak         = derived;
        auto locked  = weak.Lock();
        ASSERT_TRUE(locked);
        EXPECT_EQ(locked.Raw(), static_cast<test::Base*>(derived.Raw()));
    }
    EXPECT_EQ(test::MultipleInheritance::destructions, 1);
    EXPECT_TRUE(weak.Expired());
}

TEST(WeakRef, MovedFromWeakIsEmptyAndTargetStillWorks)
{
    auto owner = ilm::CreateRef<int>(3);
    ilm::WeakRef<int> a(owner);
    ilm::WeakRef<int> b(std::move(a));
    EXPECT_EQ(a.Raw(), nullptr);
    EXPECT_TRUE(a.Expired());
    ASSERT_TRUE(b.Lock());
    EXPECT_EQ(*b.Lock(), 3);
}

TEST(WeakRef, SelfAssignmentIsSafe)
{
    auto owner = ilm::CreateRef<int>(3);
    ilm::WeakRef<int> w(owner);
    w = w;
    w = std::move(w);
    EXPECT_FALSE(w.Expired());
    ilm::UnsafeRef<int> counts = ilm::UnsafeRefCast(owner);
    EXPECT_EQ(counts.WeakRefCount(), 1U);
}

TEST(WeakRef, AliasedRefCanBeWeakAndLocksToAlias)
{
    test::Lifetime::Reset();
    ilm::WeakRef<int> weak;
    {
        auto owner = ilm::CreateRef<test::Owner>();
        ilm::Ref<int> alias(&owner->member, owner);
        weak = alias;
        owner.Reset();
        auto locked = weak.Lock();
        ASSERT_TRUE(locked);
        EXPECT_EQ(*locked, 7);
        EXPECT_EQ(test::Lifetime::destructions, 0);
    }
    EXPECT_EQ(test::Lifetime::destructions, 1);
    EXPECT_TRUE(weak.Expired());
}

// ---------- Concurrency (run with TSan for full value) ----------

TEST(RefConcurrency, ConcurrentCopiesDestroyObjectExactlyOnce)
{
    test::Atomic::destructions = 0;
    {
        auto shared = ilm::CreateRef<test::Atomic>();
        std::vector<std::thread> threads;
        for (int t = 0; t < 8; ++t)
        {
            threads.emplace_back([shared]() mutable {   // each thread owns a copy
                for (int i = 0; i < 10000; ++i)
                {
                    ilm::Ref<test::Atomic> local = shared;
                    ilm::Ref<test::Atomic> moved = std::move(local);
                    EXPECT_EQ(moved->value, 42);
                }
            });
        }
        shared.Reset();
        for (auto& th : threads)
            th.join();
    }
    EXPECT_EQ(test::Atomic::destructions.load(), 1);
}

TEST(RefConcurrency, LockRacingWithLastStrongReleaseNeverResurrects)
{
    constexpr int Iterations   = 2000;
    test::Atomic::destructions = 0;
    for (int i = 0; i < Iterations; ++i)
    {
        auto owner = ilm::CreateRef<test::Atomic>();
        ilm::WeakRef<test::Atomic> weak(owner);
        std::atomic<bool> go{ false };

        std::thread locker(
            [&]
            {
                while (!go.load(std::memory_order_acquire))
                {
                }
                for (int k = 0; k < 50; ++k)
                {
                    if (auto r = weak.Lock())
                        EXPECT_EQ(r->value, 42);  // would be -1 if we got a dead object
                }
            }
        );

        go.store(true, std::memory_order_release);
        owner.Reset();
        locker.join();
    }
    EXPECT_EQ(test::Atomic::destructions.load(), Iterations);
}

TEST(RefConcurrency, StrongAndWeakReleasedOnDifferentThreadsFreesBlockOnce)
{
    // Before the fix, the last strong and last weak release could both
    // decide to delete the block. Run under ASan/TSan.
    for (int i = 0; i < 2000; ++i)
    {
        auto owner = ilm::CreateRef<test::Atomic>();
        auto weak  = std::make_unique<ilm::WeakRef<test::Atomic>>(owner);
        std::atomic<bool> go{ false };

        std::thread a(
            [&]
            {
                while (!go.load(std::memory_order_acquire))
                {
                }
                owner.Reset();
            }
        );
        std::thread b(
            [&]
            {
                while (!go.load(std::memory_order_acquire))
                {
                }
                weak.reset();
            }
        );
        go.store(true, std::memory_order_release);
        a.join();
        b.join();
    }
}

TEST(RefConcurrency, ManyWeaksLockingWhileOwnerDies)
{
    test::Atomic::destructions = 0;
    auto owner                 = ilm::CreateRef<test::Atomic>();
    ilm::WeakRef<test::Atomic> weak(owner);
    std::atomic<int> successes{ 0 };

    std::vector<std::thread> threads;
    for (int t = 0; t < 6; ++t)
    {
        threads.emplace_back(
            [weak, &successes]() mutable
            {
                for (int i = 0; i < 20000; ++i)
                    if (auto r = weak.Lock())
                    {
                        EXPECT_EQ(r->value, 42);
                        successes.fetch_add(1, std::memory_order_relaxed);
                    }
            }
        );
    }
    owner.Reset();
    for (auto& th : threads)
        th.join();

    EXPECT_EQ(test::Atomic::destructions.load(), 1);
    EXPECT_TRUE(weak.Expired());
}
