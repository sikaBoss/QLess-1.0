#include <iostream>
#include <cstdlib>
#include <string>
#include <exception>
#include <chrono>
#include <random>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <cctype>
#include <algorithm>
#include <curl/curl.h>

#include "httplib.h"
#include "firebase_auth.hpp"
#include "json.hpp"
#include "scheduler_runner.hpp"
#include "firestore.hpp"
#include "otp.hpp"

using json = nlohmann::json;

// =====================================================
// REGISTRATION DATE AND TIME HELPERS
// Ghana uses UTC+0.
// =====================================================

long long registrationDateToDays(const std::string &date)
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

    if (month < 1 || month > 12 || day < 1)
        return -1;

    int daysInMonth[] = {
        31, 28, 31, 30, 31, 30,
        31, 31, 30, 31, 30, 31};

    bool leapYear =
        (year % 400 == 0) ||
        (year % 4 == 0 && year % 100 != 0);

    if (leapYear)
        daysInMonth[1] = 29;

    if (day > daysInMonth[month - 1])
        return -1;

    year -= (month <= 2);

    const int era =
        (year >= 0 ? year : year - 399) / 400;

    const unsigned int yearOfEra =
        static_cast<unsigned int>(year - era * 400);

    const unsigned int adjustedMonth =
        static_cast<unsigned int>(
            month + (month > 2 ? -3 : 9));

    const unsigned int dayOfYear =
        (153 * adjustedMonth + 2) / 5 + day - 1;

    const unsigned int dayOfEra =
        yearOfEra * 365 + yearOfEra / 4 -
        yearOfEra / 100 + dayOfYear;

    return static_cast<long long>(era) * 146097 +
           static_cast<long long>(dayOfEra) - 719468;
}

std::string registrationDaysToDate(long long days)
{
    days += 719468;

    const long long era =
        (days >= 0 ? days : days - 146096) / 146097;

    const unsigned int dayOfEra =
        static_cast<unsigned int>(days - era * 146097);

    const unsigned int yearOfEra =
        (dayOfEra - dayOfEra / 1460 +
         dayOfEra / 36524 - dayOfEra / 146096) / 365;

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

int registrationTimeToMinutes(const std::string &time)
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

    if (hours > 23 || minutes > 59)
        return -1;

    return hours * 60 + minutes;
}

std::string getGhanaTodayDate()
{
    std::time_t now = std::time(nullptr);
    std::tm *utc = std::gmtime(&now);

    if (utc == nullptr)
        return "";

    std::ostringstream output;

    output << std::put_time(utc, "%Y-%m-%d");

    return output.str();
}

int getGhanaCurrentMinutes()
{
    std::time_t now = std::time(nullptr);
    std::tm *utc = std::gmtime(&now);

    if (utc == nullptr)
        return -1;

    return utc->tm_hour * 60 + utc->tm_min;
}


// ======================================================
// REGISTRATION WINDOW VALIDATION
// =====================================================

bool isRegistrationCurrentlyOpen(
    const Promotion &promotion,
    std::string &reason)
{
    // MANUAL REGISTRATION
    if (promotion.registrationMode == "manual")
    {
        if (promotion.manualRegistrationOverride == "open")
        {
            reason = "Registration is currently open.";
            return true;
        }

        reason = "Registration is currently closed.";
        return false;
    }

    // Reject unknown registration modes.
    if (promotion.registrationMode != "automatic")
    {
        reason = "Invalid registration mode.";
        return false;
    }

    // AUTOMATIC REGISTRATION

    const std::string today = getGhanaTodayDate();
    const int currentMinutes = getGhanaCurrentMinutes();

    if (today.empty() || currentMinutes < 0)
    {
        reason = "Could not determine the current date and time.";
        return false;
    }

    const long long todayDays =
        registrationDateToDays(today);

    const long long startDays =
        registrationDateToDays(promotion.registrationStartDate);

    const long long promotionStartDays =
        registrationDateToDays(promotion.promotionStartDate);

    const int openingMinutes =
        registrationTimeToMinutes(
            promotion.registrationOpeningTime);

    const int closingMinutes =
        registrationTimeToMinutes(
            promotion.registrationClosingTime);

    // Validate all required settings.
    if (todayDays < 0 ||
        startDays < 0 ||
        promotionStartDays < 0 ||
        promotion.promotionDays < 1 ||
        openingMinutes < 0 ||
        closingMinutes < 0 ||
        openingMinutes == closingMinutes ||
        (promotion.registrationEndPolicy != "promotionStart" &&
         promotion.registrationEndPolicy != "lastButOneDay"))
    {
        reason = "This promotion has an invalid registration schedule.";
        return false;
    }

    if (startDays > promotionStartDays)
    {
        reason = "This promotion has an invalid registration start date.";
        return false;
    }

    // Calculate the last service date.
    const long long lastServiceDays =
        promotionStartDays + promotion.promotionDays - 1;

    // Calculate the final registration date.
    long long finalRegistrationDays;

    if (promotion.registrationEndPolicy == "promotionStart")
    {
        finalRegistrationDays = promotionStartDays - 1;
    }
    else
    {
        finalRegistrationDays = lastServiceDays - 1;
    }

    // Determine whether registration hours cross midnight.
    const bool overnight =
        openingMinutes > closingMinutes;

    bool withinHours;

    if (overnight)
    {
        withinHours =
            currentMinutes >= openingMinutes ||
            currentMinutes < closingMinutes;
    }
    else
    {
        withinHours =
            currentMinutes >= openingMinutes &&
            currentMinutes < closingMinutes;
    }

    // For overnight schedules, early morning belongs
    // to the previous registration date.
    long long effectiveRegistrationDays = todayDays;

    if (overnight && currentMinutes < closingMinutes)
    {
        effectiveRegistrationDays--;
    }

    // Final registration decision.
    if (withinHours &&
        effectiveRegistrationDays >= startDays &&
        effectiveRegistrationDays <= finalRegistrationDays)
    {
        reason = "Registration is currently open.";
        return true;
    }

    if (todayDays < startDays)
    {
        reason = "Registration has not opened yet.";
        return false;
    }

    if (todayDays > finalRegistrationDays)
    {
        reason = "Registration for this promotion has ended.";
        return false;
    }

    reason = "Registration is not open at this time.";
    return false;
}


