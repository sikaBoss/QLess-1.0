#include <iostream>
#include <string>
#include <sstream>
#include <ctime>
#include <iomanip>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <random>
#include <algorithm>
#include <openssl/sha.h>
#include <cstdint>
#include <limits>

#include <curl/curl.h>

#include "json.hpp"
#include "firebase_auth.hpp"
#include "firestore.hpp"
#include "ticket_number.hpp"
#include "otp.hpp"

using json = nlohmann::json;

std::string generateRegistrationId()
{
    static std::random_device randomDevice;
    static std::mt19937_64 generator(randomDevice());

    std::uniform_int_distribution<unsigned long long> distribution;

    std::ostringstream id;
    id << std::hex
       << distribution(generator)
       << distribution(generator);

    return id.str();
}

static std::string formatUtcTimestamp(std::time_t timestamp)
{
    std::tm utcTime{};

#ifdef _WIN32
    if (gmtime_s(&utcTime, &timestamp) != 0)
        return "";
#else
    if (gmtime_r(&timestamp, &utcTime) == nullptr)
        return "";
#endif

    std::ostringstream output;

    output << std::put_time(
        &utcTime,
        "%Y-%m-%dT%H:%M:%SZ");

    return output.str();
}

static std::time_t parseFirestoreTimestamp(const std::string &timestamp)
{
    std::tm utcTime{};

    std::istringstream input(timestamp);

    input >> std::get_time(
                 &utcTime,
                 "%Y-%m-%dT%H:%M:%S");

    if (input.fail())
        return 0;

#ifdef _WIN32
    std::time_t result = _mkgmtime(&utcTime);
#else
    std::time_t result = timegm(&utcTime);
#endif

    if (result == -1)
        return 0;

    return result;
}

static std::string getLockExpiryFromDocument(const json &lockData)
{
    try
    {
        if (!lockData.contains("fields"))
            return "";

        const json &fields = lockData["fields"];

        if (!fields.contains("lockUntil"))
            return "";

        const json &lockUntil = fields["lockUntil"];

        if (!lockUntil.contains("timestampValue"))
            return "";

        return lockUntil["timestampValue"].get<std::string>();
    }
    catch (...)
    {
        return "";
    }
}

static std::string getSchedulerLockExpiry()
{
    std::time_t expiryTime =
        std::time(nullptr) + (11 * 60);

    return formatUtcTimestamp(expiryTime);
}

static std::string getCurrentUtcTimestamp()
{
    return formatUtcTimestamp(std::time(nullptr));
}

// Receives Firestore responses.
size_t firestoreWriteCallback(
    void *contents,
    size_t size,
    size_t count,
    void *userData)
{
    size_t totalSize = size * count;

    std::string *response =
        static_cast<std::string *>(userData);

    response->append(
        static_cast<char *>(contents),
        totalSize);

    return totalSize;
}

// Tests Firestore connection.
bool testFirestoreConnection()
{
    std::string accessToken = getFirebaseAccessToken();

    if (accessToken.empty())
    {
        std::cerr << "Could not authenticate with Google."
                  << std::endl;
        return false;
    }

    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents:listCollectionIds";

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize Firestore request."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization =
        "Authorization: Bearer " + accessToken;

    headers = curl_slist_append(headers, authorization.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "{}");

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Firestore connection failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore returned HTTP "
                      << httpStatus << std::endl;

            if (data.contains("error"))
                std::cerr << data["error"]["message"] << std::endl;

            return false;
        }

        std::cout << "Firestore connection successful!"
                  << std::endl;

        std::cout << "Root collections:" << std::endl;

        if (data.contains("collectionIds"))
        {
            for (const auto &collection : data["collectionIds"])
                std::cout << "- " << collection << std::endl;
        }
        else
        {
            std::cout << "No root collections returned."
                      << std::endl;
        }

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not read Firestore response: "
                  << error.what() << std::endl;
        return false;
    }
}

// Creates a test document.
bool createFirestoreTestDocument(const std::string &token)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents/"
        "firestore_write_tests?documentId=cpp_test_001";

    json document;

    document["fields"]["message"]["stringValue"] =
        "Hello from QLess C++ backend!";

    document["fields"]["status"]["stringValue"] =
        "Firestore writing successful";

    document["fields"]["createdBy"]["stringValue"] = "C++";

    std::string requestBody = document.dump();

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize Firestore write."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authorization.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, requestBody.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                     static_cast<long>(requestBody.size()));

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Firestore write failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    if (httpStatus == 200)
    {
        std::cout << "Firestore test document created!"
                  << std::endl;
        return true;
    }

    std::cerr << "Firestore returned HTTP "
              << httpStatus << std::endl;

    return false;
}

// Reads customer registrations.
bool readCustomerRegistrations(const std::string &token)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents/registrations";

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize registration request."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authorization.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Registration reading failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore returned HTTP "
                      << httpStatus << std::endl;

            if (data.contains("error"))
                std::cerr << data["error"]["message"] << std::endl;

            return false;
        }

        std::cout << "\nRegistration reading successful!"
                  << std::endl;

        if (!data.contains("documents"))
        {
            std::cout << "No customer registrations found."
                      << std::endl;
            return true;
        }

        std::cout << "Customer registrations:" << std::endl;

        for (const auto &registration : data["documents"])
        {
            std::cout << "\nDocument: "
                      << registration["name"] << std::endl;

            if (!registration.contains("fields"))
                continue;

            const auto &fields = registration["fields"];

            if (fields.contains("fullName"))
                std::cout << "Name: "
                          << fields["fullName"]["stringValue"] << std::endl;

            if (fields.contains("email"))
                std::cout << "Email: "
                          << fields["email"]["stringValue"] << std::endl;

            if (fields.contains("customerId"))
                std::cout << "Customer ID: "
                          << fields["customerId"]["stringValue"] << std::endl;

            if (fields.contains("sellerId"))
                std::cout << "Seller ID: "
                          << fields["sellerId"]["stringValue"] << std::endl;

            if (fields.contains("promotionId"))
                std::cout << "Promotion ID: "
                          << fields["promotionId"]["stringValue"] << std::endl;

            if (fields.contains("branchId"))
                std::cout << "Branch ID: "
                          << fields["branchId"]["stringValue"] << std::endl;
        }

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not read registration data: "
                  << error.what() << std::endl;
        return false;
    }
}

bool readPromotion(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents/sellers/" +
        sellerId + "/promotions/" + promotionId;

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize promotion request."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(
        headers,
        authorization.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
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
        std::cerr << "Promotion request failed: "
                  << curl_easy_strerror(result)
                  << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore error: "
                      << data.dump(2)
                      << std::endl;
            return false;
        }

        if (!data.contains("fields"))
        {
            std::cout << "Promotion has no fields." << std::endl;
            return false;
        }

        json fields = data["fields"];

        std::cout << "\nPromotion read successfully!\n"
                  << std::endl;

        std::cout << "Promotion details:" << std::endl;

        if (fields.contains("promotionName"))
            std::cout << "Name: "
                      << fields["promotionName"]["stringValue"]
                      << std::endl;

        if (fields.contains("promoID"))
            std::cout << "Promo ID: "
                      << fields["promoID"]["stringValue"]
                      << std::endl;

        if (fields.contains("promotionStartDate"))
            std::cout << "Start date: "
                      << fields["promotionStartDate"]["stringValue"]
                      << std::endl;

        if (fields.contains("promotionDays"))
            std::cout << "Promotion days: "
                      << fields["promotionDays"]["integerValue"]
                      << std::endl;

        if (fields.contains("registrationMode"))
            std::cout << "Registration mode: "
                      << fields["registrationMode"]["stringValue"]
                      << std::endl;

        if (fields.contains("customersPerGroup"))
            std::cout << "Customers per group: "
                      << fields["customersPerGroup"]["integerValue"]
                      << std::endl;

        if (fields.contains("startingTime"))
            std::cout << "Starting time: "
                      << fields["startingTime"]["stringValue"]
                      << std::endl;

        if (fields.contains("endingTime"))
            std::cout << "Ending time: "
                      << fields["endingTime"]["stringValue"]
                      << std::endl;

        if (fields.contains("branchIds"))
        {
            std::cout << "Branches:" << std::endl;

            for (const auto &branch :
                 fields["branchIds"]["arrayValue"]["values"])
            {
                std::cout << "- "
                          << branch["stringValue"]
                          << std::endl;
            }
        }

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not read promotion data: "
                  << error.what()
                  << std::endl;
        return false;
    }
}

bool readBranch(
    const std::string &token,
    const std::string &sellerId,
    const std::string &branchId)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents/sellers/" +
        sellerId + "/branches/" + branchId;

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize branch request."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(
        headers,
        authorization.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Branch request failed: "
                  << curl_easy_strerror(result)
                  << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore error: "
                      << data.dump(2)
                      << std::endl;
            return false;
        }

        if (!data.contains("fields"))
        {
            std::cout << "Branch has no fields." << std::endl;
            return false;
        }

        json fields = data["fields"];

        std::cout << "\nBranch read successfully!\n"
                  << std::endl;

        std::cout << "Branch details:" << std::endl;

        if (fields.contains("branchName"))
            std::cout << "Branch name: "
                      << fields["branchName"]["stringValue"]
                      << std::endl;

        if (fields.contains("branchAddress"))
            std::cout << "Branch address: "
                      << fields["branchAddress"]["stringValue"]
                      << std::endl;

        if (fields.contains("branchCapacity"))
            std::cout << "Branch capacity: "
                      << fields["branchCapacity"]["integerValue"]
                      << std::endl;

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not read branch data: "
                  << error.what()
                  << std::endl;
        return false;
    }
}

