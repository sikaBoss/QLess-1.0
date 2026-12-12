
#ifndef FIREBASE_AUTH_HPP
#define FIREBASE_AUTH_HPP

#include <string>

bool loadServiceAccount(const std::string &filePath);

std::string getFirebaseAccessToken();

bool testJWTSigning();

// Checks whether a Firebase customer has verified their email.
bool verifyCustomerEmail(
    const std::string &accessToken,
    const std::string &customerId,
    const std::string &customerEmail);

// Verifies a Firebase ID token and checks the customer's UID.
bool verifyFirebaseIdToken(
    const std::string &idToken,
    const std::string &expectedCustomerId,
    const std::string &webApiKey);

struct FirebaseUser
{
    std::string customerId;
    std::string email;
    bool emailVerified = false;
};

bool getFirebaseAuthenticatedUser(
    const std::string &idToken,
    const std::string &webApiKey,
    FirebaseUser &user);

#endif
