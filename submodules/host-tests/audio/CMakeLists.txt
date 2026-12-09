enable_language(CXX)
add_executable(wavert_refill_test wavert-refill-test.cpp)
add_test(NAME audio.wavert_refill COMMAND wavert_refill_test)
