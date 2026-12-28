foreach(example IntrusiveRef Ref Scope WeakRef)
    ilm_add_program(
        Example-${example}
        Example-${example}/main.cpp
    )
    set_target_properties(
        Example-${example}
        PROPERTIES
            FOLDER
            "Examples"
    )

    # NOTE(Adam): Excluded these from main tests since they call
    # std::cin.get() before exiting - they hang forever.
    #
    # Smoke test: each example must run and exit cleanly.
    # add_test(NAME Example-${example} COMMAND Example-${example})
    # set_tests_properties(Example-${example} PROPERTIES TIMEOUT 30)
endforeach()
