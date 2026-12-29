#pragma once
#include <Ilm/Ilm.hpp>
#include <atomic>
#include <cstdint>
#include <stdexcept>


namespace test
{
    struct Lifetime
    {
        static inline std::atomic_int constructions = 0;
        static inline std::atomic_int destructions  = 0;
        static inline std::atomic_int alive         = 0;
        int payload                                 = 0;

        explicit Lifetime(int v) noexcept
            : payload(v)
        {
            ++constructions;
            ++alive;
        }

        Lifetime() noexcept
        {
            ++constructions;
            ++alive;
        }

        virtual ~Lifetime() noexcept
        {
            ++destructions;
            --alive;
        }

        Lifetime(const Lifetime&)            = delete;
        Lifetime& operator=(const Lifetime&) = delete;

        static void Reset() noexcept
        {
            constructions = 0;
            destructions  = 0;
            alive         = 0;
        }
    };

    struct Base
    {
        static inline int destructions = 0;
        virtual ~Base() noexcept { ++destructions; }
        int baseValue = 11;
    };

    struct Derived : Base
    {
        static inline int destructions = 0;
        ~Derived() noexcept override { ++destructions; }
        int derivedValue = 29;
    };

    struct Other final : Base
    {
        int otherValue = 47;
    };

    struct Prefix
    {
        virtual ~Prefix() noexcept = default;
        std::uint64_t prefix       = 3;
    };

    struct MultipleInheritance final : Prefix, Base
    {
        static inline int destructions = 0;
        ~MultipleInheritance() noexcept override { ++destructions; }
    };

    struct alignas(128) OverAligned
    {
        std::uint64_t value = 0x123456789abcdef0ULL;
    };

    struct ThrowingConstructor
    {
        ThrowingConstructor() { throw std::runtime_error("construction failed"); }
    };

    struct NoDefault
    {
        explicit NoDefault(int v)
            : value(v)
        {
        }

        int value;
    };

    // Deliberately non-virtual destructor.
    // Deleting through a NonVirtualBase* is UB.
    struct NonVirtualBase
    {
        int a = 1;
    };

    struct NonVirtualDerived : NonVirtualBase
    {
        static inline int destructions = 0;
        ~NonVirtualDerived() { ++destructions; }
        int b = 2;
    };

    // Thread-safe lifetime counter for concurrency tests.
    struct Atomic
    {
        static inline std::atomic<int> destructions = 0;
        int value                                   = 42;

        ~Atomic()
        {
            value = -1;  // Makes use-after-destroy visible
            (void)destructions.fetch_add(1, std::memory_order_relaxed);
        }
    };

    struct Owner
    {
        Lifetime life;
        int member = 7;
    };

    struct IntrusiveBase : public ilm::intr::RefCounted<IntrusiveBase>
    {
        virtual ~IntrusiveBase() = default;
        int Value                = 21;
    };

    struct IntrusiveDerived : public IntrusiveBase
    {
        ~IntrusiveDerived() = default;
        int DerivedValue    = 29;
    };

    struct IntrusiveOther final : IntrusiveBase
    {
        constexpr IntrusiveOther(int value) noexcept
            : OtherValue(value)
        {
        }

        constexpr IntrusiveOther() = default;

        int OtherValue = 47;
    };
}  // namespace test
