#include <Ilm/Ilm.hpp>


struct Base
{
};

struct Derived : Base
{
};

int main()
{
    ilm::Ref<Base> base;
    ilm::Ref<Derived> derived(base);
    (void)derived;

    return 0;
}
