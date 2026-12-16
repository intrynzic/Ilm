#include <Ilm/Ilm.hpp>


int main()
{
    ilm::Scope<int> a;
    auto b = a;
    (void)b;

    return 0;
}
