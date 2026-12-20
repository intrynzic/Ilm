import ilm;
import std;


int main(int argc, char** argv)
{
    // Use Ilm's types to verify module-linkage
    auto s = ilm::CreateScope<int>(21);
    auto r = ilm::CreateRef<int>(42);
    auto w = r;
    auto u = ilm::UnsafeRefCast<int>(r);

    std::println("=================== BuildModule Test ===================");
    std::println("ilm::Scope: {}.", *s);
    std::println("ilm::Ref: {}.", *r);
    s.Release();
}
