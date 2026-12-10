// ==========================================
// QLESS - MULTI-DAY TICKET SCHEDULER
// ==========================================

// Convert YYYY-MM-DD into a local date.
// This avoids UTC date shifts when creating service dates.

function createLocalDate(dateString) {
  const parts = dateString.split("-").map(Number);

  if (parts.length !== 3) {
    throw new Error("Invalid promotion date.");
  }

  return new Date(parts[0], parts[1] - 1, parts[2], 0, 0, 0, 0);
}

// Convert a Date into YYYY-MM-DD using local time.

function formatLocalDate(date) {
  const year = date.getFullYear();

  const month = String(date.getMonth() + 1).padStart(2, "0");

  const day = String(date.getDate()).padStart(2, "0");

  return `${year}-${month}-${day}`;
}

// Add a number of calendar days to a YYYY-MM-DD date.

function addCalendarDays(dateString, numberOfDays) {
  const date = createLocalDate(dateString);

  date.setDate(date.getDate() + numberOfDays);

  return formatLocalDate(date);
}

// Get the local calendar date on which a customer registered.

function getRegistrationDate(registration) {
  const registeredAt = registration.registeredAt;

  if (!registeredAt) {
    return null;
  }

  if (typeof registeredAt.toDate === "function") {
    return formatLocalDate(registeredAt.toDate());
  }

  if (registeredAt instanceof Date) {
    return formatLocalDate(registeredAt);
  }

  if (typeof registeredAt === "number") {
    return formatLocalDate(new Date(registeredAt));
  }

  return null;
}

// ==========================================
// DETERMINE CUSTOMER SERVICE DATE
// ==========================================

function getCustomerServiceDate(registration, promotion) {
  const registrationDate = getRegistrationDate(registration);

  if (!registrationDate) {
    return null;
  }

  const promotionStartDate = promotion.promotionStartDate;

  const promotionDays = Number(promotion.promotionDays);

  if (
    !promotionStartDate ||
    !Number.isInteger(promotionDays) ||
    promotionDays < 1
  ) {
    throw new Error("Invalid promotion date settings.");
  }

  const lastServiceDate = addCalendarDays(
    promotionStartDate,
    promotionDays - 1,
  );

  // Registrations before the promotion starts
  // are assigned to the first service day.

  if (registrationDate < promotionStartDate) {
    return promotionStartDate;
  }

  // Under this policy, registration stops
  // when the promotion begins.

  if (promotion.registrationEndPolicy === "promotionStart") {
    return null;
  }

  // Under this policy, customers can register
  // on each service day for the NEXT service day.
  // The final service day has no next day.

  if (promotion.registrationEndPolicy === "lastButOneDay") {
    if (registrationDate >= lastServiceDate) {
      return null;
    }

    const nextServiceDate = addCalendarDays(registrationDate, 1);

    return nextServiceDate;
  }

  throw new Error("Invalid registration end policy.");
}

// ==========================================
// GENERATE GROUP SCHEDULE FOR ONE SERVICE DAY
// ==========================================

function generateGroupSchedule(promotion, serviceDate = null) {
  const {
    startingTime,
    endingTime,
    hoursPerGroup,
    includeBreak,
    breakDuration,
    breakFrequency,
    groupsBeforeBreak,
    arrivalMinutesBefore,
  } = promotion;

  // Validate service times.

  if (
    !startingTime ||
    !endingTime ||
    !/^\d{2}:\d{2}$/.test(startingTime) ||
    !/^\d{2}:\d{2}$/.test(endingTime) ||
    endingTime <= startingTime
  ) {
    throw new Error("Invalid promotion service times.");
  }

  if (!Number.isFinite(Number(hoursPerGroup)) || Number(hoursPerGroup) <= 0) {
    throw new Error("Invalid hours per group.");
  }

  if (![10, 20, 30].includes(arrivalMinutesBefore ?? 20)) {
    throw new Error("Invalid customer arrival setting.");
  }

  if (
    includeBreak &&
    (!Number.isFinite(Number(breakDuration)) || Number(breakDuration) < 1)
  ) {
    throw new Error("Invalid break duration.");
  }

  if (
    includeBreak &&
    breakFrequency === "afterGroups" &&
    (!Number.isInteger(Number(groupsBeforeBreak)) ||
      Number(groupsBeforeBreak) < 2)
  ) {
    throw new Error("Invalid groups before break.");
  }

  // Use the supplied service date.
  // If no date is supplied, use today's local date.

  const dateString = serviceDate || formatLocalDate(new Date());

  const serviceDay = createLocalDate(dateString);

  const [startHour, startMinute] = startingTime.split(":").map(Number);

  const [endHour, endMinute] = endingTime.split(":").map(Number);

  const start = new Date(serviceDay);

  start.setHours(startHour, startMinute, 0, 0);

  const end = new Date(serviceDay);

  end.setHours(endHour, endMinute, 0, 0);

  // Convert durations to milliseconds.

  const groupDuration = Number(hoursPerGroup) * 60 * 60 * 1000;

  const breakTime = includeBreak ? Number(breakDuration) * 60 * 1000 : 0;

  const arrivalOffset = (arrivalMinutesBefore ?? 20) * 60 * 1000;

  // Generate groups.

  const groups = [];

  let currentTime = start.getTime();

  let groupNumber = 1;

  while (currentTime < end.getTime()) {
    const serviceStart = currentTime;

    const serviceEnd = serviceStart + groupDuration;

    const arrivalTime = serviceStart - arrivalOffset;

    groups.push({
      groupNumber: groupNumber,

      serviceDate: dateString,

      serviceStart: new Date(serviceStart),

      serviceEnd: new Date(serviceEnd),

      arrivalTime: new Date(arrivalTime),
    });

    // Determine whether a break is needed.

    let shouldTakeBreak = false;

    if (includeBreak) {
      if (breakFrequency === "everyGroup") {
        shouldTakeBreak = true;
      } else if (breakFrequency === "afterGroups") {
        shouldTakeBreak = groupNumber % Number(groupsBeforeBreak) === 0;
      }
    }

    currentTime = serviceEnd;

    if (shouldTakeBreak) {
      currentTime += breakTime;
    }

    groupNumber++;
  }

  return groups;
}

// ==========================================
// ASSIGN CUSTOMERS TO GROUPS
// ==========================================

function assignCustomersToGroups(customers, groups, customersPerGroup) {
  if (
    !Number.isInteger(Number(customersPerGroup)) ||
    Number(customersPerGroup) < 1
  ) {
    throw new Error("Invalid customers per group.");
  }

  const assignments = [];

  const unassignedCustomers = [];

  let customerIndex = 0;

  for (const group of groups) {
    for (let i = 0; i < Number(customersPerGroup); i++) {
      if (customerIndex >= customers.length) {
        break;
      }

      assignments.push({
        customer: customers[customerIndex],

        groupNumber: group.groupNumber,

        serviceDate: group.serviceDate,

        serviceStart: group.serviceStart,

        serviceEnd: group.serviceEnd,

        arrivalTime: group.arrivalTime,
      });

      customerIndex++;
    }
  }

  // Customers who cannot fit into the schedule.

  for (let i = customerIndex; i < customers.length; i++) {
    unassignedCustomers.push(customers[i]);
  }

  return {
    assignments,
    unassignedCustomers,
  };
}

// ==========================================
// SCHEDULE CUSTOMERS BY BRANCH AND SERVICE DATE
// RESPECT INTENDED DATE + AUTOMATIC OVERFLOW
// ==========================================