bool loadCustomerRegistrations(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    std::vector<Registration> &registrations)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents:runQuery";

    json query;

    query["structuredQuery"]["from"] = {
        {{"collectionId", "registrations"}}};

    query["structuredQuery"]["where"]["compositeFilter"]["op"] = "AND";

    query["structuredQuery"]["where"]["compositeFilter"]["filters"] = {
        {{"fieldFilter",
          {{"field", {{"fieldPath", "sellerId"}}},
           {"op", "EQUAL"},
           {"value", {{"stringValue", sellerId}}}}}},
        {{"fieldFilter",
          {{"field", {{"fieldPath", "promotionId"}}},
           {"op", "EQUAL"},
           {"value", {{"stringValue", promotionId}}}}}},
        {{"fieldFilter",
          {{"field", {{"fieldPath", "status"}}},
           {"op", "EQUAL"},
           {"value", {{"stringValue", "registered"}}}}}}};

    query["structuredQuery"]["orderBy"] = {
        {{"field", {{"fieldPath", "registeredAt"}}},
         {"direction", "ASCENDING"}}};

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize registration query."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authorization.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");

    std::string requestBody = query.dump();

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, requestBody.c_str());

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Registration query failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore query error: "
                      << data.dump(2) << std::endl;
            return false;
        }

        registrations.clear();

        for (const auto &resultItem : data)
        {
            if (!resultItem.contains("document"))
                continue;

            const json &document = resultItem["document"];

            if (!document.contains("fields"))
                continue;

            const json &fields = document["fields"];

            Registration customer{};

            // Helper for reading string fields.
            auto readString = [&](const std::string &field, std::string &value)
            {
                if (fields.contains(field) &&
                    fields[field].contains("stringValue"))
                {
                    value = fields[field]["stringValue"].get<std::string>();
                }
            };

            // Helper for reading integer fields.
            auto readInteger = [&](const std::string &field, int &value)
            {
                if (fields.contains(field) &&
                    fields[field].contains("integerValue"))
                {
                    value = std::stoi(
                        fields[field]["integerValue"].get<std::string>());
                }
            };

            // Extract the registration document ID.
            std::string documentName = document["name"].get<std::string>();

            size_t lastSlash = documentName.find_last_of('/');

            customer.registrationId = documentName.substr(lastSlash + 1);

            // Read customer information.
            readString("customerId", customer.customerId);
            readString("fullName", customer.fullName);
            readString("email", customer.email);

            // Read promotion information.
            readString("sellerId", customer.sellerId);
            readString("promotionId", customer.promotionId);
            readString("promoID", customer.promoID);
            readString("branchId", customer.branchId);

            // Read registration status and timestamp.
            readString("status", customer.status);

            if (fields.contains("registeredAt") &&
                fields["registeredAt"].contains("timestampValue"))
            {
                customer.registeredAt =
                    fields["registeredAt"]["timestampValue"].get<std::string>();
            }

            // Read the registration settings saved at registration time.
            readString("registrationMode", customer.registrationMode);

            readString(
                "manualRegistrationOverride",
                customer.manualRegistrationOverride);

            readString(
                "registrationStartDate",
                customer.registrationStartDate);

            readString(
                "registrationOpeningTime",
                customer.registrationOpeningTime);

            readString(
                "registrationClosingTime",
                customer.registrationClosingTime);

            readString(
                "promotionStartDate",
                customer.promotionStartDate);

            readInteger("promotionDays", customer.promotionDays);

            readString(
                "registrationEndPolicy",
                customer.registrationEndPolicy);

            // Add the completed registration to the list.
            registrations.push_back(customer);
        }

        std::cout << "\nRegistration loading successful!"
                  << std::endl;

        std::cout << "Customers loaded: "
                  << registrations.size()
                  << std::endl;

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not process registrations: "
                  << error.what() << std::endl;
        return false;
    }
}

bool loadPromotionTicketAssignments(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    std::vector<TicketAssignment> &assignments)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents/"
        "sellers/" +
        sellerId +
        "/promotions/" + promotionId +
        ":runQuery";

    json query;

    query["structuredQuery"]["from"] = {
        {{"collectionId", "ticketAssignments"}}};

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize ticket assignment query."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authorization.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");

    std::string requestBody = query.dump();

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, requestBody.c_str());

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Ticket assignment query failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore assignment query error: "
                      << data.dump(2) << std::endl;
            return false;
        }

        assignments.clear();

        for (const auto &resultItem : data)
        {
            if (!resultItem.contains("document"))
                continue;

            const json &document = resultItem["document"];

            if (!document.contains("fields"))
                continue;

            const json &fields = document["fields"];

            TicketAssignment assignment{};

            auto readString = [&](const std::string &field,
                                  std::string &value)
            {
                if (fields.contains(field) &&
                    fields[field].contains("stringValue"))
                {
                    value = fields[field]["stringValue"].get<std::string>();
                }
            };

            auto readInteger = [&](const std::string &field,
                                   int &value)
            {
                if (fields.contains(field) &&
                    fields[field].contains("integerValue"))
                {
                    value = std::stoi(
                        fields[field]["integerValue"].get<std::string>());
                }
            };

            // Get registration ID from the assignment document name.
            std::string documentName =
                document["name"].get<std::string>();

            size_t lastSlash = documentName.find_last_of('/');

            assignment.registrationId =
                documentName.substr(lastSlash + 1);

            // Read the stored registration ID separately for validation.
            std::string storedRegistrationId;

            readString("registrationId", storedRegistrationId);

            if (!storedRegistrationId.empty() &&
                storedRegistrationId != assignment.registrationId)
            {
                std::cerr << "Registration ID mismatch in ticket assignment."
                          << std::endl;

                return false;
            }

            readString("customerId", assignment.customerId);
            readString("ticketNumber", assignment.ticketNumber);
            readString("branchId", assignment.branchId);

            readInteger("groupNumber", assignment.groupNumber);

            // Load the complete existing ticket.
            TicketAssignment completeAssignment{};
            bool assignmentExists = false;

            if (!loadTicketAssignment(
                    token,
                    sellerId,
                    promotionId,
                    assignment.registrationId,
                    completeAssignment,
                    assignmentExists))
            {
                std::cerr << "Failed to load ticket for registration: "
                          << assignment.registrationId << std::endl;

                return false;
            }

            if (!assignmentExists)
            {
                std::cerr << "Assignment exists but its ticket is missing: "
                          << assignment.registrationId << std::endl;

                return false;
            }

            // Preserve the complete ticket information.
            assignments.push_back(completeAssignment);
        }

        std::cout << "\nTicket assignments loaded successfully!"
                  << std::endl;

        std::cout << "Assignments loaded: "
                  << assignments.size()
                  << std::endl;

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not process ticket assignments: "
                  << error.what() << std::endl;
        return false;
    }
}

bool loadPromotion(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    Promotion &promotion)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents/sellers/" +
        sellerId + "/promotions/" + promotionId;

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize promotion request."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authorization.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Promotion request failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore promotion error: "
                      << data.dump(2) << std::endl;
            return false;
        }

        if (!data.contains("fields"))
        {
            std::cerr << "Promotion document has no fields."
                      << std::endl;
            return false;
        }

        const json &fields = data["fields"];

        // Save the supplied document IDs.
        promotion.sellerId = sellerId;
        promotion.promotionId = promotionId;

        // Read text fields.
        auto readString = [&](const std::string &field, std::string &value)
        {
            if (fields.contains(field) &&
                fields[field].contains("stringValue"))
            {
                value = fields[field]["stringValue"].get<std::string>();
            }
        };

        // Read integer fields.
        auto readInteger = [&](const std::string &field, int &value)
        {
            if (fields.contains(field) &&
                fields[field].contains("integerValue"))
            {
                value = std::stoi(
                    fields[field]["integerValue"].get<std::string>());
            }
        };

        // Read decimal or integer numeric fields.
        auto readDouble = [&](const std::string &field, double &value)
        {
            if (!fields.contains(field))
                return;

            const json &fieldValue = fields[field];

            // Firestore decimal number.
            if (fieldValue.contains("doubleValue"))
            {
                value = fieldValue["doubleValue"].get<double>();
            }
            // Support existing Firestore integer values too.
            else if (fieldValue.contains("integerValue"))
            {
                value = std::stod(
                    fieldValue["integerValue"].get<std::string>());
            }
        };

        // Read boolean fields.
        auto readBoolean = [&](const std::string &field, bool &value)
        {
            if (fields.contains(field) &&
                fields[field].contains("booleanValue"))
            {
                value = fields[field]["booleanValue"].get<bool>();
            }
        };

        readString("promoID", promotion.promoID);
        readString("promotionName", promotion.promotionName);

        readString("promotionStartDate", promotion.promotionStartDate);
        readInteger("promotionDays", promotion.promotionDays);

        readString("startingTime", promotion.startingTime);
        readString("endingTime", promotion.endingTime);

        readInteger("customersPerGroup", promotion.customersPerGroup);
        readDouble("hoursPerGroup", promotion.hoursPerGroup);

        readBoolean("includeBreak", promotion.includeBreak);
        readDouble("breakDuration", promotion.breakDuration);

        readString("breakFrequency", promotion.breakFrequency);
        readInteger("groupsBeforeBreak", promotion.groupsBeforeBreak);

        readDouble(
            "arrivalMinutesBefore",
            promotion.arrivalMinutesBefore);

        readString("registrationMode", promotion.registrationMode);

        readString(
            "manualRegistrationOverride",
            promotion.manualRegistrationOverride);

        readString(
            "registrationStartDate",
            promotion.registrationStartDate);

        readString(
            "registrationOpeningTime",
            promotion.registrationOpeningTime);

        readString(
            "registrationClosingTime",
            promotion.registrationClosingTime);

        readString(
            "registrationEndPolicy",
            promotion.registrationEndPolicy);

        // Read participating branch IDs.
        promotion.branchIds.clear();

        if (fields.contains("branchIds") &&
            fields["branchIds"].contains("arrayValue") &&
            fields["branchIds"]["arrayValue"].contains("values"))
        {
            for (const auto &branch :
                 fields["branchIds"]["arrayValue"]["values"])
            {
                if (branch.contains("stringValue"))
                {
                    promotion.branchIds.push_back(
                        branch["stringValue"].get<std::string>());
                }
            }
        }

        std::cout << "\nPromotion loaded successfully!"
                  << std::endl;

        std::cout << "Promotion: "
                  << promotion.promotionName << std::endl;

        std::cout << "Promo ID: "
                  << promotion.promoID << std::endl;

        std::cout << "Customers per group: "
                  << promotion.customersPerGroup << std::endl;
        std::cout << "Hours per group: "
                  << promotion.hoursPerGroup << std::endl;

        std::cout << "Participating branches: "
                  << promotion.branchIds.size() << std::endl;

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not process promotion: "
                  << error.what() << std::endl;
        return false;
    }
}

bool loadBranch(
    const std::string &token,
    const std::string &sellerId,
    const std::string &branchId,
    Branch &branch)
{
    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents/sellers/" +
        sellerId + "/branches/" + branchId;

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize branch request."
                  << std::endl;
        return false;
    }

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authorization.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Branch request failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr << "Firestore branch error: "
                      << data.dump(2) << std::endl;
            return false;
        }

        if (!data.contains("fields"))
        {
            std::cerr << "Branch document has no fields."
                      << std::endl;
            return false;
        }

        const json &fields = data["fields"];

        // Save the supplied document ID.
        branch.branchId = branchId;

        // Read branch name.
        if (fields.contains("branchName") &&
            fields["branchName"].contains("stringValue"))
        {
            branch.branchName =
                fields["branchName"]["stringValue"].get<std::string>();
        }

        // Read branch address.
        if (fields.contains("branchAddress") &&
            fields["branchAddress"].contains("stringValue"))
        {
            branch.branchAddress =
                fields["branchAddress"]["stringValue"].get<std::string>();
        }

        // Read and validate branch capacity.
        if (
            fields.contains("branchCapacity") &&
            fields["branchCapacity"].contains("integerValue"))
        {
            branch.branchCapacity = std::stoi(
                fields["branchCapacity"]["integerValue"].get<std::string>());
        }
        else
        {
            std::cerr << "Branch capacity is missing or invalid."
                      << std::endl;

            return false;
        }

        if (branch.branchCapacity <= 0)
        {
            std::cerr << "Branch capacity must be greater than zero."
                      << std::endl;

            return false;
        }
        std::cout << "\nBranch loaded successfully!"
                  << std::endl;

        std::cout << "Branch name: "
                  << branch.branchName << std::endl;

        std::cout << "Branch address: "
                  << branch.branchAddress << std::endl;

        std::cout << "Branch capacity: "
                  << branch.branchCapacity << std::endl;

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Could not process branch: "
                  << error.what() << std::endl;
        return false;
    }
}