bool readFirestoreProfile(
    const std::string &token,
    const std::string &collection,
    const std::string &documentId,
    bool &exists,
    json &fields);

bool canRegisterForPromotion(
    const std::string &token,
    const FirebaseUser &user,
    const Promotion &promotion,
    std::string &errorMessage,
    int &errorStatus);

int main()
{

    httplib::Server server;

    const char *firebaseApiKey = std::getenv("FIREBASE_WEB_API_KEY");

    if (firebaseApiKey == nullptr)
    {
        std::cerr << "Firebase Web API key is missing!" << std::endl;
        return 1;
    }

    std::string webApiKey = firebaseApiKey;

    server.set_default_headers({
    {"Access-Control-Allow-Methods", "GET, POST, OPTIONS"},
    {"Access-Control-Allow-Headers", "Content-Type, Authorization"}
});

    server.set_pre_routing_handler(
        [](const httplib::Request &req, httplib::Response &res)
        {
            std::string origin = req.get_header_value("Origin");

            if (origin == "https://qless-three.vercel.app" ||
                origin == "http://127.0.0.1:5500" ||
                origin == "http://localhost:5500" ||
                origin == "http://localhost:3000")
            {
                res.set_header("Access-Control-Allow-Origin", origin);
                res.set_header("Access-Control-Allow-Methods",
                               "GET, POST, PUT, DELETE, OPTIONS");
                res.set_header("Access-Control-Allow-Headers",
                               "Content-Type, Authorization");
                res.set_header("Vary", "Origin");
            }

            if (req.method == "OPTIONS")
            {
                res.status = 204;
                return httplib::Server::HandlerResponse::Handled;
            }

            return httplib::Server::HandlerResponse::Unhandled;
        });
    server.Options("/.*", [](const httplib::Request &req,
                             httplib::Response &res)
                   { res.status = 204; });

    // Home route
    server.Get("/", [](const httplib::Request &req,
                       httplib::Response &res)
               {
                   res.set_content(
                       "QLess C++ Backend is running!",
                       "text/plain");
               });

    // Health-check route
    server.Get("/health", [](const httplib::Request &req,
                             httplib::Response &res)
               {
                   res.set_content(
                       "{\"status\":\"running\",\"message\":\"QLess backend is healthy\"}",
                       "application/json");
               });

    // Generate tickets for a customer's promotion.
    server.Post("/api/tickets/generate",
                [webApiKey](const httplib::Request &req,
                            httplib::Response &res)
                {
                    // Check the Authorization header.
                    if (!req.has_header("Authorization"))
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"message":"Authorization token is required."})",
                            "application/json");
                        return;
                    }

                    std::string authorization =
                        req.get_header_value("Authorization");

                    const std::string prefix = "Bearer ";

                    if (authorization.rfind(prefix, 0) != 0)
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"message":"Invalid authorization format."})",
                            "application/json");
                        return;
                    }

                    std::string idToken =
                        authorization.substr(prefix.length());

                    // Verify the Firebase customer.
                    FirebaseUser user{};

                    if (!getFirebaseAuthenticatedUser(
                            idToken, webApiKey, user))
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"message":"Invalid or expired login session."})",
                            "application/json");
                        return;
                    }

                    // Read request body.
                    json requestData;

                    try
                    {
                        requestData = json::parse(req.body);
                    }
                    catch (...)
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"message":"Invalid request body."})",
                            "application/json");
                        return;
                    }

                    if (!requestData.contains("registrationId") ||
                        !requestData["registrationId"].is_string() ||
                        requestData["registrationId"].get<std::string>().empty())
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"message":"Registration ID is required."})",
                            "application/json");
                        return;
                    }

                    std::string registrationId =
                        requestData["registrationId"].get<std::string>();

                    // Get backend Firestore access token.
                    std::string accessToken = getFirebaseAccessToken();

                    if (accessToken.empty())
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"message":"Could not authenticate with Firestore."})",
                            "application/json");
                        return;
                    }

                    // Load the customer's registration.
                    Registration registration{};

                    if (!loadRegistration(
                            accessToken, registrationId, registration))
                    {
                        res.status = 404;
                        res.set_content(
                            R"({"message":"Registration not found."})",
                            "application/json");
                        return;
                    }

                    // Confirm registration ownership.
                    if (registration.customerId != user.customerId)
                    {
                        res.status = 403;
                        res.set_content(
                            R"({"message":"You cannot access this registration."})",
                            "application/json");
                        return;
                    }

                    // Confirm required promotion details.
                    if (registration.sellerId.empty() ||
                        registration.promotionId.empty())
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"message":"Registration promotion details are incomplete."})",
                            "application/json");
                        return;
                    }

                    // Run the promotion scheduler.
                    if (!runPromotionScheduler(
                            accessToken,
                            registration.sellerId,
                            registration.promotionId))
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"message":"Ticket scheduling could not be completed."})",
                            "application/json");
                        return;
                    }

                    // Check whether this customer received a ticket.
                    TicketAssignment assignment{};
                    bool assignmentExists = false;

                    std::cout << "\n========== TICKET LOOKUP DEBUG ==========" << std::endl;

                    std::cout << "Requested registration ID: "
                              << registrationId << std::endl;

                    std::cout << "Seller ID: "
                              << registration.sellerId << std::endl;

                    std::cout << "Promotion ID: "
                              << registration.promotionId << std::endl;

                    std::cout << "Customer ID: "
                              << registration.customerId << std::endl;

                    bool assignmentLoaded = loadTicketAssignment(
                        accessToken,
                        registration.sellerId,
                        registration.promotionId,
                        registrationId,
                        assignment,
                        assignmentExists);

                    std::cout << "Assignment lookup successful: "
                              << (assignmentLoaded ? "YES" : "NO") << std::endl;

                    std::cout << "Assignment exists: "
                              << (assignmentExists ? "YES" : "NO") << std::endl;

                    if (assignmentExists)
                    {
                        std::cout << "Found registration ID: "
                                  << assignment.registrationId << std::endl;

                        std::cout << "Found ticket number: "
                                  << assignment.ticketNumber << std::endl;
                    }

                    std::cout << "========== END TICKET LOOKUP DEBUG ==========\n"
                              << std::endl;

                    if (!assignmentLoaded)
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"message":"Could not verify ticket assignment."})",
                            "application/json");
                        return;
                    }

                    if (!assignmentExists)
                    {
                        res.status = 409;
                        res.set_content(
                            R"({"message":"Your registration is saved, but no ticket is currently available."})",
                            "application/json");
                        return;
                    }

                    // Return the customer's ticket details.
                    json response;

    response["success"] = true;
    response["message"] = "Ticket generated successfully.";
    response["ticketNumber"] = assignment.ticketNumber;
                    response["registrationId"] = assignment.registrationId;
    response["branchId"] = assignment.branchId;
    response["serviceDate"] = assignment.serviceDate;
    response["groupNumber"] = assignment.groupNumber;
    response["serviceStart"] = assignment.serviceStart;
    response["serviceEnd"] = assignment.serviceEnd;
    response["arrivalTime"] = assignment.arrivalTime;

    res.set_content(response.dump(), "application/json");
    });

    // Cancel a customer's awaiting ticket.
    server.Post("/api/tickets/cancel",
                [webApiKey](const httplib::Request &req,
                            httplib::Response &res)
                {
                    // Step 1: Check Authorization header.
                    if (!req.has_header("Authorization"))
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"message":"Authorization token is required."})",
                            "application/json");
                        return;
                    }

                    std::string authorization =
                        req.get_header_value("Authorization");

                    const std::string prefix = "Bearer ";

                    if (authorization.rfind(prefix, 0) != 0)
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"message":"Invalid authorization format."})",
                            "application/json");
                        return;
                    }

                    std::string idToken =
                        authorization.substr(prefix.length());

                    // Step 2: Verify Firebase customer.
                    FirebaseUser user{};

                    if (!getFirebaseAuthenticatedUser(
                            idToken, webApiKey, user))
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"message":"Invalid or expired login session."})",
                            "application/json");
                        return;
                    }

                    // Step 3: Read registration ID.
                    json requestData;

                    try
                    {
                        requestData = json::parse(req.body);
                    }
                    catch (...)
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"message":"Invalid request body."})",
                            "application/json");
                        return;
                    }

                    if (!requestData.contains("registrationId") ||
                        !requestData["registrationId"].is_string() ||
                        requestData["registrationId"].get<std::string>().empty())
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"message":"Registration ID is required."})",
                            "application/json");
                        return;
                    }

                    std::string registrationId =
                        requestData["registrationId"].get<std::string>();

                    // Step 4: Get Firestore access token.
                    std::string accessToken = getFirebaseAccessToken();

                    if (accessToken.empty())
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"message":"Could not authenticate with Firestore."})",
                            "application/json");
                        return;
                    }

                    // Step 5: Load registration.
                    Registration registration{};

                    if (!loadRegistration(
                            accessToken, registrationId, registration))
                    {
                        res.status = 404;
                        res.set_content(
                            R"({"message":"Registration not found."})",
                            "application/json");
                        return;
                    }

                    // Step 6: Verify registration ownership.
                    if (registration.customerId != user.customerId)
                    {
                        res.status = 403;
                        res.set_content(
                            R"({"message":"You cannot cancel this ticket."})",
                            "application/json");
                        return;
                    }

                    if (registration.sellerId.empty() ||
                        registration.promotionId.empty())
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"message":"Registration promotion details are incomplete."})",
                            "application/json");
                        return;
                    }

                    // Step 7: Acquire scheduler lock.
                    std::string ownerId = "cancel_" + std::to_string(
                            std::chrono::high_resolution_clock::now()
                                .time_since_epoch()
                                .count());

                    if (!acquireSchedulerLock(
                            accessToken,
                            registration.sellerId,
                            registration.promotionId,
                            ownerId))
                    {
                        res.status = 409;
                        res.set_content(
                            R"({"message":"The promotion scheduler is busy. Please try again."})",
                            "application/json");
                        return;
                    }

                    // Step 8: Cancel ticket and reschedule under the same lock.
                    bool cancellationSuccessful = false;
                    bool schedulingSuccessful = false;

                    try
                    {
                        cancellationSuccessful = cancelCustomerTicket(
                            accessToken,
                            registration.sellerId,
                            registration.promotionId,
                            registrationId,
                            user.customerId);

                        if (cancellationSuccessful)
                        {
                            schedulingSuccessful =
                                runPromotionSchedulerWithLock(
                                    accessToken,
                                    registration.sellerId,
                                    registration.promotionId);
                        }
                    }
                    catch (const std::exception &error)
                    {
                        std::cerr << "Cancellation error: "
                                  << error.what() << std::endl;
                    }
                    catch (...)
                    {
                        std::cerr << "Unknown cancellation error."
                                  << std::endl;
                    }

                    // Step 9: Always attempt to release the lock.
                    bool lockReleased = releaseSchedulerLock(
                        accessToken,
                        registration.sellerId,
                        registration.promotionId,
                        ownerId);

                    if (!lockReleased)
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"message":"The operation finished, but the scheduler lock could not be released. Please contact support."})",
                            "application/json");
                        return;
                    }

                    if (!cancellationSuccessful)
                    {
                        res.status = 409;
                        res.set_content(
                            R"({"message":"Ticket could not be cancelled. It may already be cancelled or no longer awaiting."})",
                            "application/json");
                        return;
                    }

                    if (!schedulingSuccessful)
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"success":false,"cancelled":true,"message":"Your ticket was cancelled, but the next customer could not yet be assigned."})",
                            "application/json");
                        return;
                    }

                    // Step 10: Return success.
                    json response;

                    response["success"] = true;
                    response["cancelled"] = true;
                    response["message"] =
                        "Ticket cancelled successfully.";

                    res.set_content(
                        response.dump(),
                        "application/json");
                });

    // =====================================================
    // CUSTOMER REGISTRATION CREATION
    // =====================================================

    server.Post("/api/registrations/create",
                [webApiKey](const httplib::Request &req,
                            httplib::Response &res)
                {
                    // Step 1: Verify Firebase authentication.
                    std::string authorization =
                        req.get_header_value("Authorization");

                    const std::string prefix = "Bearer ";

                    if (authorization.rfind(prefix, 0) != 0)
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"success":false,"message":"Please sign in first."})",
                            "application/json");
                        return;
                    }

                    std::string idToken =
                        authorization.substr(prefix.length());

                    FirebaseUser user{};

                    if (!getFirebaseAuthenticatedUser(
                            idToken, webApiKey, user))
                    {
                        res.status = 401;
                        res.set_content(
                            R"({"success":false,"message":"Your login session is invalid or expired."})",
                            "application/json");
                        return;
                    }

                    // Step 2: Read request body.
                    json requestData;

                    try
                    {
                        requestData = json::parse(req.body);

                        if (!requestData.is_object())
                        {
                            throw std::runtime_error(
                                "Request must be a JSON object.");
                        }
                    }
                    catch (...)
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"message":"Invalid request body."})",
                            "application/json");
                        return;
                    }

                    // Read required string fields.
                    auto readString =
                        [&](const std::string &field) -> std::string
                    {
                        if (!requestData.contains(field) ||
                            !requestData[field].is_string())
                        {
                            return "";
                        }

                        return requestData[field].get<std::string>();
                    };

                    std::string fullName = readString("fullName");
                    std::string promoID = readString("promoID");
                    std::string sellerId = readString("sellerId");
                    std::string promotionId = readString("promotionId");
                    std::string branchId = readString("branchId");

                    if (fullName.find_first_not_of(" \t\r\n") ==
                            std::string::npos ||
                        promoID.empty() ||
                        sellerId.empty() ||
                        promotionId.empty() ||
                        branchId.empty())
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"message":"Please provide your name, promotion code and branch."})",
                            "application/json");
                        return;
                    }

                    // Prevent malformed Firestore path segments.
                    if (sellerId.find('/') != std::string::npos ||
                        promotionId.find('/') != std::string::npos ||
                        branchId.find('/') != std::string::npos)
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"message":"Invalid promotion or branch information."})",
                            "application/json");
                        return;
                    }

                    // Step 3: Get backend Firestore access token.
                    std::string accessToken =
                        getFirebaseAccessToken();

                    if (accessToken.empty())
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"success":false,"message":"Could not authenticate with Firestore."})",
                            "application/json");
                        return;
                    }

                    // Step 4: Load trusted promotion settings.
                    Promotion promotion{};

                    if (!loadPromotion(
                            accessToken,
                            sellerId,
                            promotionId,
                            promotion))
                    {
                        res.status = 404;
                        res.set_content(
                            R"({"success":false,"code":"PROMOTION_NOT_FOUND","message":"This promotion could not be found."})",
                            "application/json");
                        return;
                    }

                    // Step 4A: Prevent sellers and their staff
                    // from registering for their own promotions.

                    std::string ownershipError;
                    int ownershipStatus = 403;

                    if (!canRegisterForPromotion(
                            accessToken,
                            user,
                            promotion,
                            ownershipError,
                            ownershipStatus))
                    {
                        res.status = ownershipStatus;

                        res.set_content(
                            json{
                                {"success", false},
                                {"message", ownershipError}}
                                .dump(),
                            "application/json");

                        return;
                    }

                    // Compare promotion codes without case sensitivity.
                    std::string suppliedCode = promoID;
                    std::string storedCode = promotion.promoID;

                    for (char &character : suppliedCode)
                    {
                        character = static_cast<char>(
                            std::toupper(
                                static_cast<unsigned char>(character)));
                    }

                    for (char &character : storedCode)
                    {
                        character = static_cast<char>(
                            std::toupper(
                                static_cast<unsigned char>(character)));
                    }

                    if (suppliedCode != storedCode)
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"message":"The promotion code does not match."})",
                            "application/json");
                        return;
                    }

                    // Step 5: Confirm selected branch participates.
                    bool branchParticipates = false;

                    for (const std::string &id : promotion.branchIds)
                    {
                        if (id == branchId)
                        {
                            branchParticipates = true;
                            break;
                        }
                    }

                    if (!branchParticipates)
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"code":"BRANCH_NOT_PARTICIPATING","message":"This branch is not participating in the promotion."})",
                            "application/json");
                        return;
                    }

                    // Step 6: Check the actual registration schedule.
                    std::string scheduleMessage;

                    if (!isRegistrationCurrentlyOpen(
                            promotion, scheduleMessage))
                    {
                        json response;

                        response["success"] = false;
                        response["code"] = "REGISTRATION_CLOSED";
                        response["message"] = scheduleMessage;

                        res.status = 403;
                        res.set_content(
                            response.dump(),
                            "application/json");
                        return;
                    }

                    // Step 7: Build registration from trusted data.
                    Registration registration{};

                    registration.customerId = user.customerId;
                    registration.fullName = fullName;
                    registration.email = user.email;
                    registration.sellerId = promotion.sellerId;
                    registration.promotionId = promotion.promotionId;
                    registration.promoID = promotion.promoID;
                    registration.branchId = branchId;

                    registration.status = "registered";

                    registration.registrationMode =
                        promotion.registrationMode;

                    registration.manualRegistrationOverride =
                        promotion.manualRegistrationOverride;

                    registration.registrationStartDate =
                        promotion.registrationStartDate;

                    registration.registrationOpeningTime =
                        promotion.registrationOpeningTime;

                    registration.registrationClosingTime =
                        promotion.registrationClosingTime;

                    registration.promotionStartDate =
                        promotion.promotionStartDate;

                    registration.promotionDays =
                        promotion.promotionDays;

                    registration.registrationEndPolicy =
                        promotion.registrationEndPolicy;

                    // Step 8: Create registration transactionally.
                    RegistrationCreateResult result{};

                    std::vector<Branch> availableBranches;

                    bool created = createCustomerRegistration(
                        accessToken,
                        registration,
                        result,
                        availableBranches);

                    // Step 9: Return successful registration.
                    if (created && result.success)
                    {
                        json response;

                        response["success"] = true;
                        response["code"] = result.code;
                        response["message"] = result.message;
                        response["registrationId"] =
                            result.registrationId;

                        res.status = 201;
                        res.set_content(
                            response.dump(),
                            "application/json");

                        return;
                    }

                    // Step 10: Return alternative branches if full.
                    json response;

                    response["success"] = false;
                    response["code"] = result.code;
                    response["message"] = result.message;

                    if (result.code == "BRANCH_FULL")
                    {
                        response["availableBranches"] = json::array();

                        for (const Branch &branch : availableBranches)
                        {
                            json branchData;

                            branchData["branchId"] = branch.branchId;
                            branchData["branchName"] = branch.branchName;
                            branchData["branchAddress"] =
                                branch.branchAddress;
                            branchData["branchCapacity"] =
                                branch.branchCapacity;

                            response["availableBranches"].push_back(
                                branchData);
                        }

                        res.status = 409;
                    }
                    else if (result.code == "ALREADY_REGISTERED" ||
                             result.code == "TRANSACTION_CONFLICT")
                    {
                        res.status = 409;
                    }
                    else if (result.code == "INVALID_REGISTRATION" ||
                             result.code == "BRANCH_NOT_PARTICIPATING")
                    {
                        res.status = 400;
                    }
                    else
                    {
                        res.status = 500;
                    }

                    res.set_content(
                        response.dump(),
                        "application/json");
                });

    // ======================================================
    // SHARED VALIDATION FOR PROMOTION OTP REQUESTS
    // ======================================================

    auto prepareOtpRequest = [&](const httplib::Request &req, FirebaseUser &user, Promotion &promotion, std::string &firestoreToken, std::string &normalizedEmail, std::string &errorMessage, int &errorStatus) -> bool
    {
        errorStatus = 400;
        errorMessage = "Invalid OTP request.";

        std::string authorization =
            req.get_header_value("Authorization");

        const std::string prefix = "Bearer ";

        if (authorization.rfind(prefix, 0) != 0)
        {
            errorStatus = 401;
            errorMessage = "Authentication required.";
            return false;
        }

        std::string idToken =
            authorization.substr(prefix.size());

        if (!getFirebaseAuthenticatedUser(
                idToken, webApiKey, user))
        {
            errorStatus = 401;
            errorMessage = "Your session has expired. Please sign in again.";
            return false;
        }

        normalizedEmail = user.email;

        std::transform(
            normalizedEmail.begin(),
            normalizedEmail.end(),
            normalizedEmail.begin(),
            [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });

        try
        {
            json body = json::parse(req.body);

            if (!body.contains("sellerId") ||
                !body.contains("promotionId") ||
                !body.contains("promoID") ||
                !body["sellerId"].is_string() ||
                !body["promotionId"].is_string() ||
                !body["promoID"].is_string())
            {
                errorMessage = "Promotion information is incomplete.";
                return false;
            }

            std::string sellerId =
                body["sellerId"].get<std::string>();

            std::string promotionId =
                body["promotionId"].get<std::string>();

            std::string suppliedPromoID =
                body["promoID"].get<std::string>();

            if (sellerId.empty() ||
                promotionId.empty() ||
                suppliedPromoID.empty())
            {
                errorMessage = "Promotion information is incomplete.";
                return false;
            }

            // Prevent invalid Firestore document paths.
            auto validPathId = [](const std::string &value)
            {
                return value.find('/') == std::string::npos &&
                       value.find('\\') == std::string::npos &&
                       value != "." &&
                       value != "..";
            };

            if (!validPathId(sellerId) ||
                !validPathId(promotionId))
            {
                errorMessage = "Invalid promotion information.";
                return false;
            }

            firestoreToken = getFirebaseAccessToken();

            if (firestoreToken.empty())
            {
                errorStatus = 503;
                errorMessage = "Could not connect to the registration service.";
                return false;
            }

            if (!loadPromotion(
                    firestoreToken,
                    sellerId,
                    promotionId,
                    promotion))
            {
                errorStatus = 404;
                errorMessage = "Promotion could not be found.";
                return false;
            }

            // Prevent sellers and their staff from registering
            // for promotions belonging to their own seller account.

            if (!canRegisterForPromotion(
                    firestoreToken,
                    user,
                    promotion,
                    errorMessage,
                    errorStatus))
            {
                return false;
            }

            std::string trustedPromoID = promotion.promoID;

            std::transform(
                trustedPromoID.begin(),
                trustedPromoID.end(),
                trustedPromoID.begin(),
                [](unsigned char c)
                {
                    return static_cast<char>(std::toupper(c));
                });

            std::transform(
                suppliedPromoID.begin(),
                suppliedPromoID.end(),
                suppliedPromoID.begin(),
                [](unsigned char c)
                {
                    return static_cast<char>(std::toupper(c));
                });

            if (trustedPromoID != suppliedPromoID)
            {
                errorMessage = "The promotion code is invalid.";
                return false;
            }

            return true;
        }
        catch (const std::exception &error)
        {
            std::cerr << "OTP request validation error: "
                      << error.what() << std::endl;

            errorMessage = "Invalid request information.";
            return false;
        }
    };

    // ======================================================
    // REQUEST PROMOTION EMAIL OTP
    // ======================================================

    server.Post("/api/registration-otp/request",
                [&](const httplib::Request &req,
                    httplib::Response &res)
                {
                    std::cout << "[OTP] Request endpoint reached."
                              << std::endl;
                    FirebaseUser user;
                    Promotion promotion;

                    std::string firestoreToken;
                    std::string normalizedEmail;
                    std::string errorMessage;
                    int errorStatus = 400;

                    if (!prepareOtpRequest(
                            req,
                            user,
                            promotion,
                            firestoreToken,
                            normalizedEmail,
                            errorMessage,
                            errorStatus))
                    {
                        res.status = errorStatus;
                        res.set_content(
                            json{
                                {"success", false},
                                {"message", errorMessage}}
                                .dump(),
                            "application/json");

                        std::cerr << "[OTP] Request preparation failed: "
                                  << errorMessage << std::endl;
                        return;
                    }

                    const std::string challengeId =
                        getPromotionVerificationDocumentId(
                            user.customerId,
                            promotion.promotionId);

                    std::string otp;

                    if (!generatePromotionOtp(otp))
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"success":false,"message":"Could not generate a verification code."})",
                            "application/json");
                        return;
                    }

                    std::string otpHash;

                    if (!hashPromotionOtp(
                            user.customerId,
                            normalizedEmail,
                            promotion.promotionId,
                            otp,
                            otpHash))
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"success":false,"message":"Could not prepare your verification code."})",
                            "application/json");
                        return;
                    }

                    const std::int64_t currentTime =
                        static_cast<std::int64_t>(std::time(nullptr));

                    const std::int64_t expiryTime =
                        currentTime + 600;
                        
                    PromotionOtpResult result;

                    std::cout << "[OTP] Customer ID: "
                              << user.customerId << std::endl;

                    std::cout << "[OTP] Promotion ID: "
                              << promotion.promotionId << std::endl;

                    bool reservationProcessed = reservePromotionOtpChallenge(
                        firestoreToken,
                        user.customerId,
                        normalizedEmail,
                        promotion.promotionId,
                        challengeId,
                        otpHash,
                        currentTime,
                        expiryTime,
                        result);

                    std::cout << "[OTP] Reservation result: "
                              << result.code
                              << " | "
                              << result.message
                              << std::endl;

                    // Firestore operation failed.
                    if (!reservationProcessed)
                    {
                        res.status = 500;
                        res.set_content(
                            json{
                                {"success", false},
                                {"message", result.message.empty()
                                                ? "Could not prepare your verification code."
                                                : result.message}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    // Customer has already verified this promotion.
                    if (result.alreadyVerified)
                    {
                        res.status = 200;
                        res.set_content(
                            json{
                                {"success", true},
                                {"alreadyVerified", true},
                                {"message", "Your email is already verified for this promotion."}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    // Verification has already been consumed.
                    if (result.alreadyConsumed)
                    {
                        res.status = 409;
                        res.set_content(
                            json{
                                {"success", false},
                                {"code", "OTP_CONSUMED"},
                                {"message", "You have already registered for this promotion."}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    // Resend cooldown is still active.
                    if (result.resendAfterSeconds > 0)
                    {
                        res.status = 429;
                        res.set_content(
                            json{
                                {"success", false},
                                {"message", "Please wait before requesting another code."},
                                {"resendAfterSeconds", result.resendAfterSeconds}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    // Firestore operation succeeded, but no OTP was reserved.
                    if (!result.success)
                    {
                        res.status = 400;
                        res.set_content(
                            json{
                                {"success", false},
                                {"message", result.message.empty()
                                                ? "Could not request a verification code."
                                                : result.message}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    std::string deliveryError;

                    if (!sendPromotionOtpEmail(
                            normalizedEmail,
                            user.email,
                            promotion.promoID,
                            otp,
                            deliveryError))
                    {
                        invalidatePromotionOtpChallenge(
                            firestoreToken,
                            user.customerId,
                            promotion.promotionId,
                            challengeId);

                        std::cerr << "OTP email delivery failed: "
                                  << deliveryError << std::endl;

                        res.status = 502;
                        res.set_content(
                            R"({"success":false,"message":"We could not send your verification code. Please try again."})",
                            "application/json");
                        return;
                    }

                    if (!activatePromotionOtpChallenge(
                            firestoreToken,
                            user.customerId,
                            promotion.promotionId,
                            challengeId))
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"success":false,"message":"Your email was sent, but verification could not be activated. Please contact support."})",
                            "application/json");
                        return;
                    }

                    res.status = 200;
                    res.set_content(
                        R"({"success":true,"message":"A verification code has been sent to your email.","expiresIn":600,"resendAfterSeconds":60})",
                        "application/json");
                });

    // ======================================================
    // VERIFY PROMOTION EMAIL OTP
    // ======================================================

    server.Post("/api/registration-otp/verify",
                [&](const httplib::Request &req,
                    httplib::Response &res)
                {
                    FirebaseUser user;
                    Promotion promotion;

                    std::string firestoreToken;
                    std::string normalizedEmail;
                    std::string errorMessage;
                    int errorStatus = 400;

                    if (!prepareOtpRequest(
                            req,
                            user,
                            promotion,
                            firestoreToken,
                            normalizedEmail,
                            errorMessage,
                            errorStatus))
                    {
                        res.status = errorStatus;
                        res.set_content(
                            json{
                                {"success", false},
                                {"message", errorMessage}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    json body;

                    try
                    {
                        body = json::parse(req.body);
                    }
                    catch (...)
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"message":"Invalid request information."})",
                            "application/json");
                        return;
                    }

                    if (!body.contains("otp") ||
                        !body["otp"].is_string())
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"message":"Enter your six-digit verification code."})",
                            "application/json");
                        return;
                    }

                    std::string otp =
                        body["otp"].get<std::string>();

                    if (otp.length() != 6 ||
                        !std::all_of(
                            otp.begin(),
                            otp.end(),
                            [](unsigned char c)
                            {
                                return std::isdigit(c);
                            }))
                    {
                        res.status = 400;
                        res.set_content(
                            R"({"success":false,"message":"The verification code must contain six digits."})",
                            "application/json");
                        return;
                    }

                    std::string providedHash;

                    if (!hashPromotionOtp(
                            user.customerId,
                            normalizedEmail,
                            promotion.promotionId,
                            otp,
                            providedHash))
                    {
                        res.status = 500;
                        res.set_content(
                            R"({"success":false,"message":"Could not verify your code."})",
                            "application/json");

                        std::cerr << "[OTP] Failed to generate OTP hash."
                                  << std::endl;
                        return;
                    }

                    const std::int64_t currentTime =
                        static_cast<std::int64_t>(std::time(nullptr));

                    PromotionOtpResult result;

                    bool verificationProcessed = verifyPromotionOtpChallenge(
                        firestoreToken,
                        user.customerId,
                        normalizedEmail,
                        promotion.promotionId,
                        providedHash,
                        currentTime,
                        result);

                    // Firestore operation itself failed.
                    if (!verificationProcessed)
                    {
                        res.status = 500;
                        res.set_content(
                            json{
                                {"success", false},
                                {"verified", false},
                                {"message", "Could not verify your code. Please try again."}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    // Firestore operation succeeded, but the OTP was incorrect,
                    // expired, locked, or otherwise invalid.
                    if (!result.success)
                    {
                        res.status = 400;
                        res.set_content(
                            json{
                                {"success", false},
                                {"verified", false},
                                {"code", result.code},
                                {"message", result.message.empty()
                                                ? "The verification code is incorrect or expired."
                                                : result.message},
                                {"attemptsRemaining", result.attemptsRemaining}}
                                .dump(),
                            "application/json");
                        return;
                    }

                    // OTP successfully verified.
                    res.status = 200;
                    res.set_content(
                        json{
                            {"success", true},
                            {"verified", true},
                            {"message", "Your email has been verified for this promotion."}}
                            .dump(),
                        "application/json");
                });

    // Render provides its own PORT environment variable.
    int port = 8080;

    const char *renderPort = std::getenv("PORT");

    if (renderPort != nullptr)
    {
        port = std::stoi(renderPort);
    }

    std::cout << "QLess backend running on port "
              << port << std::endl;

    if (!server.listen("0.0.0.0", port))
    {
        std::cerr << "Could not start QLess server!"
                  << std::endl;
        return 1;
    }
    return 0;
}

    bool readFirestoreProfile(
        const std::string &token,
        const std::string &collection,
        const std::string &documentId,
        bool &exists,
        json &fields)
    {
        exists = false;
        fields = json::object();

        if (token.empty() ||
            documentId.empty() ||
            documentId.find('/') != std::string::npos ||
            documentId.find('\\') != std::string::npos ||
            documentId == "." ||
            documentId == "..")
        {
            return false;
        }

        const std::string url =
            "https://firestore.googleapis.com/v1/projects/"
            "qless-8905c/databases/(default)/documents/" +
            collection + "/" + documentId;

        CURL *curl = curl_easy_init();

        if (!curl)
            return false;

        std::string response;

        struct curl_slist *headers = nullptr;

        const std::string authorization =
            "Authorization: Bearer " + token;

        headers = curl_slist_append(
            headers,
            authorization.c_str());

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

        CURLcode result = curl_easy_perform(curl);

        long httpStatus = 0;

        curl_easy_getinfo(
            curl,
            CURLINFO_RESPONSE_CODE,
            &httpStatus);

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (result != CURLE_OK)
        {
            std::cerr << "Firestore profile request failed: "
                      << curl_easy_strerror(result) << std::endl;
            return false;
        }

        // A missing profile is a valid result.
        if (httpStatus == 404)
        {
            exists = false;
            return true;
        }

        if (httpStatus != 200)
        {
            std::cerr << "Firestore profile request returned HTTP "
                      << httpStatus << ": "
                      << response << std::endl;
            return false;
        }

        try
        {
            json data = json::parse(response);

            if (!data.contains("fields") ||
                !data["fields"].is_object())
            {
                return false;
            }

            fields = data["fields"];
            exists = true;

            return true;
        }
        catch (const std::exception &error)
        {
            std::cerr << "Could not read Firestore profile: "
                      << error.what() << std::endl;
            return false;
        }
    }

    bool canRegisterForPromotion(
        const std::string &token,
        const FirebaseUser &user,
        const Promotion &promotion,
        std::string &errorMessage,
        int &errorStatus)
    {
        errorMessage.clear();
        errorStatus = 403;

        bool sellerExists = false;
        bool staffExists = false;

        json sellerFields;
        json staffFields;

        // Check seller profile.
        if (!readFirestoreProfile(
                token, "sellers", user.customerId,
                sellerExists, sellerFields))
        {
            errorStatus = 503;
            errorMessage = "Could not verify your account. Please try again.";
            return false;
        }

        // Check staff profile.
        if (!readFirestoreProfile(
                token, "staffProfiles", user.customerId,
                staffExists, staffFields))
        {
            errorStatus = 503;
            errorMessage = "Could not verify your account. Please try again.";
            return false;
        }

        // An account should not have both profiles.
        if (sellerExists && staffExists)
        {
            errorMessage = "Your account profile could not be verified.";
            return false;
        }

        // SELLER CHECK
        if (sellerExists)
        {
            if (!sellerFields.contains("role") ||
                !sellerFields["role"].is_object() ||
                !sellerFields["role"].contains("stringValue") ||
                !sellerFields["role"]["stringValue"].is_string() ||
                sellerFields["role"]["stringValue"] != "seller")
            {
                errorMessage = "Your seller account could not be verified.";
                return false;
            }

            if (user.customerId == promotion.sellerId)
            {
                errorMessage = "You cannot register for your own promotion.";
                return false;
            }

            return true;
        }

        // STAFF CHECK
        if (staffExists)
        {
            if (!staffFields.contains("role") ||
                !staffFields["role"].is_object() ||
                !staffFields["role"].contains("stringValue") ||
                !staffFields["role"]["stringValue"].is_string() ||
                staffFields["role"]["stringValue"] != "staff" ||
                !staffFields.contains("sellerId") ||
                !staffFields["sellerId"].is_object() ||
                !staffFields["sellerId"].contains("stringValue") ||
                !staffFields["sellerId"]["stringValue"].is_string())
            {
                errorMessage = "Your staff account could not be verified.";
                return false;
            }

            // Deactivated staff can register as ordinary customers.
            // Only active staff are restricted from their employer's promotions.
            if (!staffFields.contains("status") ||
                !staffFields["status"].is_object() ||
                !staffFields["status"].contains("stringValue") ||
                !staffFields["status"]["stringValue"].is_string())
            {
                errorMessage = "Your staff account could not be verified.";
                return false;
            }

            const std::string staffStatus =
                staffFields["status"]["stringValue"].get<std::string>();

            if (staffStatus == "inactive")
            {
                return true;
            }

            if (staffStatus != "active")
            {
                errorMessage = "Your staff account status could not be verified.";
                return false;
            }
            const std::string employerSellerId =
                staffFields["sellerId"]["stringValue"].get<std::string>();

            if (employerSellerId.empty())
            {
                errorMessage = "Your staff account could not be verified.";
                return false;
            }

            if (employerSellerId == promotion.sellerId)
            {
                errorMessage =
                    "You cannot register for a promotion belonging to your employer.";
                return false;
            }

            return true;
        }

        // Ordinary customer.
        return true;
    }


