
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

    // Get Google access token.
    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed." << std::endl;
        return 1;
    }

    std::cout << "\nTesting Firestore document writing...\n"
              << std::endl;

    // Create test document.
    if (!createFirestoreTestDocument(token))
    {
        std::cout << "\nFirestore writing test failed."
                  << std::endl;
        return 1;
    }

    std::cout << "\nQLess Firestore writing test passed!"
              << std::endl;

    return 0;
}