bool loadRegistration(
    const std::string &token,
    const std::string &registrationId,
    Registration &registration)
{
    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Failed to initialize CURL." << std::endl;
        return false;
    }

    std::string response;

    std::string url =
        "https://firestore.googleapis.com/v1/projects/qless-8905c/databases/(default)/documents/registrations/" + registrationId;

    struct curl_slist *headers = nullptr;

    std::string authHeader = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authHeader.c_str());
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode result = curl_easy_perform(curl);

    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK || httpCode != 200)
    {
        std::cerr << "Failed to load registration. HTTP: "
                  << httpCode << std::endl;
        return false;
    }

    try
    {
        json data = json::parse(response);

        if (!data.contains("fields"))
            return false;

        json fields = data["fields"];

        registration.registrationId = registrationId;

        registration.customerId =
            fields["customerId"]["stringValue"];

        registration.fullName =
            fields["fullName"]["stringValue"];

        registration.email =
            fields["email"]["stringValue"];

        registration.sellerId =
            fields["sellerId"]["stringValue"];

        registration.promotionId =
            fields["promotionId"]["stringValue"];

        registration.promoID =
            fields["promoID"]["stringValue"];

        registration.branchId =
            fields["branchId"]["stringValue"];

        registration.status =
            fields["status"]["stringValue"];

        registration.registeredAt =
            fields["registeredAt"]["timestampValue"];

        registration.registrationMode =
            fields["registrationMode"]["stringValue"];

        registration.manualRegistrationOverride = "";

        if (fields.contains("manualRegistrationOverride") &&
            fields["manualRegistrationOverride"].is_object() &&
            fields["manualRegistrationOverride"].contains("stringValue") &&
            fields["manualRegistrationOverride"]["stringValue"].is_string())
        {
            registration.manualRegistrationOverride =
                fields["manualRegistrationOverride"]["stringValue"].get<std::string>();
        }

        registration.registrationStartDate =
            fields["registrationStartDate"]["stringValue"];

        registration.registrationOpeningTime =
            fields["registrationOpeningTime"]["stringValue"];

        registration.registrationClosingTime =
            fields["registrationClosingTime"]["stringValue"];

        registration.promotionStartDate =
            fields["promotionStartDate"]["stringValue"];

        registration.promotionDays =
            fields["promotionDays"]["integerValue"].get<std::string>().empty()
                ? 0
                : std::stoi(fields["promotionDays"]["integerValue"].get<std::string>());

        registration.registrationEndPolicy =
            fields["registrationEndPolicy"]["stringValue"];

        return true;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Registration parsing error: "
                  << e.what() << std::endl;
        return false;
    }
}

bool checkTicketAssignment(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &registrationId)
{
    CURL *curl = curl_easy_init();

    if (!curl)
        return false;

    std::string url =
        "https://firestore.googleapis.com/v1/projects/qless-8905c/databases/(default)/documents/"
        "sellers/" +
        sellerId +
        "/promotions/" + promotionId +
        "/ticketAssignments/" + registrationId;

    std::string response;

    struct curl_slist *headers = nullptr;

    headers = curl_slist_append(
        headers,
        ("Authorization: Bearer " + token).c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode result = curl_easy_perform(curl);

    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Assignment check failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    if (httpCode == 200)
    {
        std::cout << "Ticket assignment already exists." << std::endl;
        return true;
    }

    if (httpCode == 404)
    {
        std::cout << "No ticket assignment found." << std::endl;
        return false;
    }

    std::cerr << "Firestore assignment check returned HTTP "
              << httpCode << std::endl;

    return false;
}

bool loadTicketAssignment(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &registrationId,
    TicketAssignment &assignment,
    bool &assignmentExists)
{
    assignmentExists = false;

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Failed to initialize CURL." << std::endl;
        return false;
    }

    std::string baseUrl =
        "https://firestore.googleapis.com/v1/projects/qless-8905c/"
        "databases/(default)/documents/sellers/" +
        sellerId + "/promotions/" + promotionId;

    std::string assignmentUrl =
        baseUrl + "/ticketAssignments/" + registrationId;

    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authHeader = "Authorization: Bearer " + token;

    headers = curl_slist_append(headers, authHeader.c_str());

    curl_easy_setopt(curl, CURLOPT_URL, assignmentUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode result = curl_easy_perform(curl);

    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Assignment request failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    if (httpCode == 404)
    {
        assignmentExists = false;
        return true;
    }

    if (httpCode != 200)
    {
        std::cerr << "Assignment request returned HTTP "
                  << httpCode << std::endl;
        return false;
    }

    try
    {
        json assignmentData = json::parse(response);

        if (!assignmentData.contains("fields"))
            return false;

        json fields = assignmentData["fields"];

        std::string assignmentRegistrationId =
            fields["registrationId"]["stringValue"];

        std::string assignmentCustomerId =
            fields["customerId"]["stringValue"];

        std::string assignmentBranchId =
            fields["branchId"]["stringValue"];

        std::string ticketNumber =
            fields["ticketNumber"]["stringValue"];

        if (assignmentRegistrationId != registrationId ||
            assignmentCustomerId.empty() ||
            assignmentBranchId.empty() ||
            ticketNumber.empty())
        {
            std::cerr << "Invalid ticket assignment document."
                      << std::endl;
            return false;
        }

        // Load the complete ticket document.
        std::string ticketUrl =
            baseUrl + "/tickets/" + ticketNumber;

        response.clear();

        curl = curl_easy_init();

        if (!curl)
        {
            std::cerr << "Failed to initialize ticket request."
                      << std::endl;
            return false;
        }

        headers = nullptr;

        headers = curl_slist_append(
            headers, authHeader.c_str());

        curl_easy_setopt(curl, CURLOPT_URL, ticketUrl.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

        result = curl_easy_perform(curl);

        httpCode = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);

        if (result != CURLE_OK || httpCode != 200)
        {
            std::cerr << "Could not load existing ticket. HTTP: "
                      << httpCode << std::endl;
            return false;
        }

        json ticketData = json::parse(response);

        if (!ticketData.contains("fields"))
            return false;

        json ticketFields = ticketData["fields"];

        assignment.registrationId =
            ticketFields["registrationId"]["stringValue"];

        assignment.customerId =
            ticketFields["customerId"]["stringValue"];

        assignment.fullName =
            ticketFields["fullName"]["stringValue"];

        assignment.email =
            ticketFields["email"]["stringValue"];

        assignment.branchId =
            ticketFields["branchId"]["stringValue"];

        assignment.serviceDate =
            ticketFields["serviceDate"]["stringValue"];

        assignment.groupNumber =
            std::stoi(ticketFields["groupNumber"]["integerValue"].get<std::string>());

        assignment.serviceStart =
            ticketFields["serviceStart"]["stringValue"];

        assignment.serviceEnd =
            ticketFields["serviceEnd"]["stringValue"];

        assignment.arrivalTime =
            ticketFields["arrivalTime"]["stringValue"];

        if (assignment.registrationId.empty() ||
            assignment.customerId.empty() ||
            assignment.branchId.empty() ||
            assignment.fullName.empty() ||
            assignment.email.empty() ||
            assignment.groupNumber <= 0)
        {
            std::cerr << "Existing ticket contains invalid customer data."
                      << std::endl;
            return false;
        }

        assignment.ticketNumber = ticketNumber;

        // Verify that the ticket and assignment documents match.
        if (assignment.registrationId != assignmentRegistrationId ||
            assignment.customerId != assignmentCustomerId ||
            assignment.branchId != assignmentBranchId)
        {
            std::cerr << "Ticket and assignment documents do not match."
                      << std::endl;
            return false;
        }

        assignmentExists = true;

        return true;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Ticket assignment parsing error: "
                  << e.what() << std::endl;
        return false;
    }
}

bool beginFirestoreTransaction(
    const std::string &token,
    std::string &transactionId)
{
    CURL *curl = curl_easy_init();

    if (!curl)
        return false;

    std::string url =
        "https://firestore.googleapis.com/v1/projects/qless-8905c/databases/(default)/documents:beginTransaction";

    std::string response;
    std::string requestBody = "{}";

    struct curl_slist *headers = nullptr;

    headers = curl_slist_append(
        headers,
        ("Authorization: Bearer " + token).c_str());

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, requestBody.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode result = curl_easy_perform(curl);

    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Transaction request failed: "
                  << curl_easy_strerror(result) << std::endl;
        return false;
    }

    if (httpCode != 200)
    {
        std::cerr << "Firestore transaction returned HTTP "
                  << httpCode << std::endl;
        std::cerr << response << std::endl;
        return false;
    }

    try
    {
        json resultJson = json::parse(response);

        if (!resultJson.contains("transaction"))
            return false;

        transactionId = resultJson["transaction"].get<std::string>();

        std::cout << "Firestore transaction started successfully."
                  << std::endl;

        return true;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Transaction response error: "
                  << e.what() << std::endl;
        return false;
    }
}

bool readDocumentInTransaction(
    const std::string &token,
    const std::string &documentPath,
    const std::string &transactionId,
    json &documentData,
    bool &documentExists)
{
    documentExists = false;

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "[OTP] Could not initialize CURL for batchGet."
                  << std::endl;
        return false;
    }

    const std::string documentPrefix =
        "projects/qless-8905c/databases/(default)/documents/";

    std::string fullPath = documentPath;

    if (fullPath.rfind(documentPrefix, 0) != 0)
    {
        fullPath = documentPrefix + fullPath;
    }

    std::string url =
        "https://firestore.googleapis.com/v1/projects/qless-8905c/databases/(default)/documents:batchGet";

    json requestBody;
    requestBody["documents"] = json::array({fullPath});
    requestBody["transaction"] = transactionId;

    std::string request = requestBody.dump();
    std::string response;

    struct curl_slist *headers = nullptr;

    headers = curl_slist_append(
        headers,
        ("Authorization: Bearer " + token).c_str());

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, firestoreWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    char errorBuffer[CURL_ERROR_SIZE] = {};

    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errorBuffer);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);

    CURLcode result = curl_easy_perform(curl);

    long httpCode = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "[OTP] Firestore batchGet request failed: "
                  << curl_easy_strerror(result)
                  << std::endl;

        if (errorBuffer[0] != '\0')
        {
            std::cerr << "[OTP] Details: "
                      << errorBuffer
                      << std::endl;
        }

        return false;
    }

    if (httpCode != 200)
    {
        std::cerr << "[OTP] Firestore batchGet HTTP error: "
                  << httpCode
                  << std::endl;

        std::cerr << response << std::endl;

        return false;
    }

    try
    {
        // First try a normal JSON response.
        json firstResponse;

        try
        {
            json parsed = json::parse(response);

            // Also support an array response.
            if (parsed.is_array())
            {
                if (parsed.empty())
                {
                    std::cerr << "[OTP] Empty batchGet response."
                              << std::endl;
                    return false;
                }

                firstResponse = parsed[0];
            }
            else
            {
                firstResponse = parsed;
            }
        }
        catch (const json::parse_error &)
        {
            // Firestore batchGet can return newline-separated
            // JSON response objects instead of one JSON array.
            std::istringstream stream(response);

            if (!(stream >> firstResponse))
            {
                std::cerr << "[OTP] Could not parse batchGet stream."
                          << std::endl;

                std::cerr << response << std::endl;

                return false;
            }
        }

        if (firstResponse.contains("found"))
        {
            documentData = firstResponse["found"];
            documentExists = true;

            std::cout << "[OTP] Document found inside transaction."
                      << std::endl;

            return true;
        }

        if (firstResponse.contains("missing"))
        {
            documentExists = false;

            std::cout << "[OTP] Document does not exist."
                      << std::endl;

            return true;
        }

        std::cerr << "[OTP] Unexpected batchGet response:"
                  << std::endl;

        std::cerr << firstResponse.dump(2) << std::endl;

        return false;
    }
    catch (const std::exception &e)
    {
        std::cerr << "[OTP] Response parsing failed: "
                  << e.what()
                  << std::endl;

        std::cerr << response << std::endl;

        return false;
    }
}

bool commitFirestoreTransaction(
    const std::string &token,
    const std::string &transactionId)
{
    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Failed to initialize CURL."
                  << std::endl;
        return false;
    }

    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents:commit";

    json requestBody;

    requestBody["transaction"] = transactionId;
    requestBody["writes"] = json::array();

    std::string requestData = requestBody.dump();
    std::string response;

    struct curl_slist *headers = NULL;

    headers = curl_slist_append(
        headers,
        ("Authorization: Bearer " + token).c_str());

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        requestData.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        firestoreWriteCallback);

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &response);

    curl_easy_setopt(
        curl,
        CURLOPT_HTTPHEADER,
        headers);

    CURLcode result = curl_easy_perform(curl);

    long httpCode = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Firestore commit request failed: "
                  << curl_easy_strerror(result)
                  << std::endl;
        return false;
    }

    if (httpCode != 200)
    {
        std::cerr << "Firestore transaction commit failed."
                  << std::endl;

        std::cerr << response << std::endl;

        return false;
    }

    std::cout << "Firestore transaction committed successfully."
              << std::endl;

    return true;
}

bool queryDocumentsInTransaction(
    const std::string &token,
    const std::string &transactionId,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &branchId,
    const std::string &customerId,
    json &documents)
{
    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize transactional query."
                  << std::endl;
        return false;
    }

    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents:runQuery";

    json requestBody;

    requestBody["structuredQuery"]["from"] = {
        {{"collectionId", "registrations"}}};

    json filters = json::array();

    // Always filter by seller.
    filters.push_back({{"fieldFilter",
                        {{"field", {{"fieldPath", "sellerId"}}},
                         {"op", "EQUAL"},
                         {"value", {{"stringValue", sellerId}}}}}});

    // Always filter by promotion.
    filters.push_back({{"fieldFilter",
                        {{"field", {{"fieldPath", "promotionId"}}},
                         {"op", "EQUAL"},
                         {"value", {{"stringValue", promotionId}}}}}});

    // Only filter by branch when a branch ID is supplied.
    if (!branchId.empty())
    {
        filters.push_back({{"fieldFilter",
                            {{"field", {{"fieldPath", "branchId"}}},
                             {"op", "EQUAL"},
                             {"value", {{"stringValue", branchId}}}}}});
    }

    // Only filter by customer when a customer ID is supplied.
    if (!customerId.empty())
    {
        filters.push_back({{"fieldFilter",
                            {{"field", {{"fieldPath", "customerId"}}},
                             {"op", "EQUAL"},
                             {"value", {{"stringValue", customerId}}}}}});
    }

    // Only registered customers count.
    filters.push_back({{"fieldFilter",
                        {{"field", {{"fieldPath", "status"}}},
                         {"op", "EQUAL"},
                         {"value", {{"stringValue", "registered"}}}}}});

    requestBody["structuredQuery"]["where"]
               ["compositeFilter"]["op"] = "AND";

    requestBody["structuredQuery"]["where"]
               ["compositeFilter"]["filters"] = filters;

    // Run the query inside the active Firestore transaction.
    requestBody["transaction"] = transactionId;

    std::string request = requestBody.dump();
    std::string response;

    struct curl_slist *headers = nullptr;

    std::string authorization =
        "Authorization: Bearer " + token;

    headers = curl_slist_append(
        headers,
        authorization.c_str());

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        request.c_str());

    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        firestoreWriteCallback);

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &response);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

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
        std::cerr
            << "Transactional registration query failed: "
            << curl_easy_strerror(result)
            << std::endl;

        return false;
    }

    try
    {
        json data = json::parse(response);

        if (httpStatus != 200)
        {
            std::cerr
                << "Firestore transactional query error: "
                << data.dump(2)
                << std::endl;

            return false;
        }

        if (!data.is_array())
        {
            std::cerr
                << "Unexpected transactional query response."
                << std::endl;

            return false;
        }

        documents = json::array();

        for (const auto &item : data)
        {
            if (item.contains("error"))
            {
                std::cerr
                    << "Firestore query returned an error: "
                    << item["error"].dump(2)
                    << std::endl;

                return false;
            }

            if (item.contains("document"))
            {
                documents.push_back(item["document"]);
            }
        }

        std::cout
            << "Transactional registration query successful. "
            << "Matching registrations: "
            << documents.size()
            << std::endl;

        return true;
    }
    catch (const std::exception &error)
    {
        std::cerr
            << "Could not process transactional query: "
            << error.what()
            << std::endl;

        return false;
    }
}

bool commitFirestoreWrites(
    const std::string &token,
    const std::string &transactionId,
    const json &writes,
    long &httpCode,
    std::string &errorStatus)
{
    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Failed to initialize CURL."
                  << std::endl;
        return false;
    }

    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents:commit";

    json requestBody;

    requestBody["transaction"] = transactionId;
    requestBody["writes"] = writes;

    std::string requestData = requestBody.dump();
    std::string response;

    struct curl_slist *headers = NULL;

    headers = curl_slist_append(
        headers,
        ("Authorization: Bearer " + token).c_str());

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        requestData.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        firestoreWriteCallback);

    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    // SSL security and request timeouts
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    curl_easy_setopt(
        curl,
        CURLOPT_HTTPHEADER,
        headers);

    // SSL security and request timeouts
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    CURLcode result = curl_easy_perform(curl);

    httpCode = 0;
    errorStatus.clear();

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Firestore write request failed: "
                  << curl_easy_strerror(result)
                  << std::endl;
        return false;
    }

    if (httpCode != 200)
    {
        std::cerr << "Firestore transaction write failed."
                  << std::endl;

        try
        {
            json errorResponse = json::parse(response);

            if (errorResponse.contains("error") &&
                errorResponse["error"].contains("status"))
            {
                errorStatus =
                    errorResponse["error"]["status"].get<std::string>();
            }
        }
        catch (...)
        {
            errorStatus = "UNKNOWN";
        }

        std::cerr << "Firestore error status: "
                  << errorStatus << std::endl;

        std::cerr << response << std::endl;

        return false;
    }

    std::cout << "Firestore transaction writes committed successfully."
              << std::endl;

    return true;
}

json buildTicketAssignmentWrites(
    const TicketAssignment &assignment,
    const std::string &sellerId,
    const std::string &promotionId)
{
    if (assignment.registrationId.empty() ||
        assignment.customerId.empty() ||
        assignment.fullName.empty() ||
        assignment.email.empty() ||
        assignment.branchId.empty() ||
        assignment.ticketNumber.empty() ||
        assignment.serviceDate.empty() ||
        assignment.groupNumber <= 0 ||
        assignment.serviceStart.empty() ||
        assignment.serviceEnd.empty() ||
        assignment.arrivalTime.empty() ||
        sellerId.empty() ||
        promotionId.empty())
    {
        throw std::invalid_argument(
            "Cannot create ticket documents with incomplete assignment data.");
    }

    json writes = json::array();

    std::string basePath =
        "projects/qless-8905c/databases/(default)/documents/"
        "sellers/" +
        sellerId +
        "/promotions/" + promotionId;

    std::string ticketPath =
        basePath + "/tickets/" + assignment.ticketNumber;

    std::string assignmentPath =
        basePath + "/ticketAssignments/" +
        assignment.registrationId;

    // Ticket document fields.
    json ticketFields = {
        {"sellerId", {{"stringValue", sellerId}}},
        {"promotionId", {{"stringValue", promotionId}}},
        {"customerId", {{"stringValue", assignment.customerId}}},
        {"registrationId", {{"stringValue", assignment.registrationId}}},
        {"ticketNumber", {{"stringValue", assignment.ticketNumber}}},
        {"fullName", {{"stringValue", assignment.fullName}}},
        {"email", {{"stringValue", assignment.email}}},
        {"branchId", {{"stringValue", assignment.branchId}}},
        {"serviceDate", {{"stringValue", assignment.serviceDate}}},
        {"groupNumber", {{"integerValue", std::to_string(assignment.groupNumber)}}},
        {"serviceStart", {{"stringValue", assignment.serviceStart}}},
        {"serviceEnd", {{"stringValue", assignment.serviceEnd}}},
        {"arrivalTime", {{"stringValue", assignment.arrivalTime}}},
        {"status", {{"stringValue", "awaiting"}}}};

    // Create ticket document.
    json ticketWrite;

    ticketWrite["update"]["name"] = ticketPath;
    ticketWrite["update"]["fields"] = ticketFields;
    ticketWrite["currentDocument"]["exists"] = false;

    ticketWrite["updateTransforms"] = json::array({{{"fieldPath", "createdAt"},
                                                    {"setToServerValue", "REQUEST_TIME"}}});

    writes.push_back(ticketWrite);

    // Assignment document fields.
    json assignmentFields = {
        {"registrationId", {{"stringValue", assignment.registrationId}}},
        {"customerId", {{"stringValue", assignment.customerId}}},
        {"ticketNumber", {{"stringValue", assignment.ticketNumber}}},
        {"branchId", {{"stringValue", assignment.branchId}}},
        {"groupNumber", {{"integerValue", std::to_string(assignment.groupNumber)}}}};

    // Create assignment document.
    json assignmentWrite;

    assignmentWrite["update"]["name"] = assignmentPath;
    assignmentWrite["update"]["fields"] = assignmentFields;
    assignmentWrite["currentDocument"]["exists"] = false;

    assignmentWrite["updateTransforms"] = json::array({{{"fieldPath", "createdAt"},
                                                        {"setToServerValue", "REQUEST_TIME"}}});

    writes.push_back(assignmentWrite);

    return writes;
}
bool rollbackFirestoreTransaction(
    const std::string &token,
    const std::string &transactionId)
{
    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Failed to initialize CURL."
                  << std::endl;
        return false;
    }

    std::string url =
        "https://firestore.googleapis.com/v1/projects/"
        "qless-8905c/databases/(default)/documents:rollback";

    json requestBody;
    requestBody["transaction"] = transactionId;

    std::string requestData = requestBody.dump();
    std::string response;

    struct curl_slist *headers = NULL;

    headers = curl_slist_append(
        headers,
        ("Authorization: Bearer " + token).c_str());

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);

    // SSL security and request timeouts.
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        requestData.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        firestoreWriteCallback);

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &response);

    curl_easy_setopt(
        curl,
        CURLOPT_HTTPHEADER,
        headers);

    CURLcode result = curl_easy_perform(curl);

    long httpCode = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {
        std::cerr << "Firestore rollback request failed: "
                  << curl_easy_strerror(result)
                  << std::endl;
        return false;
    }

    if (httpCode != 200)
    {
        std::cerr << "Firestore transaction rollback failed."
                  << std::endl;
        std::cerr << response << std::endl;
        return false;
    }

    std::cout << "Firestore transaction rolled back successfully."
              << std::endl;

    return true;
}

