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

    TicketAssignment assignment;

    assignment.registrationId = "CPP_TEST_REG_CONCURRENT_001";
    assignment.customerId = "CPP_TEST_CUSTOMER";
    assignment.fullName = "QLess Test Customer";
    assignment.email = "test@example.com";
    assignment.branchId = "CPP_TEST_BRANCH";
    assignment.serviceDate = "2026-12-12";
    assignment.groupNumber = 1;
    assignment.serviceStart = "08:00";
    assignment.serviceEnd = "10:00";
    assignment.arrivalTime = "07:40";
    assignment.ticketNumber = "QZT42";

    bool saved = saveTicketAssignment(
        token,
        assignment,
        "CPP_TEST_SELLER",
        "CPP_TEST_PROMOTION");

    if (saved)
    {
        std::cout << "Ticket assignment test passed!"
                  << std::endl;
    }
    else
    {
        std::cout << "Ticket assignment test failed!"
                  << std::endl;
    }

    return 0;
}