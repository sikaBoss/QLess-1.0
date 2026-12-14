
#ifndef REGISTRATION_VALIDATION_HPP
#define REGISTRATION_VALIDATION_HPP

#include <string>
#include "scheduler.hpp"

// Checks whether a customer registration is valid.
bool validateRegistration(
    const Registration &registration,
    const Promotion &promotion,
    const std::string &accessToken);

// Checks whether a time falls within the registration window.
// Opening time is inclusive; closing time is exclusive.
// Supports overnight schedules.
inline bool isWithinRegistrationHours(
    const std::string &openingTime,
    const std::string &closingTime,
    const std::string &registeredTime)
{
    if (openingTime == closingTime)
        return false;

    bool overnight = openingTime > closingTime;

    if (overnight)
    {
        return registeredTime >= openingTime ||
               registeredTime < closingTime;
    }

    return registeredTime >= openingTime &&
           registeredTime < closingTime;
}

#endif
