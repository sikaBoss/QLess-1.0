
#include <iostream>
#include <vector>
#include <string>

#include "registration_validation.hpp"

struct TimeTest
{
    std::string description;
    std::string openingTime;
    std::string closingTime;
    std::string registeredTime;
    bool expected;
};

int main()
{
    std::vector<TimeTest> tests = {
        {"Opening time: 10:00 PM", "22:00", "01:00", "22:00", true},
        {"Within window: 11:30 PM", "22:00", "01:00", "23:30", true},
        {"After midnight: 12:30 AM", "22:00", "01:00", "00:30", true},
        {"Closing time: 1:00 AM", "22:00", "01:00", "01:00", false},
        {"Before opening: 9:59 PM", "22:00", "01:00", "21:59", false},
        {"Normal window: 10:00 AM", "10:00", "16:00", "10:00", true},
        {"Normal window: 4:00 PM", "10:00", "16:00", "16:00", false},
        {"Identical opening and closing", "22:00", "22:00", "22:00", false}};

    int passed = 0;

    std::cout << "\nTESTING REGISTRATION TIME WINDOWS\n";

    for (const TimeTest &test : tests)
    {
        bool result = isWithinRegistrationHours(
            test.openingTime,
            test.closingTime,
            test.registeredTime);

        bool success = result == test.expected;

        std::cout << (success ? "[PASS] " : "[FAIL] ")
                  << test.description << std::endl;

        if (success)
            passed++;
    }

    std::cout << "\nRESULT: "
              << passed << "/" << tests.size()
              << " tests passed." << std::endl;

    return passed == static_cast<int>(tests.size()) ? 0 : 1;
}
