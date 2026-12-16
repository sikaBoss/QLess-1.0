
#include <iostream>
#include <vector>

#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "scheduler.hpp"

int main()
{
    // Load Firebase credentials.
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        std::cout << "Could not load Firebase credentials."
                  << std::endl;
        return 1;
    }

    // Get Google access token.
    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Could not obtain access token."
                  << std::endl;
        return 1;
    }

    // Actual seller and promotion IDs from Firestore.
    std::string sellerId =
        "27FK57bgZDdTonM1e8dqHDJMqPz2";

    std::string promotionId =
        "zheJ96SikOmCASaibjTO";

    // Store registrations in C++ structures.
    std::vector<Registration> registrations;

    std::cout << "\nLoading promotion registrations..."
              << std::endl;

    if (!loadCustomerRegistrations(
            token,
            sellerId,
            promotionId,
            registrations))
    {
        std::cout << "Registration loading failed."
                  << std::endl;
        return 1;
    }

    // Display loaded customers.
    for (const Registration &customer : registrations)
    {
        std::cout << "\nRegistration ID: "
                  << customer.registrationId << std::endl;

        std::cout << "Name: "
                  << customer.fullName << std::endl;

        std::cout << "Email: "
                  << customer.email << std::endl;

        std::cout << "Branch: "
                  << customer.branchId << std::endl;

        std::cout << "Registered At: "
                  << customer.registeredAt << std::endl;
    }

    std::cout << "\nRegistration loading test completed!"
              << std::endl;

    return 0;
}
