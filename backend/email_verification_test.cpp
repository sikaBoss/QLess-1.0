
#include <iostream>
#include "firebase_auth.hpp"

int main()
{
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        std::cout << "Failed to load credentials." << std::endl;
        return 1;
    }

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Failed to get access token." << std::endl;
        return 1;
    }

    std::string customerId;
    std::string customerEmail;

    std::cout << "Enter customer Firebase UID: ";
    std::getline(std::cin, customerId);

    std::cout << "Enter customer email: ";
    std::getline(std::cin, customerEmail);

    bool verified = verifyCustomerEmail(
        token,
        customerId,
        customerEmail);

    if (verified)
    {
        std::cout << "EMAIL VERIFIED SUCCESSFULLY!" << std::endl;
    }
    else
    {
        std::cout << "EMAIL VERIFICATION FAILED!" << std::endl;
    }

    return 0;
}
