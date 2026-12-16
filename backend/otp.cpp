
#include "otp.hpp"
#include "json.hpp"

#include <curl/curl.h>

#include <openssl/rand.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <openssl/crypto.h>

#include <cstdlib>
#include <sstream>
#include <iomanip>
#include <vector>
#include <climits>

using json = nlohmann::json;

namespace
{
    size_t emailResponseCallback(
        void *contents,
        size_t size,
        size_t count,
        void *userData)
    {
        const size_t totalSize = size * count;

        std::string *response =
            static_cast<std::string *>(userData);

        response->append(
            static_cast<char *>(contents),
            totalSize);

        return totalSize;
    }

    std::string toHex(
        const unsigned char *data,
        unsigned int length)
    {
        std::ostringstream output;

        output << std::hex
               << std::setfill('0');

        for (unsigned int i = 0; i < length; i++)
        {
            output << std::setw(2)
                   << static_cast<int>(data[i]);
        }

        return output.str();
    }
}

// =====================================================
// GENERATE SIX-DIGIT OTP
// =====================================================

bool generatePromotionOtp(std::string &otp)
{
    otp.clear();

    unsigned char randomBytes[6];

    int generatedDigits = 0;

    while (generatedDigits < 6)
    {
        if (RAND_bytes(randomBytes, sizeof(randomBytes)) != 1)
        {
            return false;
        }

        for (unsigned char value : randomBytes)
        {
            // Reject values above 249 to avoid modulo bias.
            if (value >= 250)
            {
                continue;
            }

            otp.push_back(
                static_cast<char>('0' + (value % 10)));

            generatedDigits++;

            if (generatedDigits == 6)
            {
                break;
            }
        }
    }

    return true;
}

// =====================================================
// CREATE CUSTOMER/PROMOTION-BOUND OTP HASH
// =====================================================

bool hashPromotionOtp(
    const std::string &customerId,
    const std::string &email,
    const std::string &promotionId,
    const std::string &otp,
    std::string &otpHash)
{
    otpHash.clear();

    const char *secret =
        std::getenv("OTP_HASH_SECRET");

    if (secret == nullptr ||
        std::string(secret).empty() ||
        customerId.empty() ||
        email.empty() ||
        promotionId.empty() ||
        otp.length() != 6)
    {
        return false;
    }

    for (char digit : otp)
    {
        if (digit < '0' || digit > '9')
        {
            return false;
        }
    }

    const std::string secretString(secret);

    if (secretString.size() > INT_MAX)
    {
        return false;
    }

    const std::string message =
        customerId + "|" +
        email + "|" +
        promotionId + "|" +
        otp;

    unsigned char hash[EVP_MAX_MD_SIZE];

    unsigned int hashLength = 0;

    unsigned char *result = HMAC(
        EVP_sha256(),
        secretString.data(),
        static_cast<int>(secretString.size()),
        reinterpret_cast<const unsigned char *>(
            message.data()),
        message.size(),
        hash,
        &hashLength);

    if (result == nullptr || hashLength != 32)
    {
        return false;
    }

    otpHash = toHex(hash, hashLength);

    return true;
}

// =====================================================
// CONSTANT-TIME HASH COMPARISON
// =====================================================

bool comparePromotionOtpHashes(
    const std::string &expectedHash,
    const std::string &providedHash)
{
    if (expectedHash.size() != providedHash.size() ||
        expectedHash.empty())
    {
        return false;
    }

    return CRYPTO_memcmp(
               expectedHash.data(),
               providedHash.data(),
               expectedHash.size()) == 0;
}

// =====================================================
// SEND OTP EMAIL THROUGH BREVO
// =====================================================

bool sendPromotionOtpEmail(
    const std::string &recipientEmail,
    const std::string &recipientName,
    const std::string &promotionId,
    const std::string &otp,
    std::string &errorMessage)
{
    errorMessage.clear();

    const char *apiKey =
        std::getenv("BREVO_API_KEY");

    const char *senderEmail =
        std::getenv("BREVO_SENDER_EMAIL");

    const char *senderName =
        std::getenv("BREVO_SENDER_NAME");

    if (apiKey == nullptr ||
        senderEmail == nullptr ||
        senderName == nullptr)
    {
        errorMessage =
            "Email service configuration is incomplete.";

        return false;
    }

    if (std::string(apiKey).empty() ||
        std::string(senderEmail).empty() ||
        std::string(senderName).empty() ||
        recipientEmail.empty() ||
        promotionId.empty() ||
        otp.length() != 6)
    {
        errorMessage =
            "Email information is incomplete.";

        return false;
    }

    CURL *curl = curl_easy_init();

    if (curl == nullptr)
    {
        errorMessage =
            "Could not initialize the email service.";

        return false;
    }

    json requestBody = {
        {"sender",
         {{"name", senderName},
          {"email", senderEmail}}},
        {"to",
         json::array({{{"email", recipientEmail},
                       {"name", recipientName}}})},
        {"subject", "Your QLess verification code"},
        {"textContent",
         "Your QLess verification code is " + otp +
             ". It expires in 10 minutes. Do not share this code with anyone."},
        {"htmlContent",
         "<div style='font-family:Arial,sans-serif;"
         "max-width:480px;margin:auto;padding:24px;'>"
         "<h2>Verify your QLess registration</h2>"
         "<p>Use the verification code below to continue "
         "your registration for promotion <strong>" +
             promotionId +
             "</strong>.</p>"
             "<div style='font-size:32px;font-weight:bold;"
             "letter-spacing:8px;padding:18px;"
             "background:#f1f5f9;text-align:center;'>" +
             otp +
             "</div>"
             "<p>This code expires in <strong>10 minutes</strong>.</p>"
             "<p>Do not share this code with anyone.</p>"
             "<p>QLess Team</p>"
             "</div>"}};

    const std::string requestData =
        requestBody.dump();

    std::string response;

    struct curl_slist *headers = nullptr;

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    const std::string authorization =
        "api-key: " + std::string(apiKey);

    headers = curl_slist_append(
        headers,
        authorization.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_URL,
        "https://api.brevo.com/v3/smtp/email");

    curl_easy_setopt(
        curl,
        CURLOPT_POST,
        1L);

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        requestData.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDSIZE,
        static_cast<long>(requestData.size()));

    curl_easy_setopt(
        curl,
        CURLOPT_HTTPHEADER,
        headers);

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        emailResponseCallback);

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &response);

    curl_easy_setopt(
        curl,
        CURLOPT_SSL_VERIFYPEER,
        1L);

    curl_easy_setopt(
        curl,
        CURLOPT_SSL_VERIFYHOST,
        2L);

    curl_easy_setopt(
        curl,
        CURLOPT_CONNECTTIMEOUT,
        15L);

    curl_easy_setopt(
        curl,
        CURLOPT_TIMEOUT,
        30L);

    CURLcode curlResult =
        curl_easy_perform(curl);

    long httpCode = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpCode);

    curl_slist_free_all(headers);

    curl_easy_cleanup(curl);

    if (curlResult != CURLE_OK)
    {
        errorMessage =
            "Could not connect to the email service.";

        return false;
    }

    if (httpCode < 200 || httpCode >= 300)
    {
        errorMessage =
            "The email service could not send the verification code.";

        return false;
    }

    return true;
}
