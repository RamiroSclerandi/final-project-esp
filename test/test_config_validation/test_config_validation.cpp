// Allowlist validation for the network values typed in the provisioning menu:
// the meter address and port, and the optional static IP of the W5500.
#include <unity.h>

#include "config/AddressValidation.h"

void setUp() {}
void tearDown() {}

void test_parse_ipv4_accepts_a_dotted_quad(void)
{
    uint8_t octets[4] = {0, 0, 0, 0};
    TEST_ASSERT_TRUE(AddressValidation::parseIpv4("10.10.0.2", octets));
    const uint8_t expected[] = {10, 10, 0, 2};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, octets, 4);
}

void test_parse_ipv4_accepts_the_range_bounds(void)
{
    uint8_t octets[4];
    TEST_ASSERT_TRUE(AddressValidation::parseIpv4("0.0.0.0", octets));
    TEST_ASSERT_TRUE(AddressValidation::parseIpv4("255.255.255.255", octets));
    TEST_ASSERT_EQUAL_UINT8(255, octets[3]);
}

void test_parse_ipv4_rejects_an_octet_above_255(void)
{
    uint8_t octets[4];
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10.10.0.256", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("1000.1.1.1", octets));
}

void test_parse_ipv4_rejects_the_wrong_number_of_octets(void)
{
    uint8_t octets[4];
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10.10.0", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10.10.0.2.5", octets));
}

void test_parse_ipv4_rejects_empty_octets_and_stray_characters(void)
{
    uint8_t octets[4];
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10..0.2", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4(".10.0.2", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10.10.0.2.", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10.10.0.2 ", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10.10.0.-2", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("10.10.0.x", octets));
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4("0010.1.1.1", octets));
}

void test_parse_ipv4_rejects_null(void)
{
    uint8_t octets[4];
    TEST_ASSERT_FALSE(AddressValidation::parseIpv4(nullptr, octets));
}

void test_parse_port_accepts_the_range(void)
{
    uint16_t port = 0;
    TEST_ASSERT_TRUE(AddressValidation::parsePort("502", &port));
    TEST_ASSERT_EQUAL_UINT16(502, port);
    TEST_ASSERT_TRUE(AddressValidation::parsePort("1", &port));
    TEST_ASSERT_TRUE(AddressValidation::parsePort("65535", &port));
    TEST_ASSERT_EQUAL_UINT16(65535, port);
}

void test_parse_port_rejects_out_of_range_and_non_digits(void)
{
    uint16_t port = 7;
    TEST_ASSERT_FALSE(AddressValidation::parsePort("0", &port));
    TEST_ASSERT_FALSE(AddressValidation::parsePort("65536", &port));
    TEST_ASSERT_FALSE(AddressValidation::parsePort("999999", &port));
    TEST_ASSERT_FALSE(AddressValidation::parsePort("", &port));
    TEST_ASSERT_FALSE(AddressValidation::parsePort("50 2", &port));
    TEST_ASSERT_FALSE(AddressValidation::parsePort("-502", &port));
    TEST_ASSERT_FALSE(AddressValidation::parsePort(nullptr, &port));
    TEST_ASSERT_EQUAL_UINT16(7, port);
}

void test_subnet_mask_must_be_contiguous(void)
{
    const uint8_t slash24[] = {255, 255, 255, 0};
    const uint8_t slash22[] = {255, 255, 252, 0};
    const uint8_t holes[] = {255, 0, 255, 0};
    const uint8_t empty[] = {0, 0, 0, 0};
    TEST_ASSERT_TRUE(AddressValidation::isValidSubnetMask(slash24));
    TEST_ASSERT_TRUE(AddressValidation::isValidSubnetMask(slash22));
    TEST_ASSERT_FALSE(AddressValidation::isValidSubnetMask(holes));
    TEST_ASSERT_FALSE(AddressValidation::isValidSubnetMask(empty));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_parse_ipv4_accepts_a_dotted_quad);
    RUN_TEST(test_parse_ipv4_accepts_the_range_bounds);
    RUN_TEST(test_parse_ipv4_rejects_an_octet_above_255);
    RUN_TEST(test_parse_ipv4_rejects_the_wrong_number_of_octets);
    RUN_TEST(test_parse_ipv4_rejects_empty_octets_and_stray_characters);
    RUN_TEST(test_parse_ipv4_rejects_null);
    RUN_TEST(test_parse_port_accepts_the_range);
    RUN_TEST(test_parse_port_rejects_out_of_range_and_non_digits);
    RUN_TEST(test_subnet_mask_must_be_contiguous);
    return UNITY_END();
}
