
#include "scheduler.hpp"

#include <iostream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cstdio>
#include <cctype>
#include <set>
#include <cmath>

// =====================================================
// DATE HELPERS
// =====================================================

// Checks whether a year is a leap year.
static bool isLeapYear(int year)
{
    return (year % 400 == 0) ||
           (year % 4 == 0 && year % 100 != 0);
}

// Checks whether a date is valid.
static bool validDate(int year, int month, int day)
{
    if (year < 1 || month < 1 || month > 12 || day < 1)
        return false;

    int daysInMonth[] = {
        31, 28, 31, 30, 31, 30,
        31, 31, 30, 31, 30, 31};

    if (month == 2 && isLeapYear(year))
        daysInMonth[1] = 29;

    return day <= daysInMonth[month - 1];
}

// Converts YYYY-MM-DD into a number of days.
// The result is measured from 1970-01-01.
static long long dateToDays(const std::string &date)
{
    if (date.length() != 10 ||
        date[4] != '-' ||
        date[7] != '-')
        return -1;

    int year, month, day;

    try
    {
        year = std::stoi(date.substr(0, 4));
        month = std::stoi(date.substr(5, 2));
        day = std::stoi(date.substr(8, 2));
    }
    catch (...)
    {
        return -1;
    }

    if (!validDate(year, month, day))
        return -1;

    year -= (month <= 2);

    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned int yearOfEra =
        static_cast<unsigned int>(year - era * 400);

    const unsigned int adjustedMonth =
        static_cast<unsigned int>(month + (month > 2 ? -3 : 9));

    const unsigned int dayOfYear =
        (153 * adjustedMonth + 2) / 5 + day - 1;

    const unsigned int dayOfEra =
        yearOfEra * 365 + yearOfEra / 4 -
        yearOfEra / 100 + dayOfYear;

    return static_cast<long long>(era) * 146097 +
           static_cast<long long>(dayOfEra) - 719468;
}

// Converts a number of days back into YYYY-MM-DD.
static std::string daysToDate(long long days)
{
    days += 719468;

    const long long era =
        (days >= 0 ? days : days - 146096) / 146097;

    const unsigned int dayOfEra =
        static_cast<unsigned int>(days - era * 146097);

    const unsigned int yearOfEra =
        (dayOfEra - dayOfEra / 1460 +
         dayOfEra / 36524 - dayOfEra / 146096) /
        365;

    long long year =
        static_cast<long long>(yearOfEra) + era * 400;

    const unsigned int dayOfYear =
        dayOfEra -
        (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);

    const unsigned int monthPart =
        (5 * dayOfYear + 2) / 153;

    const unsigned int day =
        dayOfYear - (153 * monthPart + 2) / 5 + 1;

    const unsigned int month =
        monthPart + (monthPart < 10 ? 3 : -9);

    year += (month <= 2);

    std::ostringstream output;

    output << std::setfill('0')
           << std::setw(4) << year << "-"
           << std::setw(2) << month << "-"
           << std::setw(2) << day;

    return output.str();
}

// =====================================================
// TIME HELPERS
// =====================================================

// Checks and converts HH:MM into minutes after midnight.
// Returns -1 if the time is invalid.
static int timeToMinutes(const std::string &time)
{
    if (time.length() != 5 || time[2] != ':')
        return -1;

    if (!std::isdigit(static_cast<unsigned char>(time[0])) ||
        !std::isdigit(static_cast<unsigned char>(time[1])) ||
        !std::isdigit(static_cast<unsigned char>(time[3])) ||
        !std::isdigit(static_cast<unsigned char>(time[4])))
        return -1;

    int hours = std::stoi(time.substr(0, 2));
    int minutes = std::stoi(time.substr(3, 2));

    if (hours < 0 || hours > 23 ||
        minutes < 0 || minutes > 59)
        return -1;

    return hours * 60 + minutes;
}

// Converts minutes into HH:MM.
// Values outside one day are preserved as extended hours.
static std::string minutesToTime(int totalMinutes)
{
    int hours = totalMinutes / 60;
    int minutes = totalMinutes % 60;

    if (minutes < 0)
    {
        minutes += 60;
        hours--;
    }

    std::ostringstream output;

    output << std::setfill('0')
           << std::setw(2) << hours
           << ":"
           << std::setw(2) << minutes;

    return output.str();
}

