# These loop forever by design (watched by hand for memory growth),
# so they are built but deliberately NOT registered with add_test().
#
# Crude, and stupid as shit, but effective.
#
# TODO(Adam): Convert these to unit tests soon!
foreach(test Ref Scope WeakRef)
    ilm_add_program(Test-${test}MemoryLeak Test-${test}MemoryLeak/main.cpp)
endforeach()
