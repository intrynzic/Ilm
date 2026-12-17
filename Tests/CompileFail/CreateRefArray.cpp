#include <Ilm/Ilm.hpp>


int main()
{
    auto a = ilm::CreateRef<int[]>(4);
    (void)a;

    return 0;
}
