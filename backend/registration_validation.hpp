#ifndef REGISTRATION_VALIDATION_HPP
#define REGISTRATION_VALIDATION_HPP

#include <string>
#include "scheduler.hpp"

// Checks whether a customer registration is valid.
bool validateRegistration(
    const Registration &registration,
    const Promotion &promotion,
    const std::string &accessToken);
#endif