bool saveTicketAssignment(
    const std::string &token,
    TicketAssignment &assignment,
    const std::string &sellerId,
    const std::string &promotionId)
{
    // Check whether this registration already has a ticket.
    TicketAssignment existingAssignment{};
    bool assignmentExists = false;

    if (!loadTicketAssignment(
            token,
            sellerId,
            promotionId,
            assignment.registrationId,
            existingAssignment,
            assignmentExists))
    {
        std::cerr << "Could not check for an existing ticket."
                  << std::endl;
        return false;
    }

    // Reuse the existing ticket instead of creating a duplicate.
    if (assignmentExists)
    {
        if (existingAssignment.registrationId != assignment.registrationId ||
            existingAssignment.customerId != assignment.customerId ||
            existingAssignment.branchId != assignment.branchId ||
            existingAssignment.fullName != assignment.fullName ||
            existingAssignment.email != assignment.email)
        {
            std::cerr << "Existing ticket does not match the registration."
                      << std::endl;
            return false;
        }

        assignment = existingAssignment;
        std::cout << "Existing ticket found. Reusing ticket: "
                  << assignment.ticketNumber << std::endl;

        return true;
    }

    // Try up to 20 times, using a fresh transaction each time.

    for (int attempt = 1; attempt <= 20; attempt++)
    {
        std::cout << "Ticket saving attempt: "
                  << attempt << std::endl;

        std::string transactionId;

        // Start a new transaction.
        if (!beginFirestoreTransaction(token, transactionId))
        {
            std::cerr << "Could not start ticket transaction."
                      << std::endl;
            return false;
        }

        std::string assignmentPath =
            "sellers/" + sellerId +
            "/promotions/" + promotionId +
            "/ticketAssignments/" + assignment.registrationId;

        json documentData;
        bool documentExists = false;

        // Check whether this registration already has a ticket.
        TicketAssignment existingAssignment{};
        bool assignmentExists = false;

        if (!readDocumentInTransaction(
                token, assignmentPath, transactionId,
                documentData, documentExists))
        {
            rollbackFirestoreTransaction(token, transactionId);
            return false;
        }

        if (documentExists)
        {
            rollbackFirestoreTransaction(token, transactionId);

            // Another process may have created the ticket.
            if (!loadTicketAssignment(
                    token,
                    sellerId,
                    promotionId,
                    assignment.registrationId,
                    existingAssignment,
                    assignmentExists))
            {
                std::cerr << "Could not recover the existing ticket."
                          << std::endl;
                return false;
            }

            if (!assignmentExists ||
                existingAssignment.registrationId != assignment.registrationId ||
                existingAssignment.customerId != assignment.customerId ||
                existingAssignment.branchId != assignment.branchId ||
                existingAssignment.fullName != assignment.fullName ||
                existingAssignment.email != assignment.email)
            {
                std::cerr << "Existing ticket does not match the registration."
                          << std::endl;
                return false;
            }

            assignment = existingAssignment;

            std::cout << "Existing ticket recovered: "
                      << assignment.ticketNumber << std::endl;

            return true;
        }

        // Generate a new ticket number.
        assignment.ticketNumber = generateTicketNumber();

        std::string ticketPath =
            "sellers/" + sellerId +
            "/promotions/" + promotionId +
            "/tickets/" + assignment.ticketNumber;

        documentData.clear();
        documentExists = false;

        // Check whether this ticket number is already taken.
        if (!readDocumentInTransaction(
                token, ticketPath, transactionId,
                documentData, documentExists))
        {
            rollbackFirestoreTransaction(token, transactionId);
            return false;
        }

        if (documentExists)
        {
            std::cout << "Ticket number already exists."
                      << std::endl;

            rollbackFirestoreTransaction(token, transactionId);
            continue;
        }

        // Build both Firestore documents.
        json writes = buildTicketAssignmentWrites(
            assignment,
            sellerId,
            promotionId);

        long commitHttpCode = 0;
        std::string commitErrorStatus;

        // Commit both documents together.
        if (commitFirestoreWrites(
                token,
                transactionId,
                writes,
                commitHttpCode,
                commitErrorStatus))
        {
            std::cout << "Ticket and assignment saved successfully!"
                      << std::endl;

            std::cout << "Generated ticket number: "
                      << assignment.ticketNumber << std::endl;

            return true;
        }

        std::cerr << "Ticket transaction commit failed."
                  << std::endl;

        std::cerr << "HTTP status: "
                  << commitHttpCode << std::endl;

        // Retry only when Firestore reports a transaction conflict.
        if (commitErrorStatus == "ABORTED" ||
            commitErrorStatus == "ALREADY_EXISTS")
        {
            std::cout << "Transaction conflict. Starting a fresh attempt..."
                      << std::endl;

            continue;
        }

        // Do not blindly retry other failures.
        return false;
    }

    std::cerr << "Could not save ticket after 20 attempts."
              << std::endl;

    return false;
}

bool acquireSchedulerLock(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &ownerId)
{
    const int maxAttempts = 3;

    for (int attempt = 1; attempt <= maxAttempts; attempt++)
    {
        std::cout << "\nScheduler lock attempt "
                  << attempt << " of "
                  << maxAttempts << std::endl;

        std::string transactionId;

        if (!beginFirestoreTransaction(token, transactionId))
        {
            std::cerr << "Could not start scheduler lock transaction."
                      << std::endl;
            return false;
        }

        std::string lockPath =
            "sellers/" + sellerId +
            "/promotions/" + promotionId +
            "/ticketScheduler/lock";

        json lockData;
        bool lockExists = false;

        if (!readDocumentInTransaction(
                token, lockPath, transactionId,
                lockData, lockExists))
        {
            rollbackFirestoreTransaction(token, transactionId);
            return false;
        }

        if (lockExists)
        {
            std::string expiryTimestamp =
                getLockExpiryFromDocument(lockData);

            std::time_t expiryTime =
                parseFirestoreTimestamp(expiryTimestamp);

            if (expiryTime == 0)
            {
                std::cerr << "Existing scheduler lock has an invalid expiry."
                          << std::endl;

                rollbackFirestoreTransaction(token, transactionId);
                return false;
            }

            if (std::time(nullptr) < expiryTime)
            {
                std::cerr << "Another scheduler currently holds the lock."
                          << std::endl;

                rollbackFirestoreTransaction(token, transactionId);
                return false;
            }

            std::cout << "Existing scheduler lock has expired. "
                      << "Taking over lock." << std::endl;
        }

        std::string fullPath =
            "projects/qless-8905c/databases/(default)/documents/" +
            lockPath;

        json lockFields = {
            {"owner", {{"stringValue", ownerId}}},
            {"lockUntil", {{"timestampValue", getSchedulerLockExpiry()}}},
            {"updatedAt", {{"timestampValue", getCurrentUtcTimestamp()}}}};

        json lockWrite;

        // Create or update the scheduler lock.
        lockWrite["update"] = {
            {"name", fullPath},
            {"fields", lockFields}};

        if (lockExists)
        {
            // Existing lock: only take over if its version
            // is still the one we read.
            if (!lockData.contains("updateTime") ||
                !lockData["updateTime"].is_string())
            {
                std::cerr << "Existing scheduler lock updateTime is missing."
                          << std::endl;

                rollbackFirestoreTransaction(token, transactionId);
                return false;
            }

            lockWrite["currentDocument"]["updateTime"] =
                lockData["updateTime"];
        }
        else
        {
            // New lock: create only if it still does not exist.
            lockWrite["currentDocument"]["exists"] = false;
        }

        json writes = json::array();
        writes.push_back(lockWrite);

        long httpCode = 0;
        std::string errorStatus;

        if (!commitFirestoreWrites(
                token, transactionId, writes,
                httpCode, errorStatus))
        {
            std::cerr << "Could not acquire scheduler lock. HTTP: "
                      << httpCode << ", Status: "
                      << errorStatus << std::endl;

            if (httpCode == 409 &&
                errorStatus == "ABORTED" &&
                attempt < maxAttempts)
            {
                std::cout << "Transaction conflict detected. "
                          << "Retrying with a new transaction..."
                          << std::endl;

                std::this_thread::sleep_for(
                    std::chrono::milliseconds(200 * attempt));

                continue;
            }

            return false;
        }

        std::cout << "Scheduler lock acquired successfully."
                  << std::endl;

        return true;
    }

    std::cerr << "Scheduler lock failed after all retry attempts."
              << std::endl;

    return false;
}

