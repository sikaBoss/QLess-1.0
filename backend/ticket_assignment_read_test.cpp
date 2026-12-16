#include <iostream>
#include <string>

#include "firebase_auth.hpp"
#include "firestore.hpp"

int main()
{
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        std::cout << "Credential loading failed!" << std::endl;
        return 1;
    }

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed!" << std::endl;
        return 1;
    }

    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
    {
        std::cout << "Could not start transaction!" << std::endl;
        return 1;
    }

    std::string documentPath =
        "sellers/CPP_TEST_SELLER/promotions/CPP_TEST_PROMOTION/"
        "tickets/WK27K";

    json documentData;
    bool documentExists = false;

    bool readSuccessful = readDocumentInTransaction(
        token,
        documentPath,
        transactionId,
        documentData,
        documentExists);

    if (!readSuccessful)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cout << "Could not read assignment!" << std::endl;
        return 1;
    }

    if (documentExists)
    {
        std::cout << "\nSaved ticket assignment:\n";
        std::cout << documentData.dump(4) << std::endl;
    }
    else
    {
        std::cout << "Assignment was not found!" << std::endl;
    }

    rollbackFirestoreTransaction(token, transactionId);

    return 0;
}