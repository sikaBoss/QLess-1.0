const { initializeApp } = require("firebase-admin/app");

const {
  getFirestore,
  FieldValue,
  Timestamp,
} = require("firebase-admin/firestore");

const { setGlobalOptions } = require("firebase-functions");

const { onDocumentCreated } = require("firebase-functions/v2/firestore");

const {
  scheduleRegistrationsByBranch,
  generateTicketNumber,
} = require("./ticket-scheduler");

const { getAuth } = require("firebase-admin/auth");

// Initialize Firebase Admin.

initializeApp();

const db = getFirestore();
const adminAuth = getAuth();

setGlobalOptions({
  maxInstances: 10,
});


// ==========================================
// VALIDATE CUSTOMER REGISTRATION
// ==========================================

async function validateRegistration(
  registration,
  promotion,
  sellerId,
  promotionId,
) {
  // 1. Check required registration details.

  if (
    !registration.customerId ||
    !registration.email ||
    !registration.fullName ||
    !registration.sellerId ||
    !registration.promotionId ||
    !registration.branchId
  ) {
    throw new Error("Registration is missing required information.");
  }

  // 2. Confirm the registration belongs to this promotion.

  if (
    !promotion.promoID ||
    registration.sellerId !== sellerId ||
    registration.promotionId !== promotionId
  ) {
    throw new Error("Registration identity does not match the promotion.");
  }

  if (
    registration.promoID !== promotion.promoID ||
    registration.status !== "registered" ||
    !registration.branchId ||
    !Array.isArray(promotion.branchIds) ||
    !promotion.branchIds.includes(registration.branchId)
  ) {
    throw new Error("Registration does not match the promotion.");
  }

  // 3. Confirm the selected branch still exists.

  const branchRef = db.doc(
    `sellers/${registration.sellerId}/branches/${registration.branchId}`,
  );

  const branchSnap = await branchRef.get();

  if (!branchSnap.exists) {
    throw new Error("The selected branch no longer exists.");
  }

  // 3. Confirm the customer account exists and is verified.

  const customer = await adminAuth.getUser(registration.customerId);

  if (!customer.emailVerified) {
    throw new Error("Customer email has not been verified.");
  }

  // 4. Confirm the registration email matches the account.

  if (
    !customer.email ||
    customer.email.toLowerCase() !== registration.email.toLowerCase()
  ) {
    throw new Error("Registration email does not match the customer account.");
  }

  // Use saved settings for new registrations.
  // Use promotion settings for older registrations.

  const settings = registration.registrationMode ? registration : promotion;

  // 5. Check the registration timestamp.

  const registeredAt = registration.registeredAt;

  if (!registeredAt || typeof registeredAt.toDate !== "function") {
    throw new Error("Registration timestamp is missing or invalid.");
  }

  // 6. Check the registration mode.

  if (settings.registrationMode === "manual") {
    if (settings.manualRegistrationOverride !== "open") {
      throw new Error(
        "Registration was not open when the customer registered.",
      );
    }

    return true;
  }

  if (settings.registrationMode !== "automatic") {
    throw new Error("Invalid registration mode.");
  }

  if (settings.manualRegistrationOverride !== null) {
    throw new Error("Invalid automatic registration settings.");
  }

  // 7. Validate the automatic registration schedule.

  const registrationDate = registeredAt.toDate();

  const dateParts = new Intl.DateTimeFormat("en-GB", {
    timeZone: "Africa/Accra",
    year: "numeric",
    month: "2-digit",
    day: "2-digit",
  }).formatToParts(registrationDate);

  const dateValues = {};

  dateParts.forEach((part) => {
    dateValues[part.type] = part.value;
  });

  const registeredDate =
    dateValues.year + "-" + dateValues.month + "-" + dateValues.day;

  const timeParts = new Intl.DateTimeFormat("en-GB", {
    timeZone: "Africa/Accra",
    hour: "2-digit",
    minute: "2-digit",
    hourCycle: "h23",
  }).formatToParts(registrationDate);

  const timeValues = {};

  timeParts.forEach((part) => {
    timeValues[part.type] = part.value;
  });

  const registeredMinutes =
    Number(timeValues.hour) * 60 + Number(timeValues.minute);

  const registrationStartDate = settings.registrationStartDate;
  const promotionStartDate = settings.promotionStartDate;
  const promotionDays = Number(settings.promotionDays);

  const openingTime = settings.registrationOpeningTime;
  const closingTime = settings.registrationClosingTime;

  const policy = settings.registrationEndPolicy;

  function getTimeInMinutes(timeString) {
    if (!/^(?:[01]\d|2[0-3]):[0-5]\d$/.test(timeString || "")) {
      return null;
    }

    const parts = timeString.split(":").map(Number);

    return parts[0] * 60 + parts[1];
  }

  function addDaysToDate(dateString, days) {
    const parts = dateString.split("-").map(Number);

    const date = new Date(Date.UTC(parts[0], parts[1] - 1, parts[2] + days));

    return date.toISOString().slice(0, 10);
  }

  const openingMinutes = getTimeInMinutes(openingTime);
  const closingMinutes = getTimeInMinutes(closingTime);

  if (
    !registrationStartDate ||
    !promotionStartDate ||
    !Number.isInteger(promotionDays) ||
    promotionDays < 1 ||
    openingMinutes === null ||
    closingMinutes === null ||
    closingMinutes <= openingMinutes ||
    !["promotionStart", "lastButOneDay"].includes(policy)
  ) {
    throw new Error("Registration schedule is invalid.");
  }

  if (registrationStartDate > promotionStartDate) {
    throw new Error("Invalid registration start date.");
  }

  const lastServiceDate = addDaysToDate(promotionStartDate, promotionDays - 1);

  const finalRegistrationDate =
    policy === "promotionStart"
      ? addDaysToDate(promotionStartDate, -1)
      : addDaysToDate(lastServiceDate, -1);

  if (
    registeredDate < registrationStartDate ||
    registeredDate > finalRegistrationDate
  ) {
    throw new Error("Registration was made outside the allowed dates.");
  }

  if (
    registeredMinutes < openingMinutes ||
    registeredMinutes >= closingMinutes
  ) {
    throw new Error("Registration was made outside the allowed hours.");
  }

  return true;
}


