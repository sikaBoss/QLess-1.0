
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

    std::string promotionId =
        "zheJ96SikOmCASaibjTO";

    // Create promotion structure.
    Promotion promotion{};

    std::cout << "\nLoading promotion settings..."
              << std::endl;

    if (!loadPromotion(
            token,
            sellerId,
            promotionId,
            promotion))
    {
        std::cout << "Promotion loading failed."
                  << std::endl;
        return 1;
    }

    // Display loaded settings.
    std::cout << "\nComplete promotion settings:\n"
              << std::endl;

    std::cout << "Name: " << promotion.promotionName << std::endl;
    std::cout << "Promo ID: " << promotion.promoID << std::endl;

    std::cout << "Start date: "
              << promotion.promotionStartDate << std::endl;

    std::cout << "Promotion days: "
              << promotion.promotionDays << std::endl;

    std::cout << "Starting time: "
              << promotion.startingTime << std::endl;

    std::cout << "Ending time: "
              << promotion.endingTime << std::endl;

    std::cout << "Customers per group: "
              << promotion.customersPerGroup << std::endl;

    std::cout << "Hours per group: "
              << promotion.hoursPerGroup << std::endl;

    std::cout << "Include break: "
              << (promotion.includeBreak ? "Yes" : "No")
              << std::endl;

    std::cout << "Break duration: "
              << promotion.breakDuration << std::endl;

    std::cout << "Break frequency: "
              << promotion.breakFrequency << std::endl;

    std::cout << "Groups before break: "
              << promotion.groupsBeforeBreak << std::endl;

    std::cout << "Arrival minutes before: "
              << promotion.arrivalMinutesBefore << std::endl;

    std::cout << "Registration mode: "
              << promotion.registrationMode << std::endl;

    std::cout << "Manual registration override: "
              << promotion.manualRegistrationOverride << std::endl;

    std::cout << "Registration end policy: "
              << promotion.registrationEndPolicy << std::endl;

    std::cout << "\nParticipating branches:" << std::endl;

    for (const std::string &branchId : promotion.branchIds)
    {
        std::cout << "- " << branchId << std::endl;
    }

    std::cout << "\nPromotion loading test completed!"
              << std::endl;

    return 0;
}

