
#include <iostream>
#include <algorithm>
#include <cstdio>
#include <string>

#include "registration_validation.hpp"
#include "firestore.hpp"
#include "firebase_auth.hpp"

// Convert a date into a number for date comparisons.
long long validationDateToDays(int year, unsigned month, unsigned day)
{
    year -= month <= 2;

    const int era =
        (year >= 0 ? year : year - 399) / 400;

    const unsigned yearOfEra = year - era * 400;

    const unsigned adjustedMonth =
        month > 2 ? month - 3 : month + 9;

    const unsigned dayOfYear =
        (153 * adjustedMonth + 2) / 5 + day - 1;

    const unsigned dayOfEra =
        yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;

    return era * 146097LL + dayOfEra;
}

// Convert a date back into YYYY-MM-DD format.
std::string validationDaysToDate(long long totalDays)
{
    const long long era =
        (totalDays >= 0 ? totalDays : totalDays - 146096) / 146097;

    const unsigned dayOfEra = totalDays - era * 146097;

    const unsigned yearOfEra =
        (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;

    int year = yearOfEra + era * 400;

    const unsigned dayOfYear =
        dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);

    const unsigned monthPart = (5 * dayOfYear + 2) / 153;

    const unsigned day =
        dayOfYear - (153 * monthPart + 2) / 5 + 1;

    const unsigned month =
        monthPart < 10 ? monthPart + 3 : monthPart - 9;

    year += month <= 2;

    char result[11];

    std::snprintf(
        result,
        sizeof(result),
        "%04d-%02u-%02u",
        year,
        month,
        day);

    return std::string(result);
}

// Check that a date is a real calendar date.
bool validDate(const std::string &date)
{
    if (date.size() != 10 ||
        date[4] != '-' ||
        date[7] != '-')
    {
        return false;
    }

    int year, month, day;

    if (std::sscanf(
            date.c_str(),
            "%4d-%2d-%2d",
            &year,
            &month,
            &day) != 3)
    {
        return false;
    }

    if (month < 1 || month > 12 ||
        day < 1 || day > 31)
    {
        return false;
    }

    long long days =
        validationDateToDays(year, month, day);

    return validationDaysToDate(days) == date;
}

// Check that a time uses valid HH:MM format.
bool validTime(const std::string &time)
{
    if (time.size() != 5 || time[2] != ':')
        return false;

    int hour, minute;

    if (std::sscanf(
            time.c_str(),
            "%2d:%2d",
            &hour,
            &minute) != 2)
    {
        return false;
    }

    return hour >= 0 && hour <= 23 &&
           minute >= 0 && minute <= 59;
}

// Validate a customer's registration.
bool validateRegistration(
    const Registration &registration,
    const Promotion &promotion,
    const std::string &accessToken)
{
    // CHECK 1: Required customer information.
    if (registration.customerId.empty() ||
        registration.fullName.empty() ||
        registration.email.empty() ||
        registration.registrationId.empty())
    {
        std::cout << "Rejected: Missing customer information."
                  << std::endl;
        return false;
    }

    // CHECK 2: Customer email must be verified in Firebase Authentication.
    if (!verifyCustomerEmail(
            accessToken,
            registration.customerId,
            registration.email))
    {
        std::cout << "Rejected: Customer email is not verified or does not match." << std::endl;
        return false;
    }

    // CHECK 2: Registration must be active.
    if (registration.status != "registered")
    {
        std::cout << "Rejected: Registration is not active."
                  << std::endl;
        return false;
    }

    // CHECK 3: Seller must match.
    if (registration.sellerId != promotion.sellerId)
    {
        std::cout << "Rejected: Seller ID does not match."
                  << std::endl;
        return false;
    }

    // CHECK 4: Promotion must match.
    if (registration.promotionId != promotion.promotionId)
    {
        std::cout << "Rejected: Promotion ID does not match."
                  << std::endl;
        return false;
    }

    // CHECK 5: Promotion code must match.
    if (registration.promoID != promotion.promoID)
    {
        std::cout << "Rejected: Promotion code does not match."
                  << std::endl;
        return false;
    }

    // CHECK 6: Branch must participate.
    bool branchFound =
        std::find(
            promotion.branchIds.begin(),
            promotion.branchIds.end(),
            registration.branchId) != promotion.branchIds.end();

    if (!branchFound)
    {
        std::cout << "Rejected: Branch is not part of this promotion."
                  << std::endl;
        return false;
    }

    // CHECK 7: Branch must actually exist in Firestore.
    Branch branch;

    if (!loadBranch(
            accessToken,
            registration.sellerId,
            registration.branchId,
            branch))
    {
        std::cout << "Rejected: Branch does not exist in Firestore." << std::endl;
        return false;
    }

    // CHECK 7: Registration timestamp must exist.
    if (registration.registeredAt.size() < 16 ||
        registration.registeredAt[10] != 'T')
    {
        std::cout << "Rejected: Invalid registration timestamp."
                  << std::endl;
        return false;
    }

    // Extract Ghana date and time from the UTC timestamp.
    std::string registeredDate =
        registration.registeredAt.substr(0, 10);

    std::string registeredTime =
        registration.registeredAt.substr(11, 5);

    if (!validDate(registeredDate) ||
        !validTime(registeredTime))
    {
        std::cout << "Rejected: Invalid registration date or time."
                  << std::endl;
        return false;
    }

    // CHECK 8: Registration mode must be valid.
    if (registration.registrationMode != "manual" &&
        registration.registrationMode != "automatic")
    {
        std::cout << "Rejected: Invalid registration mode."
                  << std::endl;
        return false;
    }

    // CHECK 9: Manual registration validation.
    if (registration.registrationMode == "manual")
    {
        if (registration.manualRegistrationOverride != "open")
        {
            std::cout << "Rejected: Manual registration was closed."
                      << std::endl;
            return false;
        }
    }

    // CHECK 10: Automatic registration validation.
    if (registration.registrationMode == "automatic")
    {
        if (!validDate(registration.registrationStartDate) ||
            !validDate(registration.promotionStartDate) ||
            registration.promotionDays < 1 ||
            !validTime(registration.registrationOpeningTime) ||
            !validTime(registration.registrationClosingTime))
        {
            std::cout << "Rejected: Invalid automatic registration settings."
                      << std::endl;
            return false;
        }

        // Opening and closing times cannot be identical.
        if (registration.registrationOpeningTime ==
            registration.registrationClosingTime)
        {
            std::cout << "Rejected: Invalid registration time window."
                      << std::endl;
            return false;
        }

        // Calculate the final permitted registration date.
        int year, month, day;

        std::sscanf(
            registration.promotionStartDate.c_str(),
            "%4d-%2d-%2d",
            &year,
            &month,
            &day);

        long long promotionStart =
            validationDateToDays(year, month, day);

        long long finalRegistrationDay;

        if (registration.registrationEndPolicy == "promotionStart")
        {
            // Registration closes the day before promotion starts.
            finalRegistrationDay = promotionStart - 1;
        }
        else if (registration.registrationEndPolicy == "lastButOneDay")
        {
            // Allow registration through the final promotion day.
            finalRegistrationDay =
                promotionStart + registration.promotionDays - 1;
        }
        else
        {
            std::cout << "Rejected: Invalid registration end policy."
                      << std::endl;
            return false;
        }

        // Convert the final date into YYYY-MM-DD.
        std::string finalRegistrationDate =
            validationDaysToDate(finalRegistrationDay);

        // Check the allowed registration date range.
        // Determine whether registration runs overnight.
        bool overnight =
            registration.registrationOpeningTime >
            registration.registrationClosingTime;

        // Check whether registration falls within the allowed hours.
        if (!isWithinRegistrationHours(
                registration.registrationOpeningTime,
                registration.registrationClosingTime,
                registeredTime))
        {
            std::cout << "Rejected: Registration was outside the allowed hours."
                      << std::endl;
            return false;
        }

        // For overnight registration, early morning belongs to
        // the previous day's registration session.
        std::string effectiveRegistrationDate = registeredDate;

        if (overnight &&
            registeredTime < registration.registrationClosingTime)
        {
            int regYear, regMonth, regDay;

            std::sscanf(
                registeredDate.c_str(),
                "%4d-%2d-%2d",
                &regYear,
                &regMonth,
                &regDay);

            long long registrationDay =
                validationDateToDays(regYear, regMonth, regDay);

            effectiveRegistrationDate =
                validationDaysToDate(registrationDay - 1);
        }

        // Check the allowed registration date range.
        if (effectiveRegistrationDate < registration.registrationStartDate ||
            effectiveRegistrationDate > finalRegistrationDate)
        {
            std::cout << "Rejected: Registration was outside the allowed dates."
                      << std::endl;
            return false;
        }
    }

    std::cout << "Registration passed validation."
              << std::endl;

    return true;
}