// =====================================================
// REGISTRATION TIMESTAMP VALIDATION
// =====================================================

// Firestore serverTimestamp values are expected in ISO format,
// for example: 2026-12-11T23:05:15.479Z.
static bool validRegistrationTimestamp(const std::string &timestamp)
{
    if (timestamp.length() < 20)
        return false;

    if (timestamp[10] != 'T' ||
        timestamp[13] != ':' ||
        timestamp[16] != ':')
        return false;

    if (timestamp.back() != 'Z')
        return false;

    std::string date = timestamp.substr(0, 10);

    if (dateToDays(date) == -1)
        return false;

    int hours, minutes, seconds;

    try
    {
        hours = std::stoi(timestamp.substr(11, 2));
        minutes = std::stoi(timestamp.substr(14, 2));
        seconds = std::stoi(timestamp.substr(17, 2));
    }
    catch (...)
    {
        return false;
    }

    if (hours > 23 || minutes > 59 || seconds > 59)
        return false;

    // Accept an optional fractional second.
    if (timestamp.length() > 20)
    {
        if (timestamp[19] != '.')
            return false;

        for (size_t i = 20; i < timestamp.length() - 1; i++)
        {
            if (!std::isdigit(
                    static_cast<unsigned char>(timestamp[i])))
                return false;
        }

        if (timestamp.length() == 21)
            return false;
    }

    return true;
}

// =====================================================
// GENERATE GROUP SCHEDULE
// =====================================================

std::vector<CustomerGroup> generateGroupSchedule(
    const Promotion &promotion,
    const std::string &serviceDate)
{
    std::vector<CustomerGroup> groups;

    int startTime = timeToMinutes(promotion.startingTime);
    int endTime = timeToMinutes(promotion.endingTime);

    // Validate promotion service times.
    if (startTime == -1 || endTime == -1 ||
        endTime <= startTime)
    {
        std::cout << "Invalid promotion service times.\n";
        return groups;
    }

    if (promotion.customersPerGroup <= 0)
    {
        std::cout << "Invalid customers per group.\n";
        return groups;
    }

    if (promotion.hoursPerGroup <= 0)
    {
        std::cout << "Invalid hours per group.\n";
        return groups;
    }

    if (promotion.arrivalMinutesBefore != 10 &&
        promotion.arrivalMinutesBefore != 20 &&
        promotion.arrivalMinutesBefore != 30)
    {
        std::cout << "Invalid arrival time setting.\n";
        return groups;
    }

    if (promotion.includeBreak)
    {
        if (promotion.breakDuration < 1)
        {
            std::cout << "Invalid break duration.\n";
            return groups;
        }

        if (promotion.breakFrequency != "everyGroup" &&
            promotion.breakFrequency != "afterGroups")
        {
            std::cout << "Invalid break frequency.\n";
            return groups;
        }

        if (promotion.breakFrequency == "afterGroups" &&
            promotion.groupsBeforeBreak < 2)
        {
            std::cout << "Invalid groups before break.\n";
            return groups;
        }
    }

    int currentTime = startTime;
    int groupNumber = 1;

    int groupDuration = static_cast<int>(
        std::round(promotion.hoursPerGroup * 60.0));

    while (currentTime + groupDuration <= endTime)
    {
        CustomerGroup group;

        group.groupNumber = groupNumber;
        group.serviceDate = serviceDate;

        group.serviceStart = minutesToTime(currentTime);

        int groupEnd = currentTime + groupDuration;

        group.serviceEnd = minutesToTime(groupEnd);

        int arrivalTime =
            currentTime - promotion.arrivalMinutesBefore;

        group.arrivalTime = minutesToTime(arrivalTime);

        groups.push_back(group);

        currentTime = groupEnd;

        // Apply the configured break.
        if (promotion.includeBreak)
        {
            bool takeBreak = false;

            if (promotion.breakFrequency == "everyGroup")
            {
                takeBreak = true;
            }
            else if (promotion.breakFrequency == "afterGroups" &&
                     groupNumber % promotion.groupsBeforeBreak == 0)
            {
                takeBreak = true;
            }

            if (takeBreak)
            {
                currentTime += promotion.breakDuration;
            }
        }

        groupNumber++;
    }

    return groups;
}

// =====================================================
// ASSIGN CUSTOMERS TO GROUPS
// =====================================================

std::vector<TicketAssignment> assignCustomersToGroups(
    const std::vector<Registration> &registrations,
    const std::vector<CustomerGroup> &groups,
    const std::vector<TicketAssignment> &existingAssignments,
    int customersPerGroup,
    int maximumNewAssignments,
    std::vector<Registration> &unassignedCustomers)
{
    std::vector<TicketAssignment> assignments;

    unassignedCustomers.clear();

    if (customersPerGroup <= 0 || groups.empty())
    {
        unassignedCustomers = registrations;
        return assignments;
    }

    // Count existing customers in each group.
    std::vector<int> groupOccupancy(groups.size(), 0);

    for (const TicketAssignment &existing : existingAssignments)
    {
        for (size_t i = 0; i < groups.size(); i++)
        {
            if (existing.serviceDate == groups[i].serviceDate &&
                existing.groupNumber == groups[i].groupNumber)
            {
                groupOccupancy[i]++;
                break;
            }
        }
    }

    // Assign new customers to available group spaces.
    size_t groupIndex = 0;

    // Count new customers assigned during this call.
    int newAssignedCount = 0;

    for (const Registration &registration : registrations)
    {
        // Stop when the branch's remaining capacity is exhausted.
        if (newAssignedCount >= maximumNewAssignments)
        {
            unassignedCustomers.push_back(registration);
            continue;
        }
        while (groupIndex < groups.size() &&
               groupOccupancy[groupIndex] >= customersPerGroup)
        {
            groupIndex++;
        }

        if (groupIndex >= groups.size())
        {
            unassignedCustomers.push_back(registration);
            continue;
        }

        const CustomerGroup &group = groups[groupIndex];

        TicketAssignment assignment;

        assignment.registrationId = registration.registrationId;
        assignment.customerId = registration.customerId;
        assignment.fullName = registration.fullName;
        assignment.email = registration.email;
        assignment.branchId = registration.branchId;

        assignment.serviceDate = group.serviceDate;
        assignment.groupNumber = group.groupNumber;
        assignment.serviceStart = group.serviceStart;
        assignment.serviceEnd = group.serviceEnd;
        assignment.arrivalTime = group.arrivalTime;

        assignment.ticketNumber = "";

        assignments.push_back(assignment);

        groupOccupancy[groupIndex]++;
        newAssignedCount++;
    }

    return assignments;
}
// =====================================================
// GET CUSTOMER SERVICE DATE
// =====================================================

std::string getCustomerServiceDate(
    const Registration &registration,
    const Promotion &promotion)
{
    if (!validRegistrationTimestamp(registration.registeredAt))
        return "";

    if (promotion.promotionDays <= 0)
        return "";

    long long promotionStart =
        dateToDays(promotion.promotionStartDate);

    if (promotionStart == -1)
        return "";

    long long promotionEnd =
        promotionStart + promotion.promotionDays;

    long long registrationDay =
        dateToDays(registration.registeredAt.substr(0, 10));

    if (registrationDay == -1)
        return "";

    // Reject registrations outside the promotion period.
    if (registrationDay >= promotionEnd)
        return "";

    // Customers registering before the promotion
    // receive service on the first promotion day.
    if (registrationDay < promotionStart)
        return promotion.promotionStartDate;

    // promotionStart policy:
    // Customers registering during the promotion
    // receive service on their registration day.
    if (promotion.registrationEndPolicy == "promotionStart")
        return daysToDate(registrationDay);

    // lastButOneDay policy.
    if (promotion.registrationEndPolicy == "lastButOneDay")
    {
        // Final-day registrations receive service that day.
        if (registrationDay == promotionEnd - 1)
            return daysToDate(registrationDay);

        // Earlier registrations receive service the next day.
        return daysToDate(registrationDay + 1);
    }

    return "";
}

// =====================================================
// SCHEDULE REGISTRATIONS BY BRANCH
// =====================================================

std::vector<BranchScheduleResult> scheduleRegistrationsByBranch(
    const std::vector<Registration> &registrations,
    const std::vector<TicketAssignment> &existingAssignments,
    const std::vector<Branch> &branches,
    const Promotion &promotion)
{
    std::vector<BranchScheduleResult> results;

    if (promotion.promotionDays <= 0)
    {
        std::cout << "Invalid promotion duration.\n";
        return results;
    }

    if (promotion.customersPerGroup <= 0 ||
        promotion.hoursPerGroup <= 0)
    {
        std::cout << "Invalid group scheduling settings.\n";
        return results;
    }

    if (timeToMinutes(promotion.startingTime) == -1 ||
        timeToMinutes(promotion.endingTime) == -1 ||
        timeToMinutes(promotion.endingTime) <=
            timeToMinutes(promotion.startingTime))
    {
        std::cout << "Invalid promotion service times.\n";
        return results;
    }

    if (promotion.branchIds.empty())
    {
        std::cout << "No participating branches found.\n";
        return results;
    }

    long long promotionStart =
        dateToDays(promotion.promotionStartDate);

    if (promotionStart == -1)
    {
        std::cout << "Invalid promotion start date.\n";
        return results;
    }

    // Ensure registration IDs are unique.
    std::set<std::string> registrationIds;

    for (const Registration &registration : registrations)
    {
        if (registration.registrationId.empty())
        {
            std::cout << "Registration has an empty ID.\n";
            return {};
        }

        if (!registrationIds.insert(
                                registration.registrationId)
                 .second)
        {
            std::cout << "Duplicate registration ID found: "
                      << registration.registrationId << "\n";

            return {};
        }
    }

    // Ensure every registration has a customer ID.
    for (const Registration &registration : registrations)
    {
        if (registration.customerId.empty())
        {
            std::cout << "Registration has an empty customer ID: "
                      << registration.registrationId << "\n";

            return {};
        }
    }

    // Ensure every registration has a valid timestamp.
    for (const Registration &registration : registrations)
    {
        if (!validRegistrationTimestamp(registration.registeredAt))
        {
            std::cout << "Invalid registration timestamp for: "
                      << registration.registrationId << "\n";

            return {};
        }
    }

    // Ensure every existing ticket number is unique.
    std::set<std::string> ticketNumbers;

    for (const TicketAssignment &assignment : existingAssignments)
    {
        if (assignment.ticketNumber.empty())
        {
            std::cout << "Existing assignment has an empty ticket number.\n";
            return {};
        }

        if (!ticketNumbers.insert(assignment.ticketNumber).second)
        {
            std::cout << "Duplicate ticket number found: "
                      << assignment.ticketNumber << "\n";
            return {};
        }
    }

    // Ensure every registration belongs to a participating branch.
    for (const Registration &registration : registrations)
    {
        bool branchParticipates = false;

        for (const std::string &branchId : promotion.branchIds)
        {
            if (registration.branchId == branchId)
            {
                branchParticipates = true;
                break;
            }
        }

        if (!branchParticipates)
        {
            std::cout << "Registration belongs to a non-participating branch: "
                      << registration.registrationId << "\n";

            return {};
        }
    }

    // Validate existing assignments against their registrations.
    // Ignore orphaned assignments whose registrations no longer exist.
    // Do not delete anything from Firestore.

    std::vector<TicketAssignment> validExistingAssignments;

    for (const TicketAssignment &assignment : existingAssignments)
    {
        // Find the original registration using its document ID.
        auto registrationIt = std::find_if(
            registrations.begin(),
            registrations.end(),
            [&assignment](const Registration &registration)
            {
                return registration.registrationId ==
                       assignment.registrationId;
            });

        // The registration was deleted, so this is an orphaned assignment.
        if (registrationIt == registrations.end())
        {
            std::cout << "Ignoring orphaned ticket assignment: "
                      << assignment.registrationId << std::endl;

            continue;
        }

        const Registration &registration = *registrationIt;

        // If the registration exists, all its details must match.
        if (registration.customerId != assignment.customerId ||
            registration.branchId != assignment.branchId ||
            registration.fullName != assignment.fullName ||
            registration.email != assignment.email)
        {
            std::cout << "Existing ticket has mismatched registration details: "
                      << assignment.registrationId << "\n";

            return {};
        }

        long long assignmentDay =
            dateToDays(assignment.serviceDate);

        if (assignment.registrationId.empty() ||
            assignment.customerId.empty() ||
            assignment.branchId.empty() ||
            assignment.groupNumber <= 0 ||
            assignmentDay < promotionStart ||
            assignmentDay >= promotionStart + promotion.promotionDays)
        {
            std::cout << "Existing ticket contains invalid details: "
                      << assignment.registrationId << "\n";

            return {};
        }

        bool branchParticipates = false;

        for (const std::string &branchId : promotion.branchIds)
        {
            if (assignment.branchId == branchId)
            {
                branchParticipates = true;
                break;
            }
        }

        if (!branchParticipates)
        {
            std::cout << "Existing ticket belongs to a non-participating branch: "
                      << assignment.branchId << "\n";

            return {};
        }

        // Keep valid assignments so their tickets remain preserved.
        validExistingAssignments.push_back(assignment);
    }

    // Continue scheduling using only valid existing assignments.
    std::vector<TicketAssignment> filteredExistingAssignments =
        std::move(validExistingAssignments);
    // Validate participating branch IDs.
    std::set<std::string> uniqueBranchIds;

    for (const std::string &branchId : promotion.branchIds)
    {
        if (branchId.empty())
        {
            std::cout << "Promotion contains an empty branch ID.\n";
            return {};
        }

        if (!uniqueBranchIds.insert(branchId).second)
        {
            std::cout << "Duplicate participating branch ID found: "
                      << branchId << "\n";

            return {};
        }
    }

    // Process each participating branch.
    std::set<std::string> processedBranches;

    for (const std::string &branchId : promotion.branchIds)
    {
        // Avoid processing the same branch twice.
        if (!processedBranches.insert(branchId).second)
            continue;

        // Ensure the branch has exactly one record.
        int matchingBranchRecords = 0;

        for (const Branch &branch : branches)
        {
            if (branch.branchId == branchId)
                matchingBranchRecords++;
        }

        if (matchingBranchRecords != 1)
        {
            std::cout << "Expected exactly one branch record for: "
                      << branchId << "\n";

            return {};
        }

        // Find the branch and retrieve its total capacity.
        int branchCapacity = -1;

        for (const Branch &branch : branches)
        {
            if (branch.branchId == branchId)
            {
                branchCapacity = branch.branchCapacity;
                break;
            }
        }

        if (branchCapacity <= 0)
        {
            std::cout << "Invalid capacity for branch: "
                      << branchId << "\n";

            return {};
        }

        BranchScheduleResult branchResult;

        branchResult.branchId = branchId;

        // Collect registrations belonging to this branch.
        std::vector<Registration> branchRegistrations;

        for (const Registration &registration : registrations)
        {
            if (registration.branchId == branchId)
            {
                branchRegistrations.push_back(registration);
            }
        }

        // Identify registrations that already have tickets.
        // Store existing tickets belonging to this branch.
        std::vector<TicketAssignment> branchExistingAssignments;

        std::set<std::string> assignedRegistrationIds;

        for (const TicketAssignment &assignment : filteredExistingAssignments)
        {
            if (assignment.branchId == branchId)
            {
                // Each registration must have only one assignment.
                if (!assignedRegistrationIds.insert(
                                                assignment.registrationId)
                         .second)
                {
                    std::cout << "Duplicate ticket assignment found for: "
                              << assignment.registrationId << "\n";

                    return {};
                }

                branchExistingAssignments.push_back(assignment);

                // Preserve the original ticket.
                branchResult.assignments.push_back(assignment);
            }
        }
        // Calculate remaining capacity across the entire promotion.
        int remainingBranchCapacity =
            branchCapacity -
            static_cast<int>(branchExistingAssignments.size());

        if (remainingBranchCapacity < 0)
        {
            std::cout << "Existing tickets exceed branch capacity: "
                      << branchId << "\n";

            return {};
        }

        // FCFS: sort by Firestore registeredAt timestamp.
        // Firestore serverTimestamp values are normalized
        // ISO UTC timestamps, so their string order is chronological.
        std::stable_sort(
            branchRegistrations.begin(),
            branchRegistrations.end(),
            [](const Registration &a, const Registration &b)
            {
                return a.registeredAt < b.registeredAt;
            });

        // Store the intended service date for each customer.
        std::vector<std::string> intendedDates;
        for (const Registration &registration : branchRegistrations)
        {
            std::string intendedDate =
                getCustomerServiceDate(registration, promotion);

            if (intendedDate.empty() || dateToDays(intendedDate) == -1)
            {
                std::cout << "Skipping registration with invalid service date: "
                          << registration.registrationId << "\n";

                intendedDates.push_back("");
                continue;
            }

            intendedDates.push_back(intendedDate);
        }

        // Ensure every intended service date falls within the promotion.
        long long promotionEnd =
            promotionStart + promotion.promotionDays;

        for (const std::string &intendedDate : intendedDates)
        {
            // Invalid registrations were already skipped above.
            if (intendedDate.empty())
                continue;

            long long intendedDay = dateToDays(intendedDate);

            if (intendedDay < promotionStart ||
                intendedDay >= promotionEnd)
            {
                std::cout << "Customer service date falls outside the promotion: "
                          << intendedDate << "\n";

                return {};
            }
        }

        // Customers waiting for available groups.
        std::vector<Registration> waitingCustomers;

        // Track new assignments across all promotion days.
        int newAssignmentsCount = 0;

        // Track customers already added to the waiting list.
        std::vector<bool> alreadyAdded(
            branchRegistrations.size(), false);

        // Process each promotion service day.
        for (int day = 0; day < promotion.promotionDays; day++)
        {
            std::string serviceDate =
                daysToDate(promotionStart + day);

            // Add customers whose intended service date
            // has arrived or passed.
            for (size_t i = 0; i < branchRegistrations.size(); i++)
            {
                if (alreadyAdded[i])
                    continue;

                if (assignedRegistrationIds.count(
                        branchRegistrations[i].registrationId) > 0)
                {
                    alreadyAdded[i] = true;
                    continue;
                }

                if (intendedDates[i].empty())
                    continue;

                if (intendedDates[i] <= serviceDate)
                {
                    waitingCustomers.push_back(
                        branchRegistrations[i]);

                    alreadyAdded[i] = true;
                }
            }

            // Generate groups for this service day.
            std::vector<CustomerGroup> groups =
                generateGroupSchedule(promotion, serviceDate);

            // Validate existing tickets for this service day.
            std::vector<int> existingGroupOccupancy(groups.size(), 0);

            for (const TicketAssignment &assignment : branchExistingAssignments)
            {
                if (assignment.serviceDate != serviceDate)
                    continue;

                bool groupFound = false;

                for (size_t i = 0; i < groups.size(); i++)
                {
                    if (assignment.groupNumber == groups[i].groupNumber)
                    {
                        if (assignment.serviceStart != groups[i].serviceStart ||
                            assignment.serviceEnd != groups[i].serviceEnd ||
                            assignment.arrivalTime != groups[i].arrivalTime)
                        {
                            std::cout << "Existing ticket has incorrect group times: "
                                      << assignment.registrationId << "\n";

                            return {};
                        }

                        existingGroupOccupancy[i]++;
                        groupFound = true;
                        break;
                    }
                }

                if (!groupFound)
                {
                    std::cout << "Existing ticket refers to an invalid group: "
                              << assignment.registrationId << "\n";
                    return {};
                }
            }

            for (size_t i = 0; i < existingGroupOccupancy.size(); i++)
            {
                if (existingGroupOccupancy[i] > promotion.customersPerGroup)
                {
                    std::cout << "Existing tickets exceed group capacity on "
                              << serviceDate << "\n";
                    return {};
                }
            }

            if (groups.empty())
                continue;

            // Assign waiting customers to the available groups.
            std::vector<Registration> unassignedCustomers;

            std::vector<TicketAssignment> dailyAssignments =
                assignCustomersToGroups(
                    waitingCustomers,
                    groups,
                    branchExistingAssignments,
                    promotion.customersPerGroup,
                    remainingBranchCapacity - newAssignmentsCount,
                    unassignedCustomers);

            // Update the total number of new branch assignments.
            newAssignmentsCount +=
                static_cast<int>(dailyAssignments.size());

            // Add today's assignments to the branch result.
            for (const TicketAssignment &assignment : dailyAssignments)
            {
                branchResult.assignments.push_back(assignment);
            }

            // Overflow carries forward to the next service day.
            waitingCustomers = unassignedCustomers;
        }

        // Any customers still waiting after the final service day
        // remain unassigned.
        branchResult.unassignedCustomers = waitingCustomers;

        results.push_back(branchResult);
    }

    return results;
}
