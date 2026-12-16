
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
        return 1;

    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
        return 1;

    std::string documentPath =
        "registrations/k8TKUC5iqcHVOcLKTwFl";

    json documentData;
    bool documentExists = false;

    readDocumentInTransaction(
        token,
        documentPath,
        transactionId,
        documentData,
        documentExists);

    if (documentExists)
    {
        std::cout << "Registration document read successfully!"
                  << std::endl;
        if (rollbackFirestoreTransaction(token, transactionId))
        {
            std::cout << "Transaction rollback test passed!"
                      << std::endl;
        }
        else
        {
            std::cout << "Transaction rollback test failed!"
                      << std::endl;
        }
    }
    else
    {
        std::cout << "Registration document was not found, or the read failed."
                  << std::endl;
    }

    return 0;
}
