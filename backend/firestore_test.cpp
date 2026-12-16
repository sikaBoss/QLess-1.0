
#include <iostream>
#include "firebase_auth.hpp"
#include "firestore.hpp"

int main()
{

    // Load Firebase credentials.
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        return 1;
    }

    std::cout << "\nTesting Firestore connection...\n"
              << std::endl;

    // Connect to Firestore.
    if (!testFirestoreConnection())
    {
        std::cout << "\nFirestore test failed." << std::endl;
        return 1;
    }

    std::cout << "\nQLess Firestore test passed!" << std::endl;

    return 0;
}
