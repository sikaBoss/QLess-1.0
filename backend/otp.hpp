
#ifndef OTP_HPP
#define OTP_HPP

#include <string>

// Generates a cryptographically secure six-digit OTP.
bool generatePromotionOtp(std::string &otp);

// Creates an HMAC-SHA256 hash bound to the customer,
// email, promotion, and OTP.
bool hashPromotionOtp(
    const std::string &customerId,
    const std::string &email,
    const std::string &promotionId,
    const std::string &otp,
    std::string &otpHash);

// Compares two hashes safely.
bool comparePromotionOtpHashes(
    const std::string &expectedHash,
    const std::string &providedHash);

// Sends the OTP using Brevo.
bool sendPromotionOtpEmail(
    const std::string &recipientEmail,
    const std::string &recipientName,
    const std::string &promotionId,
    const std::string &otp,
    std::string &errorMessage);

#endif
