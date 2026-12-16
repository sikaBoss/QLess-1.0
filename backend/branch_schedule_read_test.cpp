
#include <iostream>

#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "scheduler.hpp"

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
        std::cout << "Could not obtain access token."
                  << std::endl;
        return 1;
    }

    // Actual Firestore IDs.
    std::string sellerId =
        "27FK57bgZDdTonM1e8dqHDJMqPz2";

    std::string branchId =
        "5nGeo5bvSHJO19YFlYWs";

    // Create branch structure.
    Branch branch{};

    std::cout << "\nLoading branch settings..."
              << std::endl;

    if (!loadBranch(
            token,
            sellerId,
            branchId,
            branch))
    {
        std::cout << "Branch loading failed."
                  << std::endl;
        return 1;
    }

    // Display loaded branch information.
    std::cout << "\nComplete branch settings:\n"
              << std::endl;

    std::cout << "Branch ID: "
              << branch.branchId << std::endl;

    std::cout << "Branch name: "
              << branch.branchName << std::endl;

    std::cout << "Branch address: "
              << branch.branchAddress << std::endl;

    std::cout << "Branch capacity: "
              << branch.branchCapacity << std::endl;

    std::cout << "\nBranch loading test completed!"
              << std::endl;

    return 0;
}
