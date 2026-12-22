find_package(Threads REQUIRED)

ilm_add_program(
    Benchmark_Ref_shared_ptr
    Benchmark_Ref_shared_ptr/main.cpp
)
target_link_libraries(
    Benchmark_Ref_shared_ptr
    PRIVATE
        Threads::Threads
)
set_target_properties(
    Benchmark_Ref_shared_ptr
    PROPERTIES
        FOLDER "Benchmarks"
)
