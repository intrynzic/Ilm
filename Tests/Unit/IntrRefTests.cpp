#include "TestSupport.hpp"
#include <Ilm/Ilm.hpp>
#include <gtest/gtest.h>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>


namespace
{
    namespace intr = ilm::intr;

    struct Counted final : intr::RefCounted<Counted>
    {
        test::Lifetime Life;
        int Value = 7;

        Counted() = default;
        explicit Counted(int v)
            : Value(v)
        {
        }
    };

    struct Node : intr::RefCounted<Node>
    {
        static inline int Destructions = 0;
        virtual ~Node() { ++Destructions; }
    };

    struct Leaf final : Node
    {
        static inline int Destructions = 0;
        ~Leaf() override { ++Destructions; }
    };

    struct Offset
    {
        virtual ~Offset()     = default;
        std::uint64_t Padding = 3;
    };

    // Node is deliberately not the first base, so conversions must adjust the pointer.
    struct Multi final : Offset, Node
    {
    };

    struct alignas(128) Aligned final : intr::RefCounted<Aligned>
    {
    };

    struct Throwing final : intr::RefCounted<Throwing>
    {
        test::Lifetime Life;
        Throwing() { throw std::runtime_error("construction failed"); }
    };

    class IntrRef : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            test::Lifetime::Reset();
            Node::Destructions = 0;
            Leaf::Destructions = 0;
        }
    };

    TEST_F(IntrRef, HandleIsOnePointerWide)
    {
        EXPECT_EQ(sizeof(intr::Ref<Counted>), sizeof(void*));
    }

    TEST_F(IntrRef, EmptyHandlesAreSafeToUse)
    {
        intr::Ref<Counted> a;
        intr::Ref<Counted> b(nullptr);
        intr::Ref<Counted> c(static_cast<Counted*>(nullptr));
        intr::Ref<Counted> copy  = a;
        intr::Ref<Counted> moved = std::move(b);
        a.Reset();
        c = nullptr;

        EXPECT_FALSE(copy);
        EXPECT_FALSE(moved.Valid());
        EXPECT_EQ(a.Raw(), nullptr);
        EXPECT_EQ(a.RefCount(), 0U);
        EXPECT_FALSE(a.Unique());
    }

    TEST_F(IntrRef, FactoryForwardsAndOwnsOnce)
    {
        {
            auto a = intr::CreateRef<Counted>(21);
            EXPECT_EQ(a->Value, 21);
            EXPECT_EQ((*a).Value, 21);
            EXPECT_EQ(a.RefCount(), 1U);
            EXPECT_TRUE(a.Unique());
        }
        EXPECT_EQ(test::Lifetime::destructions, 1);
    }

    TEST_F(IntrRef, RawPointerSharesTheExistingCount)
    {
        {
            auto a = intr::CreateRef<Counted>();
            intr::Ref<Counted> b(a.Raw());
            EXPECT_EQ(a.RefCount(), 2U);
            EXPECT_EQ(a.Raw(), b.Raw());
        }
        EXPECT_EQ(test::Lifetime::destructions, 1);
    }

    TEST_F(IntrRef, CopyAndMoveCounts)
    {
        auto a = intr::CreateRef<Counted>();
        {
            intr::Ref<Counted> b(a);
            EXPECT_EQ(a.RefCount(), 2U);
            intr::Ref<Counted> c(std::move(b));
            EXPECT_EQ(b.Raw(), nullptr);
            EXPECT_EQ(c.RefCount(), 2U);
        }
        EXPECT_TRUE(a.Unique());
    }

    TEST_F(IntrRef, AssignmentReleasesThePreviousObject)
    {
        auto a = intr::CreateRef<Counted>(1);
        auto b = intr::CreateRef<Counted>(2);
        a      = b;
        EXPECT_EQ(test::Lifetime::destructions, 1);
        EXPECT_EQ(b.RefCount(), 2U);

        auto c = intr::CreateRef<Counted>(3);
        a      = std::move(c);
        EXPECT_EQ(c.Raw(), nullptr);
        EXPECT_EQ(a->Value, 3);
        EXPECT_TRUE(b.Unique());
    }

    TEST_F(IntrRef, SelfAssignmentRemainsValid)
    {
        auto a      = intr::CreateRef<Counted>(91);
        auto& alias = a;
        a           = alias;
        a           = std::move(alias);
        ASSERT_TRUE(a.Valid());
        EXPECT_EQ(a->Value, 91);
        EXPECT_TRUE(a.Unique());
        EXPECT_EQ(test::Lifetime::destructions, 0);
    }

    TEST_F(IntrRef, LastOwnerDestroys)
    {
        auto a = intr::CreateRef<Counted>();
        auto b = a;
        a      = nullptr;
        EXPECT_EQ(test::Lifetime::destructions, 0);
        b.Reset();
        EXPECT_EQ(test::Lifetime::destructions, 1);
        EXPECT_EQ(test::Lifetime::alive, 0);
    }

    TEST_F(IntrRef, ResetAndSwap)
    {
        auto a = intr::CreateRef<Counted>(1);
        auto b = intr::CreateRef<Counted>(2);
        a.Swap(b);
        EXPECT_EQ(a->Value, 2);
        EXPECT_EQ(b->Value, 1);
        a.Swap(a);
        EXPECT_TRUE(a.Unique());

        a.Reset(b.Raw());
        EXPECT_EQ(test::Lifetime::destructions, 1);
        EXPECT_EQ(b.RefCount(), 2U);
        a.Reset(a.Raw());
        EXPECT_EQ(b.RefCount(), 2U);
    }

    TEST_F(IntrRef, DerivedToBaseSharesOneCountAndDestroysDerived)
    {
        {
            auto leaf = intr::CreateRef<Leaf>();
            intr::Ref<Node> node(leaf);
            intr::Ref<Node> assigned;
            assigned = leaf;
            EXPECT_EQ(leaf.RefCount(), 3U);

            intr::Ref<Node> moved(std::move(leaf));
            EXPECT_EQ(leaf.Raw(), nullptr);
            EXPECT_EQ(moved.RefCount(), 3U);
        }
        EXPECT_EQ(Node::Destructions, 1);
        EXPECT_EQ(Leaf::Destructions, 1);
    }

    TEST_F(IntrRef, MultipleInheritanceAdjustsThePointer)
    {
        {
            auto multi = intr::CreateRef<Multi>();
            intr::Ref<Node> node(multi);
            EXPECT_EQ(node.Raw(), static_cast<Node*>(multi.Raw()));
            multi.Reset();
            EXPECT_EQ(Node::Destructions, 0);
        }
        EXPECT_EQ(Node::Destructions, 1);
    }

    TEST_F(IntrRef, OverAlignedObject)
    {
        auto a = intr::CreateRef<Aligned>();
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(a.Raw()) % alignof(Aligned), 0U);
    }

    TEST_F(IntrRef, ConstructorExceptionPropagatesWithoutLeaking)
    {
        EXPECT_THROW((void)intr::CreateRef<Throwing>(), std::runtime_error);
        EXPECT_EQ(test::Lifetime::alive, 0);
    }

    // ---------- Concurrency (run with TSan for full value) ----------

    TEST_F(IntrRef, ConcurrentCopiesDestroyExactlyOnce)
    {
        constexpr int THREADS = 8;
        constexpr int COPIES  = 5000;
        {
            auto owner = intr::CreateRef<Counted>();
            std::vector<std::thread> threads;
            for (int t = 0; t < THREADS; ++t)
            {
                threads.emplace_back(
                    [local = owner]()
                    {
                        for (int i = 0; i < COPIES; ++i)
                        {
                            intr::Ref<Counted> copy = local;
                            EXPECT_EQ(copy->Value, 7);
                        }
                    }
                );
            }
            owner.Reset();  // The last release happens on a worker.
            for (auto& thread : threads)
                thread.join();
        }
        EXPECT_EQ(test::Lifetime::destructions, 1);
    }
}  // namespace
