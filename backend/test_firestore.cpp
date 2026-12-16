
#include <iostream>
#include <vector>

#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "scheduler.hpp"

int main()
{
    // Get Firebase access token.
    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Firebase authentication failed." << std::endl;
        return 1;
    }

    std::cout << "Firebase authentication successful!" << std::endl;

    std::string sellerId;
    std::string promotionId;

    std::cout << "\nEnter Seller ID: ";
    std::getline(std::cin, sellerId);

    std::cout << "Enter Promotion ID: ";
    std::getline(std::cin, promotionId);

    // Load ticket assignments.
    std::vector<TicketAssignment> assignments;

    bool success = loadPromotionTicketAssignments(
        token,
        sellerId,
        promotionId,
        assignments);

    if (!success)
    {
        std::cout << "\nCould not load ticket assignments."
                  << std::endl;
        return 1;
    }

    std::cout << "\nTotal assignments: "
              << assignments.size() << std::endl;

    for (const auto &assignment : assignments)
    {
        std::cout << "\nRegistration ID: "
                  << assignment.registrationId;

        std::cout << "\nCustomer ID: "
                  << assignment.customerId;

        std::cout << "\nTicket Number: "
                  << assignment.ticketNumber;

        std::cout << "\nBranch ID: "
                  << assignment.branchId;

        std::cout << "\nGroup Number: "
                  << assignment.groupNumber << "\n";
    }

    return 0;
}

