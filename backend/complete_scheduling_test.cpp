
#include <iostream>
#include <vector>

#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "scheduler.hpp"

int main()
{
    // STEP 1: Authenticate with Firebase.

    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        return 1;
    }

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed." << std::endl;
        return 1;
    }

    // STEP 2: Load the real promotion.

    std::string sellerId =
        "27FK57bgZDdTonM1e8dqHDJMqPz2";

    std::string promotionId =
        "zheJ96SikOmCASaibjTO";

    Promotion promotion{};

    std::cout << "\nLoading promotion..." << std::endl;

    if (!loadPromotion(
            token,
            sellerId,
            promotionId,
            promotion))
    {
        return 1;
    }

    // STEP 3: Load customer registrations.

    std::vector<Registration> registrations;

    std::cout << "\nLoading customer registrations..."
              << std::endl;

    if (!loadCustomerRegistrations(
            token,
            sellerId,
            promotionId,
            registrations))
    {
        return 1;
    }

    // STEP 4: Load participating branches.

    std::cout << "\nLoading participating branches..."
              << std::endl;

    for (const std::string &branchId : promotion.branchIds)
    {
        Branch branch{};

        if (!loadBranch(
                token,
                sellerId,
                branchId,
                branch))
        {
            return 1;
        }
    }

    std::cout << "\nCHECKING EACH REGISTRATION:\n";

    for (const Registration &r : registrations)
    {
        std::cout << "\nCustomer: " << r.fullName << std::endl;
        std::cout << "Registration ID: " << r.registrationId << std::endl;
        std::cout << "Branch ID: " << r.branchId << std::endl;
        std::cout << "Registered At: " << r.registeredAt << std::endl;

        std::cout << "Calculated Service Date: "
                  << getCustomerServiceDate(r, promotion)
                  << std::endl;
    }

    // STEP 5: Schedule customers by branch.

    std::cout << "\nStarting customer scheduling..."
              << std::endl;

    std::vector<BranchScheduleResult> results =
        scheduleRegistrationsByBranch(
            registrations,
            promotion);

    // STEP 6: Display scheduling results.

    std::cout << "\n========== SCHEDULING RESULTS =========="
              << std::endl;

    std::cout << "Promotion: "
              << promotion.promotionName << std::endl;

    std::cout << "Total registrations: "
              << registrations.size() << std::endl;

    for (const BranchScheduleResult &result : results)
    {
        std::cout << "\nBranch ID: "
                  << result.branchId << std::endl;

        std::cout << "Assigned customers: "
                  << result.assignments.size() << std::endl;

        std::cout << "Waiting customers: "
                  << result.unassignedCustomers.size()
                  << std::endl;

        for (const TicketAssignment &assignment :
             result.assignments)
        {
            std::cout << "\nCustomer: "
                      << assignment.fullName << std::endl;

            std::cout << "Registration ID: "
                      << assignment.registrationId << std::endl;

            std::cout << "Group: "
                      << assignment.groupNumber << std::endl;

            std::cout << "Service date: "
                      << assignment.serviceDate << std::endl;

            std::cout << "Service starts: "
                      << assignment.serviceStart << std::endl;

            std::cout << "Service ends: "
                      << assignment.serviceEnd << std::endl;

            std::cout << "Arrival time: "
                      << assignment.arrivalTime << std::endl;
        }
    }

    std::cout << "\n========== TEST COMPLETED =========="
              << std::endl;

    return 0;
}
