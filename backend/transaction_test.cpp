
#include <iostream>
#include "firebase_auth.hpp"
#include "firestore.hpp"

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

    std::string transactionId;

    if (beginFirestoreTransaction(token, transactionId))
    {
        std::cout << "Transaction ID received successfully."
                  << std::endl;
    }
    else
    {
        std::cout << "Transaction test failed." << std::endl;
        return 1;
    }

    return 0;
}
