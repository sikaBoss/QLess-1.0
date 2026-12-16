
#include <iostream>
#include "firebase_auth.hpp"
#include "firestore.hpp"

int main()
{
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        std::cout << "Failed to load Firebase credentials." << std::endl;
        return 1;
    }

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Failed to obtain access token." << std::endl;
        return 1;
    }

    Registration registration;

    if (loadRegistration(
            token,
            "k8TKUC5iqcHVOcLKTwFl",
            registration))
    {
        std::cout << "\nREGISTRATION LOADED SUCCESSFULLY!\n";

        std::cout << "Registration ID: "
                  << registration.registrationId << std::endl;

        std::cout << "Customer ID: "
                  << registration.customerId << std::endl;

        std::cout << "Customer Name: "
                  << registration.fullName << std::endl;

        std::cout << "Email: "
                  << registration.email << std::endl;

        std::cout << "Branch ID: "
                  << registration.branchId << std::endl;

        std::cout << "Status: "
                  << registration.status << std::endl;
    }
    else
    {
        std::cout << "FAILED TO LOAD REGISTRATION." << std::endl;
    }

    return 0;
}
