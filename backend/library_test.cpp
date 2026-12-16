
#include <iostream>
#include <curl/curl.h>
#include <openssl/opensslv.h>

int main()
{
    std::cout << "QLess libraries connected successfully!" << std::endl;

    std::cout << "OpenSSL version: "
              << OPENSSL_VERSION_TEXT << std::endl;

    std::cout << "libcurl version: "
              << curl_version() << std::endl;

    return 0;
}
