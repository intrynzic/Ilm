#include <Ilm/Ilm.hpp>


int main()
{
    auto p = ilm::CreateRef<int>(1);
    auto u = ilm::UnsafeRefCast(p);
    u      = p;

    return 0;
}
