// Detects when the stored NVS config expects a sensor that the board has no
// pin for (e.g. a DHT22 enabled on a XIAO, which wires no DHT data line): the
// sensor must be skipped with a warning instead of being driven on pin -1.
#include <unity.h>

#include "core/SensorWiring.h"

void setUp() {}
void tearDown() {}

void test_not_configured_is_never_a_mismatch(void)
{
    TEST_ASSERT_FALSE(SensorWiring::isConfiguredButUnwired(-1, false));
    TEST_ASSERT_FALSE(SensorWiring::isConfiguredButUnwired(4, false));
}

void test_configured_and_wired_is_not_a_mismatch(void)
{
    TEST_ASSERT_FALSE(SensorWiring::isConfiguredButUnwired(4, true));
}

void test_gpio_zero_counts_as_wired(void)
{
    TEST_ASSERT_FALSE(SensorWiring::isConfiguredButUnwired(0, true));
}

void test_configured_without_pin_is_a_mismatch(void)
{
    TEST_ASSERT_TRUE(SensorWiring::isConfiguredButUnwired(-1, true));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_not_configured_is_never_a_mismatch);
    RUN_TEST(test_configured_and_wired_is_not_a_mismatch);
    RUN_TEST(test_gpio_zero_counts_as_wired);
    RUN_TEST(test_configured_without_pin_is_a_mismatch);
    return UNITY_END();
}
