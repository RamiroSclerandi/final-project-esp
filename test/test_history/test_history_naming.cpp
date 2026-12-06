// SD history naming and retention: which file a record goes to, and which
// file is deleted first when the card is nearly full.
#include <string.h>
#include <unity.h>

#include "storage/HistoryNaming.h"

using HistoryNaming::CivilDate;

void setUp() {}
void tearDown() {}

static void assertDate(int32_t year, uint8_t month, uint8_t day, uint32_t epoch)
{
    const CivilDate date = HistoryNaming::civilDateFromEpoch(epoch);
    TEST_ASSERT_EQUAL_INT32(year, date.year);
    TEST_ASSERT_EQUAL_UINT8(month, date.month);
    TEST_ASSERT_EQUAL_UINT8(day, date.day);
}

void test_civil_date_at_epoch_zero(void)
{
    assertDate(1970, 1, 1, 0);
    assertDate(1970, 1, 1, 86399);
    assertDate(1970, 1, 2, 86400);
}

void test_civil_date_on_leap_days(void)
{
    assertDate(2000, 2, 29, 951782400); // 2000 is a leap year (divisible by 400)
    assertDate(2000, 3, 1, 951868800);
    assertDate(2024, 2, 29, 1709164800);
    assertDate(2100, 3, 1, 4107542400UL); // 2100 is not a leap year
}

void test_civil_date_across_year_boundaries(void)
{
    assertDate(1999, 12, 31, 946684799);
    assertDate(2000, 1, 1, 946684800);
    assertDate(2026, 12, 31, 1798761599);
    assertDate(2027, 1, 1, 1798761600);
}

void test_civil_date_at_uint32_max(void)
{
    assertDate(2106, 2, 7, 4294967295UL);
}

void test_history_path_is_dated_when_clock_synced(void)
{
    char path[HistoryNaming::PATH_BUFFER_SIZE];
    TEST_ASSERT_TRUE(HistoryNaming::formatHistoryPath(true, 951782400, 7, path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("/history/2000-02-29.jsonl", path);
}

void test_history_path_is_per_boot_when_clock_not_synced(void)
{
    char path[HistoryNaming::PATH_BUFFER_SIZE];
    TEST_ASSERT_TRUE(HistoryNaming::formatHistoryPath(false, 951782400, 42, path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("/history/boot-0000000042.jsonl", path);

    TEST_ASSERT_TRUE(HistoryNaming::formatHistoryPath(false, 0, 4294967295UL, path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("/history/boot-4294967295.jsonl", path);
}

void test_history_path_fails_on_a_small_buffer(void)
{
    char path[10] = "garbage";
    TEST_ASSERT_FALSE(HistoryNaming::formatHistoryPath(true, 0, 1, path, sizeof(path)));
    TEST_ASSERT_EQUAL_STRING("", path);
    TEST_ASSERT_FALSE(HistoryNaming::formatHistoryPath(true, 0, 1, nullptr, 0));
}

void test_base_name_strips_the_directory(void)
{
    TEST_ASSERT_EQUAL_STRING("2026-12-06.jsonl",
                             HistoryNaming::baseName("/history/2026-12-06.jsonl"));
    TEST_ASSERT_EQUAL_STRING("plain.jsonl", HistoryNaming::baseName("plain.jsonl"));
}

void test_select_returns_minus_one_for_an_empty_list(void)
{
    TEST_ASSERT_EQUAL_INT(-1, HistoryNaming::selectOldestForDeletion(nullptr, 0, nullptr));
}

void test_select_picks_the_oldest_dated_file(void)
{
    const char *names[] = {"2026-12-06.jsonl", "2025-01-31.jsonl", "2026-01-01.jsonl"};
    TEST_ASSERT_EQUAL_INT(1, HistoryNaming::selectOldestForDeletion(names, 3, nullptr));
}

void test_select_deletes_boot_files_before_dated_ones(void)
{
    const char *names[] = {"2020-01-01.jsonl", "boot-0000000012.jsonl", "boot-0000000003.jsonl"};
    TEST_ASSERT_EQUAL_INT(2, HistoryNaming::selectOldestForDeletion(names, 3, nullptr));
}

void test_select_never_picks_the_protected_file(void)
{
    const char *names[] = {"2026-12-06.jsonl", "2026-12-05.jsonl"};
    TEST_ASSERT_EQUAL_INT(0, HistoryNaming::selectOldestForDeletion(names, 2, "2026-12-05.jsonl"));

    const char *onlyToday[] = {"2026-12-06.jsonl"};
    TEST_ASSERT_EQUAL_INT(-1,
                          HistoryNaming::selectOldestForDeletion(onlyToday, 1, "2026-12-06.jsonl"));
}

void test_select_ignores_unrelated_names(void)
{
    const char *names[] = {"notes.txt",
                           "2026-1-01.jsonl",
                           "boot-12.jsonl",
                           "2026-12-06.jsonl.bak",
                           "System Volume Information",
                           "",
                           nullptr,
                           "2026-12-06.jsonl"};
    TEST_ASSERT_EQUAL_INT(7, HistoryNaming::selectOldestForDeletion(names, 8, nullptr));

    const char *noneEligible[] = {"notes.txt", "boot-abcdefghij.jsonl"};
    TEST_ASSERT_EQUAL_INT(-1, HistoryNaming::selectOldestForDeletion(noneEligible, 2, nullptr));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_civil_date_at_epoch_zero);
    RUN_TEST(test_civil_date_on_leap_days);
    RUN_TEST(test_civil_date_across_year_boundaries);
    RUN_TEST(test_civil_date_at_uint32_max);
    RUN_TEST(test_history_path_is_dated_when_clock_synced);
    RUN_TEST(test_history_path_is_per_boot_when_clock_not_synced);
    RUN_TEST(test_history_path_fails_on_a_small_buffer);
    RUN_TEST(test_base_name_strips_the_directory);
    RUN_TEST(test_select_returns_minus_one_for_an_empty_list);
    RUN_TEST(test_select_picks_the_oldest_dated_file);
    RUN_TEST(test_select_deletes_boot_files_before_dated_ones);
    RUN_TEST(test_select_never_picks_the_protected_file);
    RUN_TEST(test_select_ignores_unrelated_names);
    return UNITY_END();
}
