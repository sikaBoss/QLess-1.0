
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <ctime>
#include <algorithm>
#include <cctype>

#include "json.hpp"
#include "firebase_auth.hpp"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <curl/curl.h>
#include <iomanip>
#include <sstream>
#include <cstdlib>

using json = nlohmann::json;

std::string serviceAccountEmail;
std::string privateKey;
std::string tokenUrl;
std::string projectId;

// Convert text to Base64 URL format.
std::string base64UrlEncode(const std::string &input)
{

    BIO *bio = BIO_new(BIO_f_base64());
    BIO *memory = BIO_new(BIO_s_mem());

    BIO_set_flags(bio, BIO_FLAGS_BASE64_NO_NL);

    bio = BIO_push(bio, memory);

    BIO_write(bio, input.data(), static_cast<int>(input.size()));
    BIO_flush(bio);

    BUF_MEM *buffer;
    BIO_get_mem_ptr(bio, &buffer);

    std::string result(buffer->data, buffer->length);

    BIO_free_all(bio);

    for (char &c : result)
    {
        if (c == '+')
            c = '-';
        else if (c == '/')
            c = '_';
    }

    while (!result.empty() && result.back() == '=')
    {
        result.pop_back();
    }

    return result;
}

// Load Firebase service account credentials.
bool loadServiceAccount(const std::string &filePath)
{
    std::cout << "Loading service account from: "
              << filePath << std::endl;

    try
    {

        std::ifstream file(filePath);

        if (!file.is_open())
        {
            std::cerr << "Could not open credentials file." << std::endl;
            return false;
        }

        json credentials;
        file >> credentials;

        serviceAccountEmail =
            credentials.at("client_email").get<std::string>();

        privateKey =
            credentials.at("private_key").get<std::string>();

        // Convert escaped newline characters into actual newlines.
        size_t position = 0;

        while ((position = privateKey.find("\\n", position)) != std::string::npos)
        {
            privateKey.replace(position, 2, "\n");
            position++;
        }

        std::cout << "Private key loaded: "
                  << (!privateKey.empty() ? "YES" : "NO")
                  << std::endl;

        std::cout << "Private key starts correctly: "
                  << (privateKey.find("-----BEGIN PRIVATE KEY-----") == 0
                          ? "YES"
                          : "NO")
                  << std::endl;

        std::cout << "Private key length: "
                  << privateKey.size()
                  << std::endl;

        tokenUrl =
            credentials.at("token_uri").get<std::string>();

        projectId =
            credentials.at("project_id").get<std::string>();

        std::cout << "Firebase credentials loaded successfully."
                  << std::endl;

        return true;
    }
    catch (const std::exception &error)
    {

        std::cerr << "Credential error: "
                  << error.what() << std::endl;

        return false;
    }
}

// Create and sign a JWT.
std::string createSignedJWT()
{

    std::time_t now = std::time(nullptr);

    json header = {
        {"alg", "RS256"},
        {"typ", "JWT"}};

    json payload = {
        {"iss", serviceAccountEmail},
        {"scope",
         "https://www.googleapis.com/auth/datastore "
         "https://www.googleapis.com/auth/identitytoolkit"},
        {"aud", tokenUrl},
        {"iat", now},
        {"exp", now + 3600}};

    std::string encodedHeader =
        base64UrlEncode(header.dump());

    std::string encodedPayload =
        base64UrlEncode(payload.dump());

    std::string unsignedJWT =
        encodedHeader + "." + encodedPayload;

    BIO *bio = BIO_new_mem_buf(
        privateKey.data(),
        static_cast<int>(privateKey.size()));

    if (!bio)
    {
        return "";
    }

    EVP_PKEY *key = PEM_read_bio_PrivateKey(
        bio, nullptr, nullptr, nullptr);

    BIO_free(bio);

    if (!key)
    {
        std::cerr << "Could not read private key." << std::endl;
        return "";
    }

    EVP_MD_CTX *context = EVP_MD_CTX_new();

    if (!context)
    {
        EVP_PKEY_free(key);
        return "";
    }

    std::string signature;

    bool success =
        EVP_DigestSignInit(
            context, nullptr, EVP_sha256(), nullptr, key) == 1;

    if (success)
    {

        success =
            EVP_DigestSignUpdate(
                context,
                unsignedJWT.data(),
                unsignedJWT.size()) == 1;
    }

    size_t signatureLength = 0;

    if (success)
    {

        success =
            EVP_DigestSignFinal(
                context, nullptr, &signatureLength) == 1;
    }

    if (success)
    {

        signature.resize(signatureLength);

        success =
            EVP_DigestSignFinal(
                context,
                reinterpret_cast<unsigned char *>(signature.data()),
                &signatureLength) == 1;

        signature.resize(signatureLength);
    }

    EVP_MD_CTX_free(context);
    EVP_PKEY_free(key);

    if (!success)
    {
        std::cerr << "JWT signing failed." << std::endl;
        return "";
    }

    return unsignedJWT + "." + base64UrlEncode(signature);
}

bool testJWTSigning()
{

    std::string jwt = createSignedJWT();

    if (jwt.empty())
    {
        std::cerr << "JWT signing test failed." << std::endl;
        return false;
    }

    std::cout << "JWT signing successful!" << std::endl;

    return true;
}

// Receives Google's HTTP response.
size_t writeCallback(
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

// Encodes form data for an HTTP request.
std::string urlEncode(const std::string &value)
{

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        return "";
    }

    char *encoded = curl_easy_escape(
        curl,
        value.c_str(),
        static_cast<int>(value.length()));

    std::string result = encoded ? encoded : "";

    if (encoded)
    {
        curl_free(encoded);
    }

    curl_easy_cleanup(curl);

    return result;
}

std::string getFirebaseAccessToken()
{
    if (privateKey.empty() || serviceAccountEmail.empty() || tokenUrl.empty())
    {
        const char *credentialsPath =
            std::getenv("GOOGLE_APPLICATION_CREDENTIALS");

        std::string serviceAccountPath =
            (credentialsPath && credentialsPath[0] != '\0')
                ? credentialsPath
                : "C:/Users/user/qless-secrets/service-account.json";

        if (!loadServiceAccount(serviceAccountPath))
        {
            std::cerr << "Could not load Firebase service account."
                      << std::endl;
            return "";
        }
    }

    std::string jwt = createSignedJWT();

    if (jwt.empty())
    {
        std::cerr << "Could not create signed JWT." << std::endl;
        return "";
    }

    CURL *curl = curl_easy_init();

    if (!curl)
    {
        std::cerr << "Could not initialize libcurl." << std::endl;
        return "";
    }

    std::string response;

    std::string postData =
        "grant_type=" +
        urlEncode("urn:ietf:params:oauth:grant-type:jwt-bearer") +
        "&assertion=" + urlEncode(jwt);

    curl_easy_setopt(curl, CURLOPT_URL, tokenUrl.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        postData.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        writeCallback);

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &response);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpStatus);

    curl_easy_cleanup(curl);

    if (result != CURLE_OK)
    {

        std::cerr << "Google connection failed: "
                  << curl_easy_strerror(result)
                  << std::endl;

        return "";
    }

    try
    {

        json responseData = json::parse(response);

        if (httpStatus != 200)
        {

            std::cerr << "Google authentication failed. HTTP "
                      << httpStatus << std::endl;

            if (responseData.contains("error_description"))
            {
                std::cerr << responseData["error_description"]
                          << std::endl;
            }

            return "";
        }

        std::string accessToken =
            responseData.at("access_token").get<std::string>();

        std::cout << "Google OAuth2 authentication successful!"
                  << std::endl;

        return accessToken;
    }
    catch (const std::exception &error)
    {

        std::cerr << "Could not read Google response: "
                  << error.what() << std::endl;

        return "";
    }
}

bool verifyCustomerEmail(
    const std::string &accessToken,
    const std::string &customerId,
    const std::string &customerEmail)
{
    if (accessToken.empty() ||
        customerId.empty() ||
        customerEmail.empty() ||
        projectId.empty())
    {
        return false;
    }

    std::string url =
        "https://identitytoolkit.googleapis.com/v1/projects/" +
        projectId + "/accounts:lookup";

    json requestBody;
    requestBody["localId"] = json::array({customerId});

    std::string response;

    CURL *curl = curl_easy_init();

    if (!curl)
        return false;

    struct curl_slist *headers = nullptr;

    headers = curl_slist_append(
        headers,
        ("Authorization: Bearer " + accessToken).c_str());

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    std::string body = requestBody.dump();

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK || httpStatus != 200)
        return false;

    try
    {
        json data = json::parse(response);

        if (!data.contains("users") ||
            !data["users"].is_array() ||
            data["users"].empty())
        {
            return false;
        }

        const json &user = data["users"][0];

        if (!user.contains("localId") ||
            user["localId"].get<std::string>() != customerId)
        {
            return false;
        }

        if (!user.contains("emailVerified") ||
            !user["emailVerified"].get<bool>())
        {
            return false;
        }

        if (!user.contains("email"))
            return false;

        std::string accountEmail =
            user["email"].get<std::string>();

        std::string suppliedEmail = customerEmail;

        std::transform(
            accountEmail.begin(),
            accountEmail.end(),
            accountEmail.begin(),
            [](unsigned char c)
            { return std::tolower(c); });

        std::transform(
            suppliedEmail.begin(),
            suppliedEmail.end(),
            suppliedEmail.begin(),
            [](unsigned char c)
            { return std::tolower(c); });

        return accountEmail == suppliedEmail;
    }
    catch (...)
    {
        return false;
    }
}

bool verifyFirebaseIdToken(
    const std::string &idToken,
    const std::string &expectedCustomerId,
    const std::string &webApiKey)
{
    if (idToken.empty() ||
        expectedCustomerId.empty() ||
        webApiKey.empty())
    {
        return false;
    }

    std::string url =
        "https://identitytoolkit.googleapis.com/v1/accounts:lookup?key=" +
        webApiKey;

    json requestBody;
    requestBody["idToken"] = idToken;

    std::string response;

    CURL *curl = curl_easy_init();

    if (!curl)
        return false;

    struct curl_slist *headers = nullptr;

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    std::string body = requestBody.dump();

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK || httpStatus != 200)
        return false;

    try
    {
        json data = json::parse(response);

        if (!data.contains("users") ||
            !data["users"].is_array() ||
            data["users"].empty())
        {
            return false;
        }

        const json &user = data["users"][0];

        if (!user.contains("localId"))
            return false;

        std::string authenticatedCustomerId =
            user["localId"].get<std::string>();

        return authenticatedCustomerId == expectedCustomerId;
    }
    catch (...)
    {
        return false;
    }
}

bool getFirebaseAuthenticatedUser(
    const std::string &idToken,
    const std::string &webApiKey,
    FirebaseUser &user)
{
    if (idToken.empty() || webApiKey.empty())
    {
        return false;
    }

    std::string url =
        "https://identitytoolkit.googleapis.com/v1/accounts:lookup?key=" +
        webApiKey;

    json requestBody;
    requestBody["idToken"] = idToken;

    std::string response;

    CURL *curl = curl_easy_init();

    if (!curl)
        return false;

    struct curl_slist *headers = nullptr;

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json");

    std::string body = requestBody.dump();

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode result = curl_easy_perform(curl);

    long httpStatus = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &httpStatus);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (result != CURLE_OK || httpStatus != 200)
        return false;

    try
    {
        json data = json::parse(response);

        if (!data.contains("users") ||
            !data["users"].is_array() ||
            data["users"].empty())
        {
            return false;
        }

        const json &authenticatedUser = data["users"][0];

        if (!authenticatedUser.contains("localId") ||
            !authenticatedUser.contains("email") ||
            !authenticatedUser.contains("emailVerified"))
        {
            return false;
        }

        user.customerId =
            authenticatedUser["localId"].get<std::string>();

        user.email =
            authenticatedUser["email"].get<std::string>();

        user.emailVerified =
            authenticatedUser["emailVerified"].get<bool>();

        return true;
    }
    catch (...)
    {
        return false;
    }
}