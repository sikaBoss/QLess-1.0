#include <iostream>
#include "scheduler.hpp"

int main()
{
    Promotion promotion;

    promotion.startingTime = "08:00";
    promotion.endingTime = "17:00";

    promotion.hoursPerGroup = 2;
    promotion.customersPerGroup = 15;

    promotion.includeBreak = true;
    promotion.breakDuration = 15;
    promotion.breakFrequency = "afterGroups";
    promotion.groupsBeforeBreak = 3;

    promotion.arrivalMinutesBefore = 20;

    std::vector<CustomerGroup> groups =
        generateGroupSchedule(promotion, "2026-12-11");

    std::cout << "\nGenerated groups:\n"
              << std::endl;

    for (const CustomerGroup &group : groups)
    {
        std::cout
            << "Group " << group.groupNumber
            << " | Start: " << group.serviceStart
            << " | End: " << group.serviceEnd
            << " | Arrival: " << group.arrivalTime
            << std::endl;
    }

    std::vector<Registration> customers;

    for (int i = 1; i <= 40; i++)
    {
        Registration customer;

        customer.registrationId = "REG" + std::to_string(i);
        customer.customerId = "CUSTOMER" + std::to_string(i);
        customer.fullName = "Customer " + std::to_string(i);
        customer.email = "customer@example.com";
        customer.branchId = "BRANCH1";

        customers.push_back(customer);
    }

    std::vector<Registration> waiting;

    std::vector<TicketAssignment> assignments =
        assignCustomersToGroups(
            customers,
            groups,
            15,
            waiting);

    std::cout << "\nAssignment results:\n";
    std::cout << "Assigned customers: "
              << assignments.size() << std::endl;

    std::cout << "Waiting customers: "
              << waiting.size() << std::endl;

    std::cout << "\nTesting registration date policies:\n";

    Promotion datePromotion;

    datePromotion.promotionStartDate = "2026-12-11";
    datePromotion.promotionDays = 2;
    datePromotion.registrationEndPolicy = "lastButOneDay";

    Registration dateCustomer;

    dateCustomer.registeredAt = "2026-12-10T20:30:00Z";

    std::cout << "Registered before promotion: "
              << getCustomerServiceDate(
                     dateCustomer, datePromotion)
              << std::endl;

    dateCustomer.registeredAt = "2026-12-11T10:00:00Z";

    std::cout << "Registered on first day: "
              << getCustomerServiceDate(
                     dateCustomer, datePromotion)
              << std::endl;

    dateCustomer.registeredAt = "2026-12-12T10:00:00Z";

    std::cout << "Registered on final day: "
              << getCustomerServiceDate(
                     dateCustomer, datePromotion)
              << std::endl;

    std::cout << "\nTesting complete branch scheduler:\n";

    Promotion combinedPromotion = promotion;

    combinedPromotion.promotionStartDate = "2026-12-11";
    combinedPromotion.promotionDays = 2;
    combinedPromotion.registrationEndPolicy = "lastButOneDay";

    combinedPromotion.branchIds.clear();
    combinedPromotion.branchIds.push_back("BRANCH1");

    // Limit each day to one group of 15 customers.
    combinedPromotion.endingTime = "10:00";
    combinedPromotion.customersPerGroup = 15;

    std::vector<Registration> branchCustomers;

    for (int i = 1; i <= 40; i++)
    {
        Registration customer;

        customer.registrationId = "REG" + std::to_string(i);
        customer.customerId = "CUSTOMER" + std::to_string(i);
        customer.fullName = "Customer " + std::to_string(i);
        customer.email = "customer@example.com";
        customer.branchId = "BRANCH1";
        customer.registeredAt =
            "2026-12-10T20:" +
            (i < 10 ? std::string("0") : std::string("")) +
            std::to_string(i) + ":00Z";

        branchCustomers.push_back(customer);
    }

    std::vector<BranchScheduleResult> results =
        scheduleRegistrationsByBranch(
            branchCustomers,
            combinedPromotion);

    for (const BranchScheduleResult &result : results)
    {
        std::cout << "Branch: " << result.branchId << std::endl;

        std::cout << "Assigned: "
                  << result.assignments.size() << std::endl;

        std::cout << "Still waiting: "
                  << result.unassignedCustomers.size()
                  << std::endl;
    }
    
    return 0;
}
