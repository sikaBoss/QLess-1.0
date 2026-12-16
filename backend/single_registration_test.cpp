
#include <iostream>

#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "scheduler.hpp"

int main()
{
    // Load Firebase credentials.
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        return 1;
    }

    // Get Google access token.
    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed." << std::endl;
        return 1;
    }

    // Your test registration ID.
    std::string registrationId =
        "kl0IqH8U7yOves2M2OJH";

    Registration registration;

    std::cout << "\nLoading test registration...\n"
              << std::endl;

    if (!loadRegistration(
            token,
            registrationId,
            registration))
    {
        std::cout << "Could not load registration."
                  << std::endl;
        return 1;
    }

    std::cout << "\n========== REGISTRATION DETAILS =========="
              << std::endl;

    std::cout << "Registration ID: "
              << registration.registrationId << std::endl;

    std::cout << "Customer ID: "
              << registration.customerId << std::endl;

    std::cout << "Customer Name: "
              << registration.fullName << std::endl;

    std::cout << "Status: "
              << registration.status << std::endl;

    std::cout << "Seller ID: "
              << registration.sellerId << std::endl;

    std::cout << "Promotion ID: "
              << registration.promotionId << std::endl;

    std::cout << "Branch ID: "
              << registration.branchId << std::endl;

    std::cout << "\n========== TEST COMPLETED =========="
              << std::endl;

    return 0;
}
