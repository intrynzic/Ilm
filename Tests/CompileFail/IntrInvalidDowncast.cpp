#include <Ilm/Ilm.hpp>


struct Base : ilm::intr::RefCounted<Base>
{
    virtual ~Base() = default;
};

struct Derived final : Base
{
};

int main()
{
    auto base                       = ilm::intr::CreateRef<Base>();
    ilm::intr::Ref<Derived> derived = base;
    (void)derived;

    return 0;
}
