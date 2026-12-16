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

    std::cout << "\nTesting branch reading...\n"
              << std::endl;

    if (!readBranch(
            token,
            "27FK57bgZDdTonM1e8dqHDJMqPz2",
            "5nGeo5bvSHJO19YFlYWs"))
    {
        std::cout << "\nBranch reading test failed."
                  << std::endl;
        return 1;
    }

    std::cout << "\nQLess branch reading test passed!"
              << std::endl;

    return 0;
}