
#include <iostream>

#include "firebase_auth.hpp"
#include "scheduler_runner.hpp"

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

    // Test promotion details.
    std::string sellerId =
        "27FK57bgZDdTonM1e8dqHDJMqPz2";

    std::string promotionId =
        "zheJ96SikOmCASaibjTO";

    std::cout << "\nStarting automatic ticket scheduler..."
              << std::endl;

    if (!runPromotionScheduler(
            token,
            sellerId,
            promotionId))
    {
        std::cout << "\nSCHEDULER FAILED."
                  << std::endl;
        return 1;
    }

    std::cout << "\nSCHEDULER COMPLETED SUCCESSFULLY!"
              << std::endl;

    return 0;
}