// ==========================================
// SAVE ONE UNIQUE TICKET
// ==========================================

async function saveUniqueTicket(
  sellerId,
  promotionId,
  registrationId,
  ticketData,
) {
  const ticketsRef = db.collection(
    `sellers/${sellerId}/promotions/${promotionId}/tickets`,
  );
  const assignmentRef = db.doc(
    `sellers/${sellerId}/promotions/${promotionId}/ticketAssignments/${registrationId}`,
  );

  for (let attempt = 0; attempt < 20; attempt++) {
    const ticketNumber = generateTicketNumber();

    const ticketRef = ticketsRef.doc(ticketNumber);

    const result = await db.runTransaction(async (transaction) => {
      const assignmentSnap = await transaction.get(assignmentRef);

      if (assignmentSnap.exists) {
        return "alreadyAssigned";
      }

      const ticketSnap = await transaction.get(ticketRef);

      if (ticketSnap.exists) {
        return "tryAgain";
      }

      transaction.set(ticketRef, {
        ...ticketData,
        registrationId,
        ticketNumber,
      });

      transaction.set(assignmentRef, {
        registrationId,
        customerId: ticketData.customerId,
        ticketNumber,
        branchId: ticketData.branchId,
        groupNumber: ticketData.groupNumber,
        createdAt: FieldValue.serverTimestamp(),
      });

      return "saved";
    });

    if (result === "saved") {
      return true;
    }

    if (result === "alreadyAssigned") {
      return false;
    }
  }

  throw new Error(
    "Could not generate a unique ticket number after 20 attempts.",
  );
}

// ==========================================
// AUTOMATIC TICKET GENERATION
// ==========================================

