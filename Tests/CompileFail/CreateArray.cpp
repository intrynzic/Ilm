#include <Ilm/Ilm.hpp>


int main()
{
    auto a = ilm::CreateScope<int[]>(4);
    (void)a;

    return 0;
}
