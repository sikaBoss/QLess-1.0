
#include <iostream>
#include <string>

#include "firebase_auth.hpp"

int main()
{
    std::string idToken;
    std::string customerId;
    std::string webApiKey;

    std::cout << "Enter Firebase ID token: ";
    std::getline(std::cin, idToken);

    std::cout << "Enter expected customer UID: ";
    std::getline(std::cin, customerId);

    std::cout << "Enter Firebase Web API key: ";
    std::getline(std::cin, webApiKey);

    bool verified = verifyFirebaseIdToken(
        idToken,
        customerId,
        webApiKey);

    if (verified)
    {
        std::cout << "ID TOKEN VERIFIED SUCCESSFULLY!" << std::endl;
    }
    else
    {
        std::cout << "ID TOKEN VERIFICATION FAILED!" << std::endl;
    }

    return 0;
}

