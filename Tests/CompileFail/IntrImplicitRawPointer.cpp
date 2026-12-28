#include <Ilm/Ilm.hpp>


struct Type final : ilm::intr::RefCounted<Type>
{
};

int main()
{
    ilm::intr::Ref<Type> a = static_cast<Type*>(nullptr);
    (void)a;

    return 0;
}
