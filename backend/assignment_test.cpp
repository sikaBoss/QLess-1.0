
#include <iostream>
#include "firebase_auth.hpp"
#include "firestore.hpp"

int main()
{
    std::string serviceAccountPath =
        "C:/Users/user/qless-secrets/service-account.json";

    if (!loadServiceAccount(serviceAccountPath))
    {
        std::cout << "Failed to load Firebase credentials." << std::endl;
        return 1;
    }

    std::cout << "Requesting Google access token..." << std::endl;

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Failed to get access token." << std::endl;
        return 1;
    }

    std::string sellerId = "27FK57bgZDdTonM1e8dqHDJMqPz2";
    std::string promotionId = "zheJ96SikOmCASaibjTO";
    std::string registrationId = "k8TKUC5iqcHVOcLKTwFl";

    bool exists = checkTicketAssignment(
        token,
        sellerId,
        promotionId,
        registrationId);

    if (exists)
        std::cout << "Assignment exists." << std::endl;
    else
        std::cout << "Assignment does not exist (or check failed)." << std::endl;

    return 0;
}