function scheduleRegistrationsByBranch(registrations, promotion) {
  const branchResults = [];

  if (!Array.isArray(promotion.branchIds) || promotion.branchIds.length === 0) {
    throw new Error("No participating branches found.");
  }

  if (
    !promotion.promotionStartDate ||
    !Number.isInteger(Number(promotion.promotionDays)) ||
    Number(promotion.promotionDays) < 1
  ) {
    throw new Error("Invalid promotion duration.");
  }

  // GENERATE ALL AVAILABLE SERVICE DATES.

  const serviceDates = [];

  for (let day = 0; day < Number(promotion.promotionDays); day++) {
    serviceDates.push(addCalendarDays(promotion.promotionStartDate, day));
  }

  const firstServiceDate = serviceDates[0];
  const lastServiceDate = serviceDates[serviceDates.length - 1];

  // GET REGISTRATION TIMESTAMP FOR FCFS ORDER.

  function getRegistrationTimestamp(customer) {
    const registeredAt = customer.registeredAt;

    if (!registeredAt) {
      return 0;
    }

    if (typeof registeredAt.toMillis === "function") {
      return registeredAt.toMillis();
    }

    if (typeof registeredAt.toDate === "function") {
      return registeredAt.toDate().getTime();
    }

    if (registeredAt instanceof Date) {
      return registeredAt.getTime();
    }

    if (typeof registeredAt === "number") {
      return registeredAt;
    }

    return 0;
  }

  // PROCESS EACH BRANCH INDEPENDENTLY.

  for (const branchId of promotion.branchIds) {
    const branchCustomers = registrations.filter(
      (customer) => customer.branchId === branchId,
    );

    // DETERMINE EACH CUSTOMER'S INTENDED SERVICE DATE.

    const eligibleCustomers = [];

    for (const customer of branchCustomers) {
      const intendedDate = getCustomerServiceDate(customer, promotion);

      if (!intendedDate) {
        continue;
      }

      if (intendedDate < firstServiceDate || intendedDate > lastServiceDate) {
        continue;
      }

      eligibleCustomers.push({
        customer: customer,
        intendedDate: intendedDate,
        registrationTime: getRegistrationTimestamp(customer),
      });
    }

    // SORT BY REGISTRATION TIME (FIRST COME, FIRST SERVED).

    eligibleCustomers.sort((a, b) => a.registrationTime - b.registrationTime);

    // CUSTOMERS WAITING FOR THEIR SERVICE DATE.

    let waitingCustomers = [];

    let customerIndex = 0;

    // PROCESS EACH SERVICE DAY.

    for (const serviceDate of serviceDates) {
      // ADD CUSTOMERS WHOSE INTENDED DATE HAS ARRIVED.

      while (
        customerIndex < eligibleCustomers.length &&
        eligibleCustomers[customerIndex].intendedDate <= serviceDate
      ) {
        waitingCustomers.push(eligibleCustomers[customerIndex].customer);

        customerIndex++;
      }

      // GENERATE GROUPS FOR THIS SERVICE DATE.

      const groups = generateGroupSchedule(promotion, serviceDate);

      const customersPerGroup = Number(promotion.customersPerGroup);

      const dailyCapacity = groups.length * customersPerGroup;

      // ASSIGN CUSTOMERS UP TO THE DAILY CAPACITY.

      const customersForToday = waitingCustomers.slice(0, dailyCapacity);

      const result = assignCustomersToGroups(
        customersForToday,
        groups,
        customersPerGroup,
      );

      // REMOVE ASSIGNED CUSTOMERS.
      // REMAINING CUSTOMERS MOVE TO THE NEXT DAY.

      waitingCustomers = waitingCustomers.slice(result.assignments.length);

      // SAVE THIS DAY'S RESULTS.

      branchResults.push({
        branchId: branchId,

        serviceDate: serviceDate,

        totalRegistrations: result.assignments.length,

        assignments: result.assignments,

        // Only report unassigned customers on the final day.
        unassignedCustomers:
          serviceDate === lastServiceDate ? waitingCustomers : [],
      });
    }
  }

  return branchResults;
}

// ==========================================
// GENERATE FIVE-CHARACTER TICKET NUMBER
// EXACTLY 3 LETTERS AND 2 DIGITS
// ==========================================

function generateTicketNumber() {
  const letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";

  const digits = "0123456789";

  const characters = [];

  // Generate exactly 3 letters.

  for (let i = 0; i < 3; i++) {
    const index = Math.floor(Math.random() * letters.length);

    characters.push(letters[index]);
  }

  // Generate exactly 2 digits.

  for (let i = 0; i < 2; i++) {
    const index = Math.floor(Math.random() * digits.length);

    characters.push(digits[index]);
  }

  // Shuffle the five characters.

  for (let i = characters.length - 1; i > 0; i--) {
    const j = Math.floor(Math.random() * (i + 1));

    [characters[i], characters[j]] = [characters[j], characters[i]];
  }

  return characters.join("");
}

module.exports = {
  getCustomerServiceDate,
  generateGroupSchedule,
  assignCustomersToGroups,
  scheduleRegistrationsByBranch,
  generateTicketNumber,
};