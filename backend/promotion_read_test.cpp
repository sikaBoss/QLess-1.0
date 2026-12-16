#include <iostream>

#include "firebase_auth.hpp"
#include "firestore.hpp"

int main()
{
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        return 1;
    }

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed." << std::endl;
        return 1;
    }

    std::cout << "\nTesting promotion reading...\n"
              << std::endl;

    if (!readPromotion(
            token,
            "27FK57bgZDdTonM1e8dqHDJMqPz2",
            "zheJ96SikOmCASaibjTO"))
    {
        std::cout << "\nPromotion reading test failed."
                  << std::endl;
        return 1;
    }

    std::cout << "\nQLess promotion reading test passed!"
              << std::endl;

    return 0;
}
