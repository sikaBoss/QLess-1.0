#include <iostream>
#include "firestore.hpp"

int main()
{
    TicketAssignment assignment;

    assignment.registrationId = "TEST_REGISTRATION";
    assignment.customerId = "TEST_CUSTOMER";
    assignment.fullName = "Test Customer";
    assignment.email = "test@example.com";
    assignment.branchId = "TEST_BRANCH";
    assignment.serviceDate = "2026-12-12";
    assignment.groupNumber = 1;
    assignment.serviceStart = "08:00";
    assignment.serviceEnd = "10:00";
    assignment.arrivalTime = "07:40";
    assignment.ticketNumber = "ABC01";

    json writes = buildTicketAssignmentWrites(
        assignment,
        "TEST_SELLER",
        "TEST_PROMOTION");

    std::cout << writes.dump(4) << std::endl;

    if (writes.size() == 2)
    {
        std::cout << "Ticket and assignment write builder test passed!"
                  << std::endl;
    }
    else
    {
        std::cout << "Write builder test failed!"
                  << std::endl;
    }

    return 0;
}