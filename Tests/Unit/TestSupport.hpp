#pragma once
#include <atomic>
#include <cstdint>
#include <stdexcept>


namespace test
{
    struct Lifetime
    {
        inline static std::atomic_int constructions = 0;
        inline static std::atomic_int destructions = 0;
        inline static std::atomic_int alive = 0;
        int payload = 0;

        explicit Lifetime(int v) noexcept : payload(v) { ++constructions; ++alive; }
        Lifetime() noexcept { ++constructions; ++alive; }
        virtual ~Lifetime() noexcept { ++destructions; --alive; }

        Lifetime(const Lifetime&) = delete;
        Lifetime& operator=(const Lifetime&) = delete;

        static void Reset() noexcept { constructions = 0; destructions = 0; alive = 0; }
    };

    struct Base
    {
        inline static int destructions = 0;
        virtual ~Base() noexcept { ++destructions; }
        int baseValue = 11;
    };

    struct Derived : Base
    {
        inline static int destructions = 0;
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
        std::uint64_t prefix = 3;
    };

    struct MultipleInheritance final : Prefix, Base
    {
        inline static int destructions = 0;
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
        explicit NoDefault(int v) : value(v) {}
        int value;
    };
}