bool releaseSchedulerLock(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &ownerId)
{
    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
    {
        std::cerr << "Could not start lock release transaction."
                  << std::endl;
        return false;
    }

    std::string lockPath =
        "sellers/" + sellerId +
        "/promotions/" + promotionId +
        "/ticketScheduler/lock";

    json lockData;
    bool lockExists = false;

    if (!readDocumentInTransaction(
            token, lockPath, transactionId,
            lockData, lockExists))
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    if (!lockExists)
    {
        std::cerr << "Scheduler lock does not exist."
                  << std::endl;

        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    try
    {
        if (!lockData.contains("fields") ||
            !lockData["fields"].contains("owner") ||
            !lockData["fields"]["owner"].contains("stringValue"))
        {
            std::cerr << "Scheduler lock owner is missing."
                      << std::endl;

            rollbackFirestoreTransaction(token, transactionId);
            return false;
        }

        std::string currentOwner =
            lockData["fields"]["owner"]["stringValue"]
                .get<std::string>();

        if (currentOwner != ownerId)
        {
            std::cerr << "Lock belongs to another scheduler. "
                      << "Release rejected."
                      << std::endl;

            rollbackFirestoreTransaction(token, transactionId);
            return false;
        }
    }
    catch (const std::exception &e)
    {
        std::cerr << "Could not read scheduler lock owner: "
                  << e.what() << std::endl;

        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    std::string fullPath =
        "projects/qless-8905c/databases/(default)/documents/" +
        lockPath;

    json lockWrite;

    lockWrite["delete"] = fullPath;
    lockWrite["currentDocument"]["exists"] = true;

    json writes = json::array();
    writes.push_back(lockWrite);

    long httpCode = 0;
    std::string errorStatus;

    if (!commitFirestoreWrites(
            token, transactionId, writes,
            httpCode, errorStatus))
    {
        std::cerr << "Could not release scheduler lock. HTTP: "
                  << httpCode << ", Status: "
                  << errorStatus << std::endl;
        return false;
    }

    std::cout << "Scheduler lock released successfully."
              << std::endl;

    return true;
}

bool loadPromotionBranches(
    const std::string &token,
    const std::string &sellerId,
    const std::vector<std::string> &branchIds,
    std::vector<Branch> &branches)
{
    branches.clear();

    if (sellerId.empty() || branchIds.empty())
    {
        std::cerr << "Seller ID or branch IDs are missing."
                  << std::endl;
        return false;
    }

    for (const std::string &branchId : branchIds)
    {
        if (branchId.empty())
        {
            std::cerr << "Invalid branch ID."
                      << std::endl;
            branches.clear();
            return false;
        }

        Branch branch{};

        if (!loadBranch(
                token,
                sellerId,
                branchId,
                branch))
        {
            std::cerr << "Could not load branch: "
                      << branchId << std::endl;

            branches.clear();
            return false;
        }

        if (branch.branchCapacity <= 0)
        {
            std::cerr << "Invalid branch capacity for: "
                      << branchId << std::endl;

            branches.clear();
            return false;
        }

        branches.push_back(branch);
    }

    std::cout << "\nAll participating branches loaded."
              << std::endl;

    std::cout << "Total branches: "
              << branches.size() << std::endl;

    return true;
}

bool cancelCustomerTicket(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &registrationId,
    const std::string &customerId)
{
    if (sellerId.empty() ||
        promotionId.empty() ||
        registrationId.empty() ||
        customerId.empty())
    {
        std::cerr << "Missing cancellation information."
                  << std::endl;
        return false;
    }

    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
    {
        std::cerr << "Could not start cancellation transaction."
                  << std::endl;
        return false;
    }

    std::string basePath =
        "sellers/" + sellerId +
        "/promotions/" + promotionId;

    std::string registrationPath =
        "registrations/" + registrationId;

    std::string assignmentPath =
        basePath + "/ticketAssignments/" + registrationId;

    json registrationDocument;
    json assignmentDocument;

    bool registrationExists = false;
    bool assignmentExists = false;

    // Read the registration.
    if (!readDocumentInTransaction(
            token,
            registrationPath,
            transactionId,
            registrationDocument,
            registrationExists))
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    if (!registrationExists)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Registration does not exist."
                  << std::endl;
        return false;
    }

    if (!registrationDocument.contains("fields"))
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    json registrationFields =
        registrationDocument["fields"];

    if (!registrationFields.contains("sellerId") ||
        !registrationFields["sellerId"].contains("stringValue") ||
        registrationFields["sellerId"]["stringValue"] != sellerId ||
        !registrationFields.contains("promotionId") ||
        !registrationFields["promotionId"].contains("stringValue") ||
        registrationFields["promotionId"]["stringValue"] != promotionId)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Registration promotion verification failed."
                  << std::endl;
        return false;
    }

    if (!registrationFields.contains("customerId") ||
        !registrationFields["customerId"].contains("stringValue") ||
        registrationFields["customerId"]["stringValue"] != customerId)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Customer does not own this registration."
                  << std::endl;
        return false;
    }

    if (!registrationFields.contains("status") ||
        !registrationFields["status"].contains("stringValue") ||
        registrationFields["status"]["stringValue"] != "registered")
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Registration is not active."
                  << std::endl;
        return false;
    }

    // Read the active assignment.
    if (!readDocumentInTransaction(
            token,
            assignmentPath,
            transactionId,
            assignmentDocument,
            assignmentExists))
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    if (!assignmentExists)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Active ticket assignment was not found."
                  << std::endl;
        return false;
    }

    if (!assignmentDocument.contains("fields") ||
        !assignmentDocument["fields"].contains("ticketNumber") ||
        !assignmentDocument["fields"]["ticketNumber"].contains("stringValue"))
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    json assignmentFields = assignmentDocument["fields"];

    if (!assignmentFields.contains("registrationId") ||
        !assignmentFields["registrationId"].contains("stringValue") ||
        assignmentFields["registrationId"]["stringValue"] != registrationId ||
        !assignmentFields.contains("customerId") ||
        !assignmentFields["customerId"].contains("stringValue") ||
        assignmentFields["customerId"]["stringValue"] != customerId ||
        !assignmentFields.contains("branchId") ||
        !assignmentFields["branchId"].contains("stringValue"))
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Assignment ownership verification failed."
                  << std::endl;
        return false;
    }

    std::string assignmentBranchId =
        assignmentFields["branchId"]["stringValue"];

    if (!registrationFields.contains("branchId") ||
        !registrationFields["branchId"].contains("stringValue") ||
        registrationFields["branchId"]["stringValue"] != assignmentBranchId)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Assignment branch verification failed."
                  << std::endl;
        return false;
    }

    std::string ticketNumber =
        assignmentDocument["fields"]["ticketNumber"]["stringValue"];

    if (ticketNumber.empty())
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    std::string ticketPath =
        basePath + "/tickets/" + ticketNumber;

    // Read the ticket.
    json ticketDocument;
    bool ticketExists = false;

    if (!readDocumentInTransaction(
            token,
            ticketPath,
            transactionId,
            ticketDocument,
            ticketExists))
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    if (!ticketExists || !ticketDocument.contains("fields"))
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Ticket document does not exist."
                  << std::endl;
        return false;
    }

    json ticketFields = ticketDocument["fields"];

    if (!ticketFields.contains("status") ||
        !ticketFields["status"].contains("stringValue") ||
        ticketFields["status"]["stringValue"] != "awaiting")
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Only awaiting tickets can be cancelled."
                  << std::endl;
        return false;
    }

    // Verify the ticket belongs to the same registration and customer.
    if (!ticketFields.contains("registrationId") ||
        !ticketFields["registrationId"].contains("stringValue") ||
        ticketFields["registrationId"]["stringValue"] != registrationId ||
        !ticketFields.contains("branchId") ||
        !ticketFields["branchId"].contains("stringValue") ||
        ticketFields["branchId"]["stringValue"] != assignmentBranchId ||
        !ticketFields.contains("customerId") ||
        !ticketFields["customerId"].contains("stringValue") ||
        ticketFields["customerId"]["stringValue"] != customerId)
    {
        rollbackFirestoreTransaction(token, transactionId);
        std::cerr << "Ticket ownership verification failed."
                  << std::endl;
        return false;
    }

    // Prepare the three atomic Firestore writes.
    json writes = json::array();

    // 1. Mark registration as cancelled.
    json registrationUpdate;
    registrationUpdate["update"]["name"] =
        "projects/qless-8905c/databases/(default)/documents/" +
        registrationPath;

    registrationUpdate["update"]["fields"] =
        registrationFields;

    registrationUpdate["update"]["fields"]["status"] =
        {{"stringValue", "cancelled"}};

    registrationUpdate["updateMask"]["fieldPaths"] =
        {"status"};

    writes.push_back(registrationUpdate);

    // 2. Mark ticket as cancelled.
    json ticketUpdate;
    ticketUpdate["update"]["name"] =
        "projects/qless-8905c/databases/(default)/documents/" +
        ticketPath;

    ticketUpdate["update"]["fields"] =
        ticketFields;

    ticketUpdate["update"]["fields"]["status"] =
        {{"stringValue", "cancelled"}};

    ticketUpdate["updateMask"]["fieldPaths"] =
        {"status"};

    writes.push_back(ticketUpdate);

    // 3. Delete the active assignment.
    json assignmentDelete;
    assignmentDelete["delete"] =
        "projects/qless-8905c/databases/(default)/documents/" +
        assignmentPath;

    writes.push_back(assignmentDelete);

    long httpCode = 0;
    std::string errorStatus;

    if (!commitFirestoreWrites(
            token,
            transactionId,
            writes,
            httpCode,
            errorStatus))
    {
        rollbackFirestoreTransaction(token, transactionId);

        std::cerr << "Ticket cancellation could not be committed."
                  << std::endl;
        return false;
    }

    std::cout << "Ticket cancelled successfully."
              << std::endl;

    std::cout << "Ticket number: "
              << ticketNumber << std::endl;

    return true;
}

