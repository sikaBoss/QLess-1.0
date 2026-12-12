#include <string>
#include <random>
#include <algorithm>

#include "ticket_number.hpp"

std::string generateTicketNumber()
{
    static std::random_device rd;
    static std::mt19937 generator(rd());

    std::string ticketNumber;

    // Add exactly 3 uppercase letters.
    for (int i = 0; i < 3; i++)
    {
        char letter = 'A' + (generator() % 26);
        ticketNumber += letter;
    }

    // Add exactly 2 digits.
    for (int i = 0; i < 2; i++)
    {
        char digit = '0' + (generator() % 10);
        ticketNumber += digit;
    }

    // Mix the letters and digits.
    std::shuffle(
        ticketNumber.begin(),
        ticketNumber.end(),
        generator);

    return ticketNumber;
}