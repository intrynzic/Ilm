foreach(example Ref Scope WeakRef)
    ilm_add_program(Example-${example} Example-${example}/main.cpp)

    # Smoke test: each example must run and exit cleanly.
    add_test(NAME Example-${example} COMMAND Example-${example})
    set_tests_properties(Example-${example} PROPERTIES TIMEOUT 30)
endforeach()