bool createCustomerRegistration(
    const std::string &token,
    const Registration &registration,
    RegistrationCreateResult &result,
    std::vector<Branch> &availableBranches)
{
    result = RegistrationCreateResult{};
    availableBranches.clear();

    if (token.empty() ||
        registration.customerId.empty() ||
        registration.fullName.empty() ||
        registration.email.empty() ||
        registration.sellerId.empty() ||
        registration.promotionId.empty() ||
        registration.branchId.empty())
    {
        result.code = "INVALID_REGISTRATION";
        result.message = "Registration information is incomplete.";
        return false;
    }

    const std::string basePath =
        "projects/qless-8905c/databases/(default)/documents/";

    const std::string promotionPath =
        basePath + "sellers/" + registration.sellerId +
        "/promotions/" + registration.promotionId;

    const std::string selectedBranchPath =
        basePath + "sellers/" + registration.sellerId +
        "/branches/" + registration.branchId;

    // Read a Firestore string field safely.
    auto getStringField = [](const json &document,
                             const std::string &fieldName) -> std::string
    {
        try
        {
            return document.at("fields")
                .at(fieldName)
                .at("stringValue")
                .get<std::string>();
        }
        catch (...)
        {
            return "";
        }
    };

    // Read a Firestore integer field safely.
    auto getIntegerField = [](const json &document,
                              const std::string &fieldName,
                              int &value) -> bool
    {
        try
        {
            const std::string integerString =
                document.at("fields")
                    .at(fieldName)
                    .at("integerValue")
                    .get<std::string>();

            size_t processedCharacters = 0;

            const long long parsedValue =
                std::stoll(integerString, &processedCharacters);

            // Reject invalid or partially parsed values.
            if (processedCharacters != integerString.size())
            {
                return false;
            }

            // Ensure the value fits inside a C++ int.
            if (parsedValue < std::numeric_limits<int>::min() ||
                parsedValue > std::numeric_limits<int>::max())
            {
                return false;
            }

            value = static_cast<int>(parsedValue);

            return true;
        }
        catch (...)
        {
            return false;
        }
    };

    // Read a branch document and extract its details.
    auto readBranchDetails = [&](const std::string &branchId,
                                 const std::string &transactionId,
                                 Branch &branch) -> bool
    {
        const std::string branchPath =
            basePath + "sellers/" + registration.sellerId +
            "/branches/" + branchId;

        json branchDocument;
        bool branchExists = false;

        if (!readDocumentInTransaction(
                token,
                branchPath,
                transactionId,
                branchDocument,
                branchExists))
        {
            return false;
        }

        if (!branchExists)
        {
            return false;
        }

        branch.branchId = branchId;
        branch.branchName = getStringField(branchDocument, "branchName");
        branch.branchAddress =
            getStringField(branchDocument, "branchAddress");

        if (!getIntegerField(
                branchDocument,
                "branchCapacity",
                branch.branchCapacity) ||
            branch.branchCapacity <= 0)
        {
            return false;
        }

        return true;
    };

    // Retry transaction conflicts using a fresh transaction.
    const int maximumAttempts = 3;

    for (int attempt = 1; attempt <= maximumAttempts; attempt++)
    {
        std::string transactionId;

        if (!beginFirestoreTransaction(token, transactionId))
        {
            result.code = "TRANSACTION_FAILED";
            result.message =
                "Could not start the registration transaction.";
            return false;
        }

        auto rollback = [&]()
        {
            rollbackFirestoreTransaction(token, transactionId);
        };

        // 1. Read the promotion inside the transaction.
        json promotionDocument;
        bool promotionExists = false;

        if (!readDocumentInTransaction(
                token,
                promotionPath,
                transactionId,
                promotionDocument,
                promotionExists))
        {
            rollback();
            result.code = "PROMOTION_READ_FAILED";
            result.message = "Could not verify this promotion.";
            return false;
        }

        if (!promotionExists)
        {
            rollback();
            result.code = "PROMOTION_NOT_FOUND";
            result.message = "This promotion could not be found.";
            return false;
        }

        // 2. Confirm that the selected branch participates.
        std::vector<std::string> participatingBranchIds;

        try
        {
            const auto &branchValues =
                promotionDocument.at("fields")
                    .at("branchIds")
                    .at("arrayValue")
                    .at("values");

            for (const auto &value : branchValues)
            {
                if (value.contains("stringValue"))
                {
                    participatingBranchIds.push_back(
                        value["stringValue"].get<std::string>());
                }
            }
        }
        catch (...)
        {
            rollback();
            result.code = "INVALID_PROMOTION_BRANCHES";
            result.message =
                "The promotion has an invalid branch configuration.";
            return false;
        }

        const bool selectedBranchParticipates =
            std::find(
                participatingBranchIds.begin(),
                participatingBranchIds.end(),
                registration.branchId) != participatingBranchIds.end();

        if (!selectedBranchParticipates)
        {
            rollback();
            result.code = "BRANCH_NOT_PARTICIPATING";
            result.message =
                "This branch is not participating in the promotion.";
            return false;
        }

        // 3. Check for an existing active registration by this customer.
        json duplicateRegistrations;

        if (!queryDocumentsInTransaction(
                token,
                transactionId,
                registration.sellerId,
                registration.promotionId,
                "",
                registration.customerId,
                duplicateRegistrations))
        {
            rollback();
            result.code = "DUPLICATE_CHECK_FAILED";
            result.message =
                "Could not verify your existing registrations.";
            return false;
        }

        if (!duplicateRegistrations.empty())
        {
            commitFirestoreTransaction(token, transactionId);

            result.code = "ALREADY_REGISTERED";
            result.message =
                "You are already registered for this promotion.";
            return false;
        }

        // 4. Read the selected branch inside the transaction.
        Branch selectedBranch;

        if (!readBranchDetails(
                registration.branchId,
                transactionId,
                selectedBranch))
        {
            rollback();
            result.code = "INVALID_BRANCH_CAPACITY";
            result.message =
                "The selected branch has an invalid capacity configuration.";
            return false;
        }

        // 5. Count active registrations for this branch.
        json branchRegistrations;

        if (!queryDocumentsInTransaction(
                token,
                transactionId,
                registration.sellerId,
                registration.promotionId,
                registration.branchId,
                "",
                branchRegistrations))
        {
            rollback();
            result.code = "CAPACITY_CHECK_FAILED";
            result.message =
                "Could not check the selected branch capacity.";
            return false;
        }

        const int currentCustomers =
            static_cast<int>(branchRegistrations.size());

        // 6. If full, find other participating branches with space.
        if (currentCustomers >= selectedBranch.branchCapacity)
        {
            for (const std::string &branchId : participatingBranchIds)
            {
                if (branchId == registration.branchId)
                {
                    continue;
                }

                Branch alternativeBranch;

                if (!readBranchDetails(
                        branchId,
                        transactionId,
                        alternativeBranch))
                {
                    continue;
                }

                json alternativeRegistrations;

                if (!queryDocumentsInTransaction(
                        token,
                        transactionId,
                        registration.sellerId,
                        registration.promotionId,
                        branchId,
                        "",
                        alternativeRegistrations))
                {
                    rollback();
                    result.code = "CAPACITY_CHECK_FAILED";
                    result.message =
                        "Could not check alternative branch availability.";
                    return false;
                }

                if (static_cast<int>(alternativeRegistrations.size()) <
                    alternativeBranch.branchCapacity)
                {
                    availableBranches.push_back(alternativeBranch);
                }
            }

            // Close the read-only transaction.
            if (!commitFirestoreTransaction(token, transactionId))
            {
                result.code = "TRANSACTION_FAILED";
                result.message =
                    "Could not complete the branch availability check.";
                return false;
            }

            result.code = "BRANCH_FULL";
            result.message =
                "This branch is full. Please select another available branch.";
            return false;
        }

        // 7. Verify that this customer has verified
        // their email for this exact promotion.
        const std::string verificationDocumentId =
            getPromotionVerificationDocumentId(
                registration.customerId,
                registration.promotionId);

        const std::string verificationDocumentPath =
            basePath + "promotionVerifications/" +
            verificationDocumentId;

        json verificationDocument;
        bool verificationExists = false;

        if (verificationDocumentId.empty() ||
            !readDocumentInTransaction(
                token,
                verificationDocumentPath,
                transactionId,
                verificationDocument,
                verificationExists))
        {
            rollback();
            result.code = "OTP_CHECK_FAILED";
            result.message =
                "Could not verify your email verification.";
            return false;
        }

        if (!verificationExists)
        {
            rollback();
            result.code = "OTP_REQUIRED";
            result.message =
                "Please verify your email before registering.";
            return false;
        }

        // Normalize the registration email to lowercase.
        std::string normalizedRegistrationEmail =
            registration.email;

        std::transform(
            normalizedRegistrationEmail.begin(),
            normalizedRegistrationEmail.end(),
            normalizedRegistrationEmail.begin(),
            [](unsigned char character)
            {
                if (character >= 'A' && character <= 'Z')
                    return static_cast<char>(character - 'A' + 'a');

                return static_cast<char>(character);
            });

        // Validate the verification document.
        bool otpIdentityMatches = false;
        bool otpVerified = false;
        bool otpConsumed = true;
        std::string otpStatus;

        try
        {
            const auto &otpFields =
                verificationDocument.at("fields");

            otpIdentityMatches =
                otpFields.at("customerId")
                        .at("stringValue")
                        .get<std::string>() ==
                    registration.customerId &&

                otpFields.at("email")
                        .at("stringValue")
                        .get<std::string>() ==
                    normalizedRegistrationEmail &&

                otpFields.at("promotionId")
                        .at("stringValue")
                        .get<std::string>() ==
                    registration.promotionId;

            otpVerified =
                otpFields.at("verified")
                    .at("booleanValue")
                    .get<bool>();

            otpConsumed =
                otpFields.at("consumed")
                    .at("booleanValue")
                    .get<bool>();

            otpStatus =
                otpFields.at("status")
                    .at("stringValue")
                    .get<std::string>();
        }
        catch (...)
        {
            rollback();
            result.code = "INVALID_OTP_RECORD";
            result.message =
                "Email verification could not be validated.";
            return false;
        }

        if (!otpIdentityMatches)
        {
            rollback();
            result.code = "OTP_IDENTITY_MISMATCH";
            result.message =
                "Email verification does not match this registration.";
            return false;
        }

        if (otpConsumed)
        {
            rollback();
            result.code = "OTP_ALREADY_USED";
            result.message =
                "This email verification has already been used.";
            return false;
        }

        if (!otpVerified || otpStatus != "verified")
        {
            rollback();
            result.code = "OTP_REQUIRED";
            result.message =
                "Please verify your email before registering.";
            return false;
        }

        const std::string registrationId =
            generateRegistrationId();

        const std::string registrationPath =
            basePath + "registrations/" + registrationId;

        json registrationFields = {
            {"customerId", {{"stringValue", registration.customerId}}},
            {"fullName", {{"stringValue", registration.fullName}}},
            {"email", {{"stringValue", normalizedRegistrationEmail}}},
            {"promoID", {{"stringValue", registration.promoID}}},
            {"promotionId", {{"stringValue", registration.promotionId}}},
            {"sellerId", {{"stringValue", registration.sellerId}}},
            {"branchId", {{"stringValue", registration.branchId}}},
            {"status", {{"stringValue", "registered"}}},
            {"registrationMode", {{"stringValue", registration.registrationMode}}},
            {"manualRegistrationOverride", {{"stringValue", registration.manualRegistrationOverride}}},
            {"registrationStartDate", {{"stringValue", registration.registrationStartDate}}},
            {"registrationOpeningTime", {{"stringValue", registration.registrationOpeningTime}}},
            {"registrationClosingTime", {{"stringValue", registration.registrationClosingTime}}},
            {"promotionStartDate", {{"stringValue", registration.promotionStartDate}}},
            {"promotionDays", {{"integerValue", std::to_string(registration.promotionDays)}}},
            {"registrationEndPolicy", {{"stringValue", registration.registrationEndPolicy}}}};

        json registrationWrite = {
            {"update", {{"name", registrationPath}, {"fields", registrationFields}}},
            {"currentDocument", {{"exists", false}}},
            {"updateTransforms", json::array({{{"fieldPath", "registeredAt"},
                                               {"setToServerValue", "REQUEST_TIME"}}})}};

        // 8. Increment registrationVersion without replacing
        // the existing branch document fields.
        json branchWrite = {
            {"transform", {{"document", selectedBranchPath}, {"fieldTransforms", json::array({{{"fieldPath", "registrationVersion"}, {"increment", {{"integerValue", "1"}}}}})}}}};

        // 9. Consume the promotion-specific email verification.
        json otpConsumedFields = {
            {"consumed", {{"booleanValue", true}}},
            {"status", {{"stringValue", "consumed"}}}};

        json otpWrite = {
            {"update",
             {{"name", verificationDocumentPath},
              {"fields", otpConsumedFields}}},
            {"updateMask",
             {{"fieldPaths", json::array({"consumed",
                                          "status"})}}}};

        // 10. Commit all three writes atomically.
        json writes = json::array({branchWrite,
                                   registrationWrite,
                                   otpWrite});

        // 11. Commit all three write atomically.
        long httpCode = 0;
        std::string errorStatus;

        if (commitFirestoreWrites(
                token,
                transactionId,
                writes,
                httpCode,
                errorStatus))
        {
            result.success = true;
            result.code = "REGISTRATION_CREATED";
            result.message = "Registration created successfully.";
            result.registrationId = registrationId;

            return true;
        }

        // Firestore may reject a transaction when another customer
        // changes the same branch during this transaction.
        if (errorStatus == "ABORTED" &&
            attempt < maximumAttempts)
        {
            availableBranches.clear();
            continue;
        }

        result.code = errorStatus.empty()
                          ? "REGISTRATION_COMMIT_FAILED"
                          : errorStatus;

        result.message =
            "Could not complete your registration. Please try again.";

        return false;
    }

    result.code = "TRANSACTION_CONFLICT";
    result.message =
        "The branch is receiving registrations. Please try again.";

    return false;
}

// ======================================================
// PROMOTION-SPECIFIC EMAIL OTP IMPLEMENTATION
// ======================================================

static const std::string OTP_DOCUMENT_PREFIX =
    "projects/qless-8905c/databases/(default)/documents/promotionVerifications/";

static std::string getOtpDocumentPath(const std::string &documentId)
{
    return OTP_DOCUMENT_PREFIX + documentId;
}

std::string getPromotionVerificationDocumentId(
    const std::string &customerId,
    const std::string &promotionId)
{
    if (customerId.empty() || promotionId.empty())
        return "";

    std::string source = customerId + "|" + promotionId;

    unsigned char hash[SHA256_DIGEST_LENGTH];

    SHA256(
        reinterpret_cast<const unsigned char *>(source.data()),
        source.size(),
        hash);

    std::ostringstream output;
    output << std::hex << std::setfill('0');

    for (unsigned char byte : hash)
        output << std::setw(2) << static_cast<int>(byte);

    return output.str();
}

static std::string getOtpString(
    const json &document,
    const std::string &field)
{
    try
    {
        return document.at("fields").at(field).at("stringValue").get<std::string>();
    }
    catch (...)
    {
        return "";
    }
}

static std::int64_t getOtpInteger(
    const json &document,
    const std::string &field)
{
    try
    {
        std::string value = document.at("fields").at(field).at("integerValue").get<std::string>();

        return std::stoll(value);
    }
    catch (...)
    {
        return 0;
    }
}

static bool getOtpBoolean(
    const json &document,
    const std::string &field)
{
    try
    {
        return document.at("fields").at(field).at("booleanValue").get<bool>();
    }
    catch (...)
    {
        return false;
    }
}

