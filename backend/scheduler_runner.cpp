
#include <iostream>
#include <string>
#include <vector>
#include <thread>
#include <chrono>
#include <random>

#include "scheduler_runner.hpp"
#include "scheduler.hpp"
#include "firestore.hpp"

// Generates a unique owner ID for each scheduler execution.
static std::string generateSchedulerOwnerId()
{
    static std::random_device randomDevice;
    static std::mt19937_64 generator(randomDevice());

    std::uniform_int_distribution<unsigned long long> distribution;

    auto timestamp =
        std::chrono::steady_clock::now().time_since_epoch().count();

    return "QLessScheduler_" +
           std::to_string(timestamp) + "_" +
           std::to_string(distribution(generator));
}

bool runPromotionSchedulerWithLock(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId)
{
    std::cout << "\nRunning promotion scheduler under existing lock..."
              << std::endl;

    // Step 1: Load promotion.
    Promotion promotion{};

    if (!loadPromotion(
            token, sellerId, promotionId, promotion))
    {
        std::cerr << "Could not load promotion."
                  << std::endl;
        return false;
    }

    // Step 2: Load all promotion registrations.
    std::vector<Registration> registrations;

    if (!loadCustomerRegistrations(
            token, sellerId, promotionId, registrations))
    {
        std::cerr << "Could not load registrations."
                  << std::endl;
        return false;
    }

    std::cout << "Promotion loaded successfully."
              << std::endl;

    std::cout << "Registrations loaded: "
              << registrations.size()
              << std::endl;

    // Step 3: Load participating branches.
    std::vector<Branch> branches;

    for (const std::string &branchId : promotion.branchIds)
    {
        Branch branch{};

        if (!loadBranch(token, sellerId, branchId, branch))
        {
            std::cerr << "Could not load branch: "
                      << branchId << std::endl;
            return false;
        }

        branches.push_back(branch);
    }

    std::cout << "Branches loaded: "
              << branches.size() << std::endl;

    // Step 4: Load existing ticket assignments.
    std::vector<TicketAssignment> assignments;

    if (!loadPromotionTicketAssignments(
            token, sellerId, promotionId, assignments))
    {
        std::cerr << "Could not load ticket assignments."
                  << std::endl;
        return false;
    }

    std::cout << "Ticket assignments loaded: "
              << assignments.size()
              << std::endl;

    // Step 5: Run scheduling calculations.
    std::vector<BranchScheduleResult> branchResults =
        scheduleRegistrationsByBranch(
            registrations,
            assignments,
            branches,
            promotion);

    std::cout << "Branch scheduling completed."
              << std::endl;

    std::cout << "Branches processed: "
              << branchResults.size()
              << std::endl;

    for (const auto &r : registrations)
    {
        std::cout << "[REGISTRATION] ID: "
                  << r.registrationId
                  << " | Customer: "
                  << r.customerId
                  << " | Branch: "
                  << r.branchId
                  << std::endl;
    }

    for (const auto &a : assignments)
    {
        std::cout << "[EXISTING ASSIGNMENT] ID: "
                  << a.registrationId
                  << " | Customer: "
                  << a.customerId
                  << " | Branch: "
                  << a.branchId
                  << " | Ticket: "
                  << a.ticketNumber
                  << std::endl;
    }

    // Step 6: Save newly generated ticket assignments.
    for (BranchScheduleResult &branchResult : branchResults)
    {
        for (TicketAssignment &assignment : branchResult.assignments)
        {
            // Existing assignments already have ticket numbers.
            std::cout
                << "[SCHEDULER] Registration ID: "
                << assignment.registrationId
                << " | Customer ID: "
                << assignment.customerId
                << " | Ticket: "
                << (assignment.ticketNumber.empty()
                        ? "NOT ASSIGNED"
                        : assignment.ticketNumber)
                << std::endl;
            if (!assignment.ticketNumber.empty())
                continue;

            if (!saveTicketAssignment(
                    token,
                    assignment,
                    sellerId,
                    promotionId))
            {
                std::cerr << "Could not save ticket for registration: "
                          << assignment.registrationId
                          << std::endl;
                return false;
            }
        }
    }

    std::cout << "All new ticket assignments saved successfully."
              << std::endl;

    return true;
}

// Normal scheduler entry point.
// This function manages its own lock.
bool runPromotionScheduler(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId)
{
    std::string ownerId = generateSchedulerOwnerId();

    std::cout << "\nStarting promotion scheduler..."
              << std::endl;

    // Step 1: Acquire scheduler lock.
    if (!acquireSchedulerLock(
            token, sellerId, promotionId, ownerId))
    {
        std::cout << "Another scheduler is currently running."
                  << std::endl;
        return false;
    }

    std::cout << "Scheduler lock acquired."
              << std::endl;

    // Step 2: Run scheduling work under the acquired lock.
    bool schedulingSuccessful =
        runPromotionSchedulerWithLock(
            token, sellerId, promotionId);

    // Step 3: Release scheduler lock.
    bool lockReleased = releaseSchedulerLock(
        token, sellerId, promotionId, ownerId);

    if (!lockReleased)
    {
        std::cerr << "Could not release scheduler lock."
                  << std::endl;
        return false;
    }

    if (!schedulingSuccessful)
    {
        std::cerr << "Promotion scheduling failed."
                  << std::endl;
        return false;
    }

    std::cout << "Scheduler completed successfully."
              << std::endl;

    return true;
}
