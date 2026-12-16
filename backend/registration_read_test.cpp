
#include <iostream>
#include <vector>

#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "scheduler.hpp"

int main()
{
    // STEP 1: Load Firebase credentials.
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        return 1;
    }

    // STEP 2: Get Google access token.
    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed." << std::endl;
        return 1;
    }

    // STEP 3: Identify the promotion.
    std::string sellerId =
        "27FK57bgZDdTonM1e8dqHDJMqPz2";

    std::string promotionId =
        "zheJ96SikOmCASaibjTO";

    // STEP 4: Load registrations.
    std::vector<Registration> registrations;

    std::cout << "\nLoading promotion registrations...\n"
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

    // STEP 5: Display registration information.
    std::cout << "\n========== REGISTRATION DETAILS =========="
              << std::endl;

    for (const Registration &customer : registrations)
    {
        std::cout << "\nCustomer: "
                  << customer.fullName << std::endl;

        std::cout << "Registration ID: "
                  << customer.registrationId << std::endl;

        std::cout << "Customer ID: "
                  << customer.customerId << std::endl;

        std::cout << "Email: "
                  << customer.email << std::endl;

        std::cout << "Status: "
                  << customer.status << std::endl;

        std::cout << "Promo ID: "
                  << customer.promoID << std::endl;

        std::cout << "Registration Mode: "
                  << customer.registrationMode << std::endl;

        std::cout << "Manual Override: "
                  << customer.manualRegistrationOverride << std::endl;

        std::cout << "Registration Start Date: "
                  << customer.registrationStartDate << std::endl;

        std::cout << "Opening Time: "
                  << customer.registrationOpeningTime << std::endl;

        std::cout << "Closing Time: "
                  << customer.registrationClosingTime << std::endl;

        std::cout << "Promotion Start Date: "
                  << customer.promotionStartDate << std::endl;

        std::cout << "Promotion Days: "
                  << customer.promotionDays << std::endl;

        std::cout << "Registration End Policy: "
                  << customer.registrationEndPolicy << std::endl;
    }

    std::cout << "\n========== TEST COMPLETED =========="
              << std::endl;

    return 0;
}
