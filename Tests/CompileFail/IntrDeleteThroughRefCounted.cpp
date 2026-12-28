#include <Ilm/Ilm.hpp>


struct Type final : ilm::intr::RefCounted<Type>
{
};

int main()
{
    ilm::intr::RefCounted<Type>* a = new Type;
    delete a;

    return 0;
}
