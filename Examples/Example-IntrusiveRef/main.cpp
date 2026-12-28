#include <Ilm/Ilm.hpp>
using namespace ilm;

#include <iostream>
#include <print>


class ExampleClass : public ilm::intr::RefCounted
{
public:
    constexpr ExampleClass(float f1, float f2, int64_t i1) noexcept
        : m_F1(f1), m_F2(f2), m_I1(i1)
    {
    }

    constexpr ExampleClass() = default;

    ~ExampleClass() noexcept { std::println("ExampleClass .dtor called on {:p}.", static_cast<void*>(this)); }

    constexpr float GetF1() const noexcept { return m_F1; }
    constexpr float GetF2() const noexcept { return m_F2; }
    constexpr int64_t GetI1() const noexcept { return m_I1; }

private:
    float m_F1;
    float m_F2;
    int64_t m_I1;
};

class BaseClass : public ilm::intr::RefCounted
{
public:
    constexpr BaseClass(int number) noexcept
        : m_Number(number)
    {
    }

    constexpr BaseClass() = default;

    virtual ~BaseClass() noexcept { std::println("BaseClass .dtor called on {:p}.", static_cast<void*>(this)); }

    virtual void DoSomething() const noexcept     = 0;
    virtual void DoSomethingElse() const noexcept = 0;

    constexpr int GetNumber() const noexcept { return m_Number; }

protected:
    int m_Number;
};

class DerivedClass final : public BaseClass
{
public:
    constexpr DerivedClass(int number) noexcept
        : BaseClass(number)
    {
    }

    virtual ~DerivedClass() noexcept { std::println("DerivedClass .dtor called on {:p}.", static_cast<void*>(this)); }

    virtual void DoSomething() const noexcept override
    {
        std::println("DerivedClass::DoSomething() called on {:p}.", static_cast<const void*>(this));
    }

    virtual void DoSomethingElse() const noexcept override
    {
        std::println("DerivedClass::DoSomethingElse() called on {:p}.", static_cast<const void*>(this));
    }
};

int main(int argc, char** argv)
{
    std::println("----------------------------------------------------------------");
    std::println("Example-IntrusiveRef");
    std::println("----------------------------------------------------------------\n");

    // Creates a reference-counted pointer to the intrusively-counted type 'ExampleClass'.
    auto iref = ilm::intr::CreateRef<ExampleClass>(23.5f, 19.2f, INT64_MAX);

    // Retrieve the reference count (use_count) of the pointer
    std::println("iref  ref-count: {}.", iref.RefCount());

    // Increment the ref count by assigning it to a new object
    // Ref<ExampleClass> constructedRefCopy = constructedRef;
    // std::cout << "constructedRef ref-count after new assignment: " << constructedRef.RefCount() << '\n';

    // Access the data of ref
    std::println("iref F1: {}.", iref->GetF1());
    std::println("iref F2: {}.", iref->GetF2());
    std::println("iref I1: {}.", iref->GetI1());

    // When releasing the reference held by constructedRefCopy, the underlying data pointed to by constructedRef does
    // not get free'd yet since the reference count hasn't yet hit 0
    // constructedRefCopy = nullptr;
    // std::cout << "constructedRef ref-count after release: " << constructedRef.RefCount() << '\n';

    // Once we release the reference held by constructedRef, the reference count will hit 0 and the data will be free'd
    // constructedRef = nullptr;

#ifdef NON_INTRUSIVE

    // Create a new ref of type 'BaseClass' that actually points to a 'DerivedClass'
    Ref<BaseClass> baseClassRef = CreateRef<DerivedClass>(21);
    baseClassRef->DoSomething();
    baseClassRef->DoSomethingElse();
    std::cout << "baseClassRef Number: " << baseClassRef->GetNumber() << '\n';

    // Calling Reset will decrement the reference count, in this instance since this pointer is unique (only holds 1
    // reference) the count will hit 0 and the memory will be free'd. This will call the DerivedClass's and BaseClass's
    // destructors.
    baseClassRef.Reset();

    // When 'scopedRef' falls out of scope, the reference count on this object will hit 0 causing it to be free'd.
    {
        auto scopedRef = CreateRef<ExampleClass>(22.0f, -65.0f, INT64_MIN);
        std::cout << "scopedRef address: " << scopedRef << '\n';
        std::cout << "scopedRef F1: " << scopedRef->GetF1() << '\n';
        std::cout << "scopedRef F2: " << scopedRef->GetF2() << '\n';
        std::cout << "scopedRef I1: " << scopedRef->GetI1() << '\n';
    }

    // Create a ref to an int and print the int by dereferencing the smart pointer.
    Ref<int> intRef = CreateRef<int>(11);
    std::cout << "intRef: " << *intRef << '\n';
    std::cout << "intRef address: " << intRef << '\n';

#endif

    std::cin.get();
    return 0;
}
