#include <Ilm/Ilm.hpp>


struct Type : ilm::intr::RefCounted<Type>
{
};

int main()
{
    auto a = ilm::intr::CreateRef<Type>();
    (void)a;

    return 0;
}