exports.generateTicketAfterRegistration = onDocumentCreated(
  {
    document: "registrations/{registrationId}",
    retry: true,
    timeoutSeconds: 540,
  },
  async (event) => {
    const registrationId = event.params.registrationId;

    const registration = event.data.data();

    const sellerId = registration.sellerId;
    const promotionId = registration.promotionId;

    if (!sellerId || !promotionId) {
      console.error("Registration is missing sellerId or promotionId.");
      return;
    }

    const promotionRef = db.doc(
      `sellers/${sellerId}/promotions/${promotionId}`,
    );
     const lockRef = db.doc(
       `sellers/${sellerId}/promotions/${promotionId}/ticketScheduler/lock`,
     ); 
    // ======================================
    // ACQUIRE PROCESSING LOCK
    // ======================================

    const lockAcquired = await db.runTransaction(async (transaction) => {
      const lockSnap = await transaction.get(lockRef);

      if (lockSnap.exists) {
        const lock = lockSnap.data();

        if (lock.lockUntil && lock.lockUntil.toMillis() > Date.now()) {
          return false;
        }
      }

      transaction.set(lockRef, {
        owner: event.id,
        lockUntil: Timestamp.fromMillis(Date.now() + 11 * 60 * 1000),
        updatedAt: FieldValue.serverTimestamp(),
      });

      return true;
    });

    if (!lockAcquired) {
      throw new Error(
        "Another ticket-generation process is active. Retry required.",
      );
    }

    try {
      // ====================================
      // LOAD PROMOTION
      // ====================================

      const promotionSnap = await promotionRef.get();

      if (!promotionSnap.exists) {
        throw new Error("Promotion not found.");
      }

      const promotion = promotionSnap.data();
        // Validate the registration that triggered this function.
        
      // ====================================
      // LOAD ALL PROMOTION REGISTRATIONS
      // ====================================

      const registrationsSnap = await db
        .collection("registrations")
        .where("sellerId", "==", sellerId)
        .where("promotionId", "==", promotionId)
        .orderBy("registeredAt", "asc")
        .get();

      const registrations = [];

      for (const document of registrationsSnap.docs) {
        const customerRegistration = {
          id: document.id,
          ...document.data(),
        };

        try {
          await validateRegistration(customerRegistration, promotion, sellerId, promotionId);

          registrations.push(customerRegistration);
        } catch (error) {
          console.error(
            "Invalid registration skipped:",
            document.id,
            error.message,
          );
        }
      }

      if (registrations.length === 0) {
        return;
      }

      // ====================================
      // RUN THE EXISTING QLESS SCHEDULER
      // ====================================

      const schedule = scheduleRegistrationsByBranch(registrations, promotion);

      let newTickets = 0;

      let alreadyAssigned = 0;

      // ====================================
      // SAVE GENERATED TICKETS
      // ====================================

      for (const branchResult of schedule) {
        for (const assignment of branchResult.assignments) {
          const customer = assignment.customer;

          const ticketData = {
            sellerId,
            promotionId,

            customerId: customer.customerId,
            registrationId: customer.id,

            fullName: customer.fullName,
            email: customer.email,

            branchId: branchResult.branchId,

            serviceDate: assignment.serviceDate,
            groupNumber: assignment.groupNumber,

            serviceStart: assignment.serviceStart,
            serviceEnd: assignment.serviceEnd,
            arrivalTime: assignment.arrivalTime,

            status: "awaiting",

            createdAt: FieldValue.serverTimestamp(),
          };

          const saved = await saveUniqueTicket(
            sellerId,
            promotionId,
            customer.id,
            ticketData,
          );

          if (saved) {
            newTickets++;
          } else {
            alreadyAssigned++;
          }
        }
      }

      console.log("Automatic ticket generation completed.", {
        registrationId,
        promotionId,
        newTickets,
        alreadyAssigned,
      });
    } finally {
      // ====================================
      // RELEASE PROCESSING LOCK
      // ====================================

      await db.runTransaction(async (transaction) => {
        const lockSnap = await transaction.get(lockRef);

        if (lockSnap.exists && lockSnap.data().owner === event.id) {
          transaction.delete(lockRef);
        }
      });
    }
  },
);
