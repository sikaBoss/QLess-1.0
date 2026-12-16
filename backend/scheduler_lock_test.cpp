
#include <iostream>
#include <string>
#include <thread>
#include <atomic>

#include "firebase_auth.hpp"
#include "firestore.hpp"

int main()
{
    std::cout << "Starting scheduler lock tests..."
              << std::endl;

    std::string token = getFirebaseAccessToken();

    if (token.empty())
    {
        std::cerr << "Could not obtain Firebase access token."
                  << std::endl;
        return 1;
    }

    std::cout << "Firebase authentication successful!"
              << std::endl;

    std::string sellerId = "CPP_TEST_LOCK_SELLER";
    std::string promotionId = "CPP_TEST_LOCK_PROMOTION";

    std::string ownerId = "SCHEDULER_TEST_OWNER_001";

    std::cout << "\nTEST 1: Acquiring first scheduler lock..."
              << std::endl;

    bool firstLock = acquireSchedulerLock(
        token,
        sellerId,
        promotionId,
        ownerId);

    if (firstLock)
    {
        std::cout << "TEST 1 PASSED: First lock acquired."
                  << std::endl;
    }
    else
    {
        std::cerr << "TEST 1 FAILED: Could not acquire first lock."
                  << std::endl;
        return 1;
    }

    std::cout << "\nTEST 2: Checking active lock protection..."
              << std::endl;

    bool secondLock = acquireSchedulerLock(
        token,
        sellerId,
        promotionId,
        "SCHEDULER_TEST_OWNER_002");

    if (!secondLock)
    {
        std::cout << "TEST 2 PASSED: Second scheduler was blocked."
                  << std::endl;
    }
    else
    {
        std::cerr << "TEST 2 FAILED: Second scheduler acquired the lock."
                  << std::endl;
        return 1;
    }

    std::cout << "\nTEST 3: Checking wrong-owner protection..."
              << std::endl;

    bool wrongOwnerRelease = releaseSchedulerLock(
        token,
        sellerId,
        promotionId,
        "SCHEDULER_TEST_OWNER_002");

    if (!wrongOwnerRelease)
    {
        std::cout << "TEST 3 PASSED: Wrong owner could not release the lock."
                  << std::endl;
    }
    else
    {
        std::cerr << "TEST 3 FAILED: Wrong owner released the lock."
                  << std::endl;
        return 1;
    }

    std::cout << "\nTEST 4: Checking correct-owner release..."
              << std::endl;

    bool correctOwnerRelease = releaseSchedulerLock(
        token,
        sellerId,
        promotionId,
        ownerId);

    if (correctOwnerRelease)
    {
        std::cout << "TEST 4 PASSED: Correct owner released the lock."
                  << std::endl;
    }
    else
    {
        std::cerr << "TEST 4 FAILED: Correct owner could not release the lock."
                  << std::endl;
        return 1;
    }

    // TEST 5: Expired lock takeover

    std::cout << "\nTEST 5: Preparing expired lock..."
              << std::endl;

    std::string firstOwner = "SCHEDULER_EXPIRED_OWNER_001";
    std::string secondOwner = "SCHEDULER_EXPIRED_OWNER_002";

    if (!acquireSchedulerLock(
            token, sellerId, promotionId, firstOwner))
    {
        std::cerr << "TEST 5 FAILED: Could not create initial lock."
                  << std::endl;
        return 1;
    }

    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
    {
        std::cerr << "TEST 5 FAILED: Could not start transaction."
                  << std::endl;
        return 1;
    }

    std::string lockPath =
        "sellers/" + sellerId +
        "/promotions/" + promotionId +
        "/ticketScheduler/lock";

    json lockData;
    bool lockExists = false;

    if (!readDocumentInTransaction(
            token, lockPath, transactionId,
            lockData, lockExists) ||
        !lockExists)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "TEST 5 FAILED: Could not read lock."
                  << std::endl;
        return 1;
    }

    std::string fullPath =
        "projects/qless-8905c/databases/(default)/documents/" +
        lockPath;

    json expiredFields = {
        {"owner", {{"stringValue", firstOwner}}},
        {"lockUntil", {{"timestampValue", "2000-01-01T00:00:00Z"}}},
        {"updatedAt", {{"timestampValue", "2000-01-01T00:00:00Z"}}}};

    json expiredWrite;
    expiredWrite["update"]["name"] = fullPath;
    expiredWrite["update"]["fields"] = expiredFields;
    expiredWrite["currentDocument"]["exists"] = true;

    json writes = json::array();
    writes.push_back(expiredWrite);

    long httpCode = 0;
    std::string errorStatus;

    if (!commitFirestoreWrites(
            token, transactionId, writes,
            httpCode, errorStatus))
    {
        std::cerr << "TEST 5 FAILED: Could not expire test lock."
                  << std::endl;
        return 1;
    }

    std::cout << "Test lock expiry changed to a past date."
              << std::endl;

    bool takeover = acquireSchedulerLock(
        token, sellerId, promotionId, secondOwner);

    if (takeover)
    {
        std::cout << "TEST 5 PASSED: Second owner took over expired lock."
                  << std::endl;
    }
    else
    {
        std::cerr << "TEST 5 FAILED: Expired lock takeover was rejected."
                  << std::endl;
        return 1;
    }

    if (!releaseSchedulerLock(
            token, sellerId, promotionId, secondOwner))
    {
        std::cerr << "WARNING: Could not release test lock."
                  << std::endl;
        return 1;
    }

    // TEST 6: Simultaneous scheduler attempts

    std::cout << "\nTEST 6: Testing simultaneous scheduler attempts..."
              << std::endl;

    std::string owner1 = "SCHEDULER_RACE_OWNER_001";
    std::string owner2 = "SCHEDULER_RACE_OWNER_002";

    std::atomic<int> ready{0};
    std::atomic<bool> start{false};

    std::atomic<bool> result1{false};
    std::atomic<bool> result2{false};

    std::thread scheduler1([&]()
                           {
        ready++;

        while (!start.load())
        {
            std::this_thread::yield();
        }

        result1 = acquireSchedulerLock(
            token, sellerId, promotionId, owner1); });

    std::thread scheduler2([&]()
                           {
        ready++;

        while (!start.load())
        {
            std::this_thread::yield();
        }

        result2 = acquireSchedulerLock(
            token, sellerId, promotionId, owner2); });

    while (ready.load() < 2)
    {
        std::this_thread::yield();
    }

    start = true;

    scheduler1.join();
    scheduler2.join();

    if (result1.load() != result2.load())
    {
        std::cout << "TEST 6 PASSED: Exactly one scheduler acquired the lock."
                  << std::endl;

        std::string winningOwner =
            result1.load() ? owner1 : owner2;

        if (!releaseSchedulerLock(
                token, sellerId, promotionId, winningOwner))
        {
            std::cerr << "WARNING: Could not release winning scheduler lock."
                      << std::endl;
            return 1;
        }
    }
    else
    {
        std::cerr << "TEST 6 FAILED: Both schedulers had the same result."
                  << std::endl;
        return 1;
    }

    std::cout << "\nAll scheduler lock tests passed!"
              << std::endl;

    return 0;
}