static bool saveOtpDocumentFields(
    const std::string &token,
    const std::string &transactionId,
    const std::string &documentId,
    const json &fields,
    bool documentAlreadyExists)
{
    json write = {
        {"update", {{"name", getOtpDocumentPath(documentId)}, {"fields", fields}}}};

    // First request creates the document.
    // Resends and verification operations update an existing document.
    if (documentAlreadyExists)
    {
        write["currentDocument"] = {
            {"exists", true}};
    }
    else
    {
        write["currentDocument"] = {
            {"exists", false}};
    }

    json writes = json::array({write});

    long httpCode = 0;
    std::string errorStatus;

    bool committed = commitFirestoreWrites(
        token,
        transactionId,
        writes,
        httpCode,
        errorStatus);

    if (!committed)
    {
        std::cerr << "OTP Firestore write failed. HTTP: "
                  << httpCode
                  << " Status: "
                  << errorStatus
                  << std::endl;

        rollbackFirestoreTransaction(token, transactionId);
    }

    return committed;
}

// ------------------------------------------------------
// RESERVE OTP CHALLENGE
// ------------------------------------------------------

bool reservePromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &email,
    const std::string &promotionId,
    const std::string &challengeId,
    const std::string &otpHash,
    std::int64_t currentTime,
    std::int64_t expiryTime,
    PromotionOtpResult &result)
{
    result = PromotionOtpResult{};

    if (token.empty() ||
        customerId.empty() ||
        email.empty() ||
        promotionId.empty() ||
        challengeId.empty() ||
        otpHash.empty() ||
        expiryTime <= currentTime)
    {
        result.code = "INVALID_REQUEST";
        result.message = "Invalid OTP challenge details.";
        return false;
    }

    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
    {
        std::cerr << "[OTP] Failed to begin Firestore transaction."
                  << std::endl;

        result.code = "TRANSACTION_FAILED";
        result.message = "Could not start OTP verification.";

        return false;
    }
    json document;
    bool exists = false;

    if (!readDocumentInTransaction(
            token,
            getOtpDocumentPath(challengeId),
            transactionId,
            document,
            exists))
    {
        std::cerr << "[OTP] Failed to read OTP challenge document."
                  << std::endl;

        rollbackFirestoreTransaction(token, transactionId);

        result.code = "OTP_DOCUMENT_READ_FAILED";
        result.message = "Could not check existing OTP verification.";

        return false;
    }
    if (exists)
    {
        std::string savedCustomer =
            getOtpString(document, "customerId");

        std::string savedEmail =
            getOtpString(document, "email");

        std::string savedPromotion =
            getOtpString(document, "promotionId");

        if (savedCustomer != customerId ||
            savedEmail != email ||
            savedPromotion != promotionId)
        {
            rollbackFirestoreTransaction(token, transactionId);

            result.code = "IDENTITY_MISMATCH";
            result.message = "OTP verification identity mismatch.";
            return true;
        }

        if (getOtpBoolean(document, "consumed"))
        {
            rollbackFirestoreTransaction(token, transactionId);

            result.code = "OTP_CONSUMED";
            result.alreadyConsumed = true;
            result.message = "This promotion verification has already been used.";
            return true;
        }

        if (getOtpBoolean(document, "verified"))
        {
            rollbackFirestoreTransaction(token, transactionId);

            result.success = true;
            result.alreadyVerified = true;
            result.code = "ALREADY_VERIFIED";
            result.message = "Email already verified for this promotion.";
            return true;
        }

        std::int64_t lastSent =
            getOtpInteger(document, "lastSentAt");

        std::int64_t secondsSinceLastSend =
            currentTime - lastSent;

        if (lastSent > 0 && secondsSinceLastSend < 60)
        {
            rollbackFirestoreTransaction(token, transactionId);

            result.code = "RESEND_COOLDOWN";
            result.resendAfterSeconds =
                static_cast<int>(60 - secondsSinceLastSend);

            result.message = "Please wait before requesting another code.";
            return true;
        }
    }

    json fields = {
        {"customerId", {{"stringValue", customerId}}},
        {"email", {{"stringValue", email}}},
        {"promotionId", {{"stringValue", promotionId}}},
        {"otpHash", {{"stringValue", otpHash}}},
        {"status", {{"stringValue", "pendingDelivery"}}},
        {"attempts", {{"integerValue", "0"}}},
        {"verified", {{"booleanValue", false}}},
        {"consumed", {{"booleanValue", false}}},
        {"lastSentAt", {{"integerValue", std::to_string(currentTime)}}},
        {"expiresAt", {{"integerValue", std::to_string(expiryTime)}}}};

    if (!saveOtpDocumentFields(
            token,
            transactionId,
            challengeId,
            fields,
            exists))
    {
        result.code = "FIRESTORE_WRITE_FAILED";
        result.message = "Could not reserve the OTP challenge.";
        return false;
    }

    result.success = true;
    result.code = "OTP_RESERVED";
    result.message = "OTP challenge reserved.";

    return true;
}

// ------------------------------------------------------
// ACTIVATE OTP AFTER SUCCESSFUL EMAIL DELIVERY
// ------------------------------------------------------

bool activatePromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &promotionId,
    const std::string &challengeId)
{
    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
        return false;

    json document;
    bool exists = false;

    if (!readDocumentInTransaction(
            token,
            getOtpDocumentPath(challengeId),
            transactionId,
            document,
            exists) ||
        !exists)
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    std::string savedCustomer =
        getOtpString(document, "customerId");

    std::string savedPromotion =
        getOtpString(document, "promotionId");

    std::string savedStatus =
        getOtpString(document, "status");

    if (savedCustomer != customerId ||
        savedPromotion != promotionId ||
        savedStatus != "pendingDelivery")
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    json fields = document["fields"];
    fields["status"] = {{"stringValue", "active"}};

    return saveOtpDocumentFields(
        token,
        transactionId,
        challengeId,
        fields,
        true);
}

// ------------------------------------------------------
// INVALIDATE OTP IF EMAIL DELIVERY FAILS
// ------------------------------------------------------

bool invalidatePromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &promotionId,
    const std::string &challengeId)
{
    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
        return false;

    json document;
    bool exists = false;

    if (!readDocumentInTransaction(
            token,
            getOtpDocumentPath(challengeId),
            transactionId,
            document,
            exists) ||
        !exists)
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    if (getOtpString(document, "customerId") != customerId ||
        getOtpString(document, "promotionId") != promotionId)
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    json fields = document["fields"];

    fields["status"] = {{"stringValue", "deliveryFailed"}};
    fields["otpHash"] = {{"stringValue", ""}};
    fields["lastSentAt"] = {{"integerValue", "0"}};

    return saveOtpDocumentFields(
        token,
        transactionId,
        challengeId,
        fields, true);
}

// ------------------------------------------------------
// VERIFY CUSTOMER OTP
// ------------------------------------------------------

bool verifyPromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &email,
    const std::string &promotionId,
    const std::string &providedOtpHash,
    std::int64_t currentTime,
    PromotionOtpResult &result)
{
    result = PromotionOtpResult{};

    std::string challengeId =
        getPromotionVerificationDocumentId(customerId, promotionId);

    if (token.empty() ||
        customerId.empty() ||
        email.empty() ||
        promotionId.empty() ||
        providedOtpHash.empty() ||
        challengeId.empty())
    {
        result.code = "INVALID_REQUEST";
        result.message = "Invalid OTP verification request.";
        return false;
    }

    std::string transactionId;

    if (!beginFirestoreTransaction(token, transactionId))
        return false;

    json document;
    bool exists = false;

    if (!readDocumentInTransaction(
            token,
            getOtpDocumentPath(challengeId),
            transactionId,
            document,
            exists))
    {
        rollbackFirestoreTransaction(token, transactionId);
        return false;
    }

    if (!exists)
    {
        rollbackFirestoreTransaction(token, transactionId);

        result.code = "OTP_NOT_FOUND";
        result.message = "Request an OTP before verifying.";
        return true;
    }

    if (getOtpString(document, "customerId") != customerId ||
        getOtpString(document, "email") != email ||
        getOtpString(document, "promotionId") != promotionId)
    {
        rollbackFirestoreTransaction(token, transactionId);

        result.code = "IDENTITY_MISMATCH";
        result.message = "OTP verification identity mismatch.";
        return true;
    }

    if (getOtpBoolean(document, "consumed"))
    {
        rollbackFirestoreTransaction(token, transactionId);

        result.code = "OTP_CONSUMED";
        result.alreadyConsumed = true;
        result.message = "This OTP verification has already been used.";
        return true;
    }

    if (getOtpBoolean(document, "verified"))
    {
        rollbackFirestoreTransaction(token, transactionId);

        result.success = true;
        result.alreadyVerified = true;
        result.code = "ALREADY_VERIFIED";
        result.message = "Email already verified for this promotion.";
        return true;
    }

    std::string status = getOtpString(document, "status");

    if (status != "active")
    {
        rollbackFirestoreTransaction(token, transactionId);

        result.code = "OTP_NOT_ACTIVE";
        result.message = "The OTP is not ready for verification. Please try again.";
        return true;
    }

    std::int64_t expiryTime =
        getOtpInteger(document, "expiresAt");

    if (currentTime >= expiryTime)
    {
        json fields = document["fields"];

        fields["status"] = {{"stringValue", "expired"}};
        fields["otpHash"] = {{"stringValue", ""}};

        if (!saveOtpDocumentFields(
                token,
                transactionId,
                challengeId,
                fields, true))
        {
            return false;
        }

        result.code = "OTP_EXPIRED";
        result.message = "This OTP has expired. Request a new one.";
        return true;
    }

    int attempts = static_cast<int>(
        getOtpInteger(document, "attempts"));

    if (attempts >= 5)
    {
        rollbackFirestoreTransaction(token, transactionId);

        result.code = "OTP_LOCKED";
        result.message = "Too many incorrect attempts. Request a new OTP.";
        result.attemptsRemaining = 0;
        return true;
    }

    std::string expectedHash =
        getOtpString(document, "otpHash");

    if (!comparePromotionOtpHashes(
            expectedHash,
            providedOtpHash))
    {
        attempts++;

        json fields = document["fields"];

        fields["attempts"] = {
            {"integerValue", std::to_string(attempts)}};

        if (attempts >= 5)
        {
            fields["status"] = {{"stringValue", "locked"}};
            fields["otpHash"] = {{"stringValue", ""}};
        }

        if (!saveOtpDocumentFields(
                token,
                transactionId,
                challengeId,
                fields, true))
        {
            return false;
        }

        result.code = "INVALID_OTP";
        result.attemptsRemaining = 5 - attempts;
        result.message = attempts >= 5
                             ? "Too many incorrect attempts. Request a new OTP."
                             : "Incorrect OTP. Please try again.";

        return true;
    }

    json fields = document["fields"];

    fields["verified"] = {{"booleanValue", true}};
    fields["status"] = {{"stringValue", "verified"}};
    fields["otpHash"] = {{"stringValue", ""}};
    fields["verifiedAt"] = {
        {"integerValue", std::to_string(currentTime)}};

    if (!saveOtpDocumentFields(
            token,
            transactionId,
            challengeId,
            fields, true))
    {
        return false;
    }

    result.success = true;
    result.code = "OTP_VERIFIED";
    result.message = "Email successfully verified for this promotion.";
    result.attemptsRemaining = 5 - attempts;

    return true;
}