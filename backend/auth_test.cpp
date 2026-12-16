
#include <iostream>
#include "firebase_auth.hpp"

int main()
{

    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        return 1;
    }

    std::cout << "Requesting Google access token..." << std::endl;

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed." << std::endl;
        return 1;
    }

    std::cout << "Access token received successfully!" << std::endl;

    return 0;
}
