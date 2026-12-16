#ifndef SCHEDULER_HPP
#define SCHEDULER_HPP

#include <string>
#include <vector>

// ==========================================
// PROMOTION INFORMATION
// ==========================================

struct Promotion
{
    std::string sellerId;
    std::string promotionId;
    std::string promoID;
    std::string promotionName;

    std::string promotionStartDate;
    int promotionDays;

    std::string startingTime;
    std::string endingTime;

    int customersPerGroup;
    double hoursPerGroup = 0.0;

    bool includeBreak;
    double breakDuration = 0.0;

    std::string breakFrequency;
    int groupsBeforeBreak;

    double arrivalMinutesBefore = 0.0;

    std::string registrationMode;
    std::string manualRegistrationOverride;

    std::string registrationStartDate;
    std::string registrationOpeningTime;
    std::string registrationClosingTime;
    std::string registrationEndPolicy;

    std::vector<std::string> branchIds;
};

// ==========================================
// BRANCH INFORMATION
// ==========================================

struct Branch
{
    std::string branchId;
    std::string branchName;
    std::string branchAddress;

    int branchCapacity = 0;
};

// ==========================================
// CUSTOMER REGISTRATION
// ==========================================

struct Registration
{
    std::string registrationId;
    std::string customerId;
    std::string fullName;
    std::string email;

    std::string sellerId;
    std::string promotionId;
    std::string promoID;
    std::string branchId;

    std::string status;
    std::string registeredAt;

    // Registration settings saved when the customer registered.
    std::string registrationMode;
    std::string manualRegistrationOverride;

    std::string registrationStartDate;
    std::string registrationOpeningTime;
    std::string registrationClosingTime;

    std::string promotionStartDate;
    int promotionDays = 0;

    std::string registrationEndPolicy;
};

// ==========================================
// GROUP INFORMATION
// ==========================================

struct CustomerGroup
{
    int groupNumber;

    std::string serviceDate;
    std::string serviceStart;
    std::string serviceEnd;
    std::string arrivalTime;
};

// ==========================================
// TICKET ASSIGNMENT
// ==========================================

struct TicketAssignment
{
    std::string registrationId;
    std::string customerId;
    std::string fullName;
    std::string email;

    std::string branchId;
    std::string serviceDate;

    int groupNumber;

    std::string serviceStart;
    std::string serviceEnd;
    std::string arrivalTime;

    std::string ticketNumber;
};

// Generates the daily group schedule.
std::vector<CustomerGroup> generateGroupSchedule(
    const Promotion &promotion,
    const std::string &serviceDate);

// Assigns customers to groups and returns those still waiting.
std::vector<TicketAssignment> assignCustomersToGroups(
    const std::vector<Registration> &registrations,
    const std::vector<CustomerGroup> &groups,
    const std::vector<TicketAssignment> &existingAssignments,
    int customersPerGroup,
    int maximumNewAssignments,
    std::vector<Registration> &unassignedCustomers);

struct BranchScheduleResult
{
    std::string branchId;

    std::vector<TicketAssignment> assignments;
    std::vector<Registration> unassignedCustomers;
};

// Determines the service date for a customer registration.
std::string getCustomerServiceDate(
    const Registration &registration,
    const Promotion &promotion);

// Schedules registrations separately for every branch.
std::vector<BranchScheduleResult> scheduleRegistrationsByBranch(
    const std::vector<Registration> &registrations,
    const std::vector<TicketAssignment> &existingAssignments,
    const std::vector<Branch> &branches,
    const Promotion &promotion);

#endif