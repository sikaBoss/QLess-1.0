#include <iostream>
#include <cstdlib>
#include <string>
#include <exception>
#include <chrono>
#include <random>

#include "httplib.h"
#include "firebase_auth.hpp"
#include "json.hpp"
#include "scheduler_runner.hpp"
#include "firestore.hpp"

using json = nlohmann::json;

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

                    // Require verified email.
                    if (!user.emailVerified)
                    {
                        res.status = 403;
                        res.set_content(
                            R"({"message":"Please verify your email first."})",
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

                    if (!loadTicketAssignment(
                            accessToken,
                            registration.sellerId,
                            registration.promotionId,
                            registrationId,
                            assignment,
                            assignmentExists))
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

                    if (!user.emailVerified)
                    {
                        res.status = 403;
                        res.set_content(
                            R"({"message":"Please verify your email first."})",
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
