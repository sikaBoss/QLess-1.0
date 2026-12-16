
#include <iostream>
#include <string>
#include <chrono>

#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "scheduler_runner.hpp"

int main()
{
    // Load Firebase credentials.
    if (!loadServiceAccount(
            "C:/Users/user/qless-secrets/service-account.json"))
    {
        return 1;
    }

    // Authenticate with Google.
    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cout << "Authentication failed." << std::endl;
        return 1;
    }

    // Test registration.
    std::string registrationId =
        "kl0IqH8U7yOves2M2OJH";

    Registration registration;

    if (!loadRegistration(
            token, registrationId, registration))
    {
        std::cout << "Registration could not be loaded."
                  << std::endl;
        return 1;
    }

    // Generate a unique lock owner ID.
    std::string ownerId =
        "cancel_test_" +
        std::to_string(
            std::chrono::high_resolution_clock::now()
                .time_since_epoch()
                .count());

    bool lockAcquired = false;
    bool cancellationSucceeded = false;
    bool schedulingSucceeded = false;

    // Acquire scheduler lock.
    if (!acquireSchedulerLock(
            token,
            registration.sellerId,
            registration.promotionId,
            ownerId))
    {
        std::cout << "Could not acquire scheduler lock."
                  << std::endl;
        return 1;
    }

    lockAcquired = true;

    // Cancel the customer's ticket.
    cancellationSucceeded = cancelCustomerTicket(
        token,
        registration.sellerId,
        registration.promotionId,
        registrationId,
        registration.customerId);

    // Run scheduler again under the same lock.
    if (cancellationSucceeded)
    {
        schedulingSucceeded = runPromotionSchedulerWithLock(
            token,
            registration.sellerId,
            registration.promotionId);
    }

    // Always attempt to release the lock.
    bool lockReleased = true;

    if (lockAcquired)
    {
        lockReleased = releaseSchedulerLock(
            token,
            registration.sellerId,
            registration.promotionId,
            ownerId);
    }

    std::cout << "\n========== CANCELLATION TEST =========="
              << std::endl;

    std::cout << "Cancellation: "
              << (cancellationSucceeded ? "SUCCESS" : "FAILED")
              << std::endl;

    std::cout << "Rescheduling: "
              << (schedulingSucceeded ? "SUCCESS" : "FAILED")
              << std::endl;

    std::cout << "Lock release: "
              << (lockReleased ? "SUCCESS" : "FAILED")
              << std::endl;

    return (cancellationSucceeded &&
            schedulingSucceeded &&
            lockReleased)
               ? 0
               : 1;
}
