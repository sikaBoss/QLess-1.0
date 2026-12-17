
#ifndef FIRESTORE_HPP
#define FIRESTORE_HPP

#include <string>
#include <vector>
#include <cstdint>

#include "scheduler.hpp"
#include "json.hpp"

using json = nlohmann::json;
// Receives HTTP responses from Firestore.
size_t firestoreWriteCallback(
    void *contents,
    size_t size,
    size_t count,
    void *userData);

// Tests whether the backend can access Firestore.
bool testFirestoreConnection();

// Creates a test document in Firestore.
bool createFirestoreTestDocument(const std::string &token);

// Reads customer registrations from Firestore.
bool readCustomerRegistrations(const std::string &token);

// Reads a specific promotion from Firestore.
bool readPromotion(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId);

// Reads a specific seller branch from Firestore.
bool readBranch(
    const std::string &token,
    const std::string &sellerId,
    const std::string &branchId);

// Loads registrations for a specific promotion into C++ structures.
bool loadCustomerRegistrations(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    std::vector<Registration> &registrations);

// Loads one registration using its Firestore document ID.
bool loadRegistration(
    const std::string &token,
    const std::string &registrationId,
    Registration &registration);

// Loads a promotion from Firestore into a C++ Promotion structure.
bool loadPromotion(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    Promotion &promotion);

// Loads a branch from Firestore into a C++ Branch structure.
bool loadBranch(
    const std::string &token,
    const std::string &sellerId,
    const std::string &branchId,
    Branch &branch);

// Saves a ticket and its assignment together in Firestore.
bool saveTicketAssignment(
    const std::string &token,
    TicketAssignment &assignment,
    const std::string &sellerId,
    const std::string &promotionId);

// Checks whether a registration already has a ticket assignment.
bool checkTicketAssignment(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &registrationId);

// Loads an existing ticket assignment and its complete ticket details.
bool loadTicketAssignment(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &registrationId,
    TicketAssignment &assignment,
    bool &assignmentExists);

bool loadPromotionTicketAssignments(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    std::vector<TicketAssignment> &assignments);

// Result of attempting to create a customer registration.
struct RegistrationCreateResult
{
    bool success = false;
    std::string code;
    std::string message;
    std::string registrationId;
};

// Creates a customer registration with transactional capacity enforcement.
bool createCustomerRegistration(
    const std::string &token,
    const Registration &registration,
    RegistrationCreateResult &result,
    std::vector<Branch> &availableBranches);

// Starts a new Firestore transaction.
bool beginFirestoreTransaction(
    const std::string &token,
    std::string &transactionId);

// Reads a Firestore document inside an active transaction.
bool readDocumentInTransaction(
    const std::string &token,
    const std::string &documentPath,
    const std::string &transactionId,
    json &documentData,
    bool &documentExists);

// Queries Firestore documents inside an active transaction.
bool queryDocumentsInTransaction(
    const std::string &token,
    const std::string &transactionId,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &branchId,
    const std::string &customerId,
    json &documents);

// Commits an active Firestore transaction.
bool commitFirestoreTransaction(
    const std::string &token,
    const std::string &transactionId);

// Rolls back an active Firestore transaction.
bool rollbackFirestoreTransaction(
    const std::string &token,
    const std::string &transactionId);

// Commits multiple Firestore writes in one transaction.
bool commitFirestoreWrites(
    const std::string &token,
    const std::string &transactionId,
    const json &writes,
    long &httpCode,
    std::string &errorStatus);

// Builds the ticket and assignment documents for Firestore.
json buildTicketAssignmentWrites(
    const TicketAssignment &assignment,
    const std::string &sellerId,
    const std::string &promotionId);

bool cancelCustomerTicket(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &registrationId,
    const std::string &customerId);

bool acquireSchedulerLock(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &ownerId);

bool releaseSchedulerLock(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId,
    const std::string &ownerId);

// Loads participating promotion branches and their capacity.
bool loadPromotionBranches(
    const std::string &token,
    const std::string &sellerId,
    const std::vector<std::string> &branchIds,
    std::vector<Branch> &branches);

std::string getPromotionVerificationDocumentId(
    const std::string &customerId,
    const std::string &promotionId);

// ======================================================
// PROMOTION-SPECIFIC EMAIL OTP
// ======================================================

struct PromotionOtpResult
{
    bool success = false;
    bool alreadyVerified = false;
    bool alreadyConsumed = false;

    std::string code;
    std::string message;

    int attemptsRemaining = 5;
    int resendAfterSeconds = 0;
};

// Reserves an OTP challenge before sending the email.
// The challenge starts in pendingDelivery state.
bool reservePromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &email,
    const std::string &promotionId,
    const std::string &challengeId,
    const std::string &otpHash,
    std::int64_t currentTime,
    std::int64_t expiryTime,
    PromotionOtpResult &result);

// Activates a challenge after Brevo confirms delivery.
bool activatePromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &promotionId,
    const std::string &challengeId);

// Invalidates a challenge if email delivery fails.
bool invalidatePromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &promotionId,
    const std::string &challengeId);

// Checks an OTP and updates attempts or verification status
// atomically inside a Firestore transaction.
bool verifyPromotionOtpChallenge(
    const std::string &token,
    const std::string &customerId,
    const std::string &email,
    const std::string &promotionId,
    const std::string &providedOtpHash,
    std::int64_t currentTime,
    PromotionOtpResult &result);

#endif
