// test_sdr_read_guard.cpp - GL-0182: the stream error budget
//
// g++ -std=c++17 -I../src test_sdr_read_guard.cpp -o test_sdr_read_guard

#include <cstdint>
#include <iostream>
#include "../src/sdr/sdr_read_guard.hpp"

static int failures = 0;

#define ASSERT_TRUE(condition) \
    do { if (!(condition)) { \
        std::cout << "ASSERT FAILED at line " << __LINE__ << ": " \
                  << #condition << std::endl; \
        ++failures; return false; } } while (0)

static bool test_abort_at_budget ()
{
    std::cout << "Testing: abort once the budget is spent..." << std::endl;
    CSDRReadGuard guard;
    // the first bad read opens the window; 2 s of nothing but errors
    // must abort
    ASSERT_TRUE(guard.note(-2, 1000000));
    ASSERT_TRUE(guard.note(-2, 2999999));
    ASSERT_TRUE(!guard.note(-2, 3000001));
    return true;
}

static bool test_samples_reset_budget ()
{
    std::cout << "Testing: a delivering read resets the window..." << std::endl;
    CSDRReadGuard guard;
    ASSERT_TRUE(guard.note(-2, 1000000));
    ASSERT_TRUE(guard.note(-2, 2999999));
    ASSERT_TRUE(guard.note(8192, 3000000));   // samples reset the window
    // the reset window opens at the next bad read - the budget needs a
    // fresh 2 s of errors before it aborts again
    ASSERT_TRUE(guard.note(-2, 4999999));
    ASSERT_TRUE(guard.note(-2, 6999998));
    ASSERT_TRUE(!guard.note(-2, 7000000));
    return true;
}

static bool test_transient_errors_no_abort ()
{
    std::cout << "Testing: sparse errors over >2 s never abort..." << std::endl;
    CSDRReadGuard guard;
    // errors spread over 8 s, each followed by samples: the budget
    // never fills
    int64_t t = 0;
    for (int i = 0; i < 10; ++i)
    {
        ASSERT_TRUE(guard.note(-2, t));   t += 400000;
        ASSERT_TRUE(guard.note(8192, t)); t += 400000;
    }
    return true;
}

static bool test_zero_returns_feed_budget ()
{
    std::cout << "Testing: zero-sample returns fill the budget too..." << std::endl;
    CSDRReadGuard guard;
    ASSERT_TRUE(guard.note(0, 1000000));
    ASSERT_TRUE(guard.note(0, 2999999));
    ASSERT_TRUE(!guard.note(0, 3000001));
    return true;
}

int main ()
{
    if (!test_abort_at_budget())         return 1;
    if (!test_samples_reset_budget())    return 1;
    if (!test_transient_errors_no_abort()) return 1;
    if (!test_zero_returns_feed_budget())  return 1;

    std::cout << "ALL TESTS PASSED" << std::endl;
    return 0;
}
