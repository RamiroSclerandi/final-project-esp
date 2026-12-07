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

void test_static_address_empty_ip_means_dhcp(void)
{
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::DHCP,
                      AddressValidation::checkStaticAddress("", "", ""));
    // A leftover mask or gateway without an IP does not matter.
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::DHCP,
                      AddressValidation::checkStaticAddress(nullptr, "255.255.255.0", "x"));
}

void test_static_address_accepts_ip_and_mask_without_gateway(void)
{
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::VALID,
                      AddressValidation::checkStaticAddress("10.10.0.2", "255.255.255.0", ""));
    TEST_ASSERT_EQUAL(
        AddressValidation::StaticAddress::VALID,
        AddressValidation::checkStaticAddress("10.10.0.2", "255.255.255.0", "10.10.0.1"));
}

void test_static_address_requires_a_mask(void)
{
    // The direct-cable test: a static IP without a mask must never fall back to DHCP silently.
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::MISSING_MASK,
                      AddressValidation::checkStaticAddress("10.10.0.2", "", ""));
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::MISSING_MASK,
                      AddressValidation::checkStaticAddress("10.10.0.2", nullptr, nullptr));
}

void test_static_address_rejects_an_invalid_mask(void)
{
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::INVALID_MASK,
                      AddressValidation::checkStaticAddress("10.10.0.2", "255.0.255.0", ""));
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::INVALID_MASK,
                      AddressValidation::checkStaticAddress("10.10.0.2", "255.255.255", ""));
}

void test_static_address_rejects_an_invalid_ip_or_gateway(void)
{
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::INVALID_IP,
                      AddressValidation::checkStaticAddress("10.10.0.256", "255.255.255.0", ""));
    TEST_ASSERT_EQUAL(
        AddressValidation::StaticAddress::INVALID_GATEWAY,
        AddressValidation::checkStaticAddress("10.10.0.2", "255.255.255.0", "10.10.0"));
}

void test_parse_address_rejects_the_zero_host(void)
{
    // 0.0.0.0 means "no address": never valid for the meter or a W5500 static IP.
    uint8_t octets[4] = {9, 9, 9, 9};
    TEST_ASSERT_FALSE(
        AddressValidation::parseAddress("0.0.0.0", AddressValidation::AddressRole::HOST, octets));
    TEST_ASSERT_EQUAL_UINT8(9, octets[0]);
    TEST_ASSERT_TRUE(
        AddressValidation::parseAddress("10.10.0.1", AddressValidation::AddressRole::HOST, octets));
}

void test_parse_address_allows_a_zero_gateway(void)
{
    uint8_t octets[4];
    TEST_ASSERT_TRUE(AddressValidation::parseAddress(
        "0.0.0.0", AddressValidation::AddressRole::GATEWAY, octets));
}

void test_parse_address_requires_a_contiguous_mask(void)
{
    uint8_t octets[4];
    TEST_ASSERT_TRUE(AddressValidation::parseAddress("255.255.255.0",
                                                     AddressValidation::AddressRole::MASK, octets));
    TEST_ASSERT_FALSE(AddressValidation::parseAddress(
        "255.0.255.0", AddressValidation::AddressRole::MASK, octets));
    TEST_ASSERT_FALSE(
        AddressValidation::parseAddress("0.0.0.0", AddressValidation::AddressRole::MASK, octets));
}

void test_static_address_rejects_the_zero_ip(void)
{
    TEST_ASSERT_EQUAL(AddressValidation::StaticAddress::INVALID_IP,
                      AddressValidation::checkStaticAddress("0.0.0.0", "255.255.255.0", ""));
    TEST_ASSERT_EQUAL(
        AddressValidation::StaticAddress::VALID,
        AddressValidation::checkStaticAddress("10.10.0.2", "255.255.255.0", "0.0.0.0"));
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
    RUN_TEST(test_static_address_empty_ip_means_dhcp);
    RUN_TEST(test_static_address_accepts_ip_and_mask_without_gateway);
    RUN_TEST(test_static_address_requires_a_mask);
    RUN_TEST(test_static_address_rejects_an_invalid_mask);
    RUN_TEST(test_static_address_rejects_an_invalid_ip_or_gateway);
    RUN_TEST(test_parse_address_rejects_the_zero_host);
    RUN_TEST(test_parse_address_allows_a_zero_gateway);
    RUN_TEST(test_parse_address_requires_a_contiguous_mask);
    RUN_TEST(test_static_address_rejects_the_zero_ip);
    return UNITY_END();
}
