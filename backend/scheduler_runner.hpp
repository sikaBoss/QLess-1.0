#ifndef SCHEDULER_RUNNER_HPP
#define SCHEDULER_RUNNER_HPP

#include <string>

// Runs automatic ticket scheduling for a promotion.
bool runPromotionScheduler(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId);

bool runPromotionSchedulerWithLock(
    const std::string &token,
    const std::string &sellerId,
    const std::string &promotionId);

#endif