#include <iostream>
#include <string>
#include <cctype>

#include "ticket_number.hpp"

int main()
{
    for (int i = 0; i < 10; i++)
    {
        std::string ticket = generateTicketNumber();

        int letters = 0;
        int digits = 0;

        for (char character : ticket)
        {
            if (std::isupper(character))
                letters++;

            if (std::isdigit(character))
                digits++;
        }

        std::cout << ticket
                  << " | Length: " << ticket.length()
                  << " | Letters: " << letters
                  << " | Digits: " << digits
                  << std::endl;

        if (ticket.length() != 5 || letters != 3 || digits != 2)
        {
            std::cout << "TEST FAILED!" << std::endl;
            return 1;
        }
    }

    std::cout << "\nTicket number generator test passed!"
              << std::endl;

    return 0;
}
