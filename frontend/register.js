const BACKEND_URL = "https://qless-backend-jeex.onrender.com";

import { auth, db } from "./firebase.js";

import {
  createUserWithEmailAndPassword,
  signInWithEmailAndPassword,
  sendEmailVerification,
  onAuthStateChanged,
  reload,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  addDoc,
  collection,
  collectionGroup,
  getDocs,
  getDoc,
  doc,
  query,
  where,
  serverTimestamp,
  onSnapshot,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

// ==========================================
// HTML ELEMENTS
// ==========================================

const registerForm = document.getElementById("registerForm");

const emailInput = document.getElementById("email");
const nameInput = document.getElementById("name");
const promoInput = document.getElementById("promoID");

const passwordInput = document.getElementById("password");
const confirmPasswordInput = document.getElementById("confirmPassword");

const message = document.getElementById("message");
const submitBtn = document.getElementById("submitBtn");

const branchGroup = document.getElementById("branchGroup");
const branchSelect = document.getElementById("branchSelect");

const countdownContainer = document.getElementById("countdownContainer");

const countdownLabel = document.getElementById("countdownLabel");

const countdownTimer = document.getElementById("countdownTimer");

const countdownStatus = document.getElementById("countdownStatus");

// ==========================================
// PASSWORD VISIBILITY TOGGLE
// ==========================================

document.querySelectorAll(".toggle-password").forEach(function (button) {
  button.addEventListener("click", function () {
    const passwordInput = document.getElementById(this.dataset.password);

    if (!passwordInput) {
      return;
    }

    const isHidden = passwordInput.type === "password";

    passwordInput.type = isHidden ? "text" : "password";

    this.setAttribute(
      "aria-label",
      isHidden ? "Hide password" : "Show password",
    );

    this.setAttribute("aria-pressed", String(isHidden));
  });
});

// ==========================================
// INITIAL DISPLAY
// ==========================================

countdownContainer.hidden = false;

countdownLabel.textContent = "Registration status";

countdownTimer.textContent = "--:--:--";

countdownStatus.textContent =
  "Enter your Promotion ID to check registration availability.";

countdownStatus.style.color = "#64748b";

// ==========================================
// VARIABLES
// ==========================================

let registrationSaved = false;
let registrationSaveInProgress = false;

let selectedPromotion = null;

let promotionBranches = [];

let countdownInterval = null;

let registrationClosed = true;

let promotionListener = null;

let branchLoadedFor = null;
let branchLoadPromise = null;

let formLocked = false;

const PENDING_REGISTRATION_KEY = "qlessPendingRegistration";

// ==========================================
// DISPLAY MESSAGES
// ==========================================

function showMessage(text, success = false) {
  message.hidden = false;

  message.textContent = text;

  message.style.color = success ? "green" : "red";
}

// ==========================================
// DATE AND TIME HELPERS
// ==========================================

// Use the customer's local calendar date.
// Ghana uses UTC+0, so this also matches Ghana local time.

function getTodayDateString() {
  const now = new Date();

  const year = now.getFullYear();

  const month = String(now.getMonth() + 1).padStart(2, "0");

  const day = String(now.getDate()).padStart(2, "0");

  return `${year}-${month}-${day}`;
}

function addDaysToDate(dateString, numberOfDays) {
  const parts = dateString.split("-").map(Number);

  const date = new Date(parts[0], parts[1] - 1, parts[2]);

  date.setDate(date.getDate() + numberOfDays);

  const year = date.getFullYear();

  const month = String(date.getMonth() + 1).padStart(2, "0");

  const day = String(date.getDate()).padStart(2, "0");

  return `${year}-${month}-${day}`;
}

function getTimeInMinutes(timeString) {
  if (!/^(?:[01]\d|2[0-3]):[0-5]\d$/.test(timeString || "")) {
    return null;
  }

  const parts = timeString.split(":").map(Number);

  return parts[0] * 60 + parts[1];
}

function getCurrentTimeInMinutes() {
  const now = new Date();

  return now.getHours() * 60 + now.getMinutes();
}

function createLocalDateTime(dateString, timeString) {
  const dateParts = dateString.split("-").map(Number);

  const timeParts = timeString.split(":").map(Number);

  return new Date(
    dateParts[0],
    dateParts[1] - 1,
    dateParts[2],
    timeParts[0],
    timeParts[1],
    0,
    0,
  );
}

// ==========================================
// CHECK AUTOMATIC REGISTRATION SCHEDULE
// ==========================================

function checkAutomaticRegistration(promotion) {
  const today = getTodayDateString();
  const currentMinutes = getCurrentTimeInMinutes();

  const registrationStartDate = promotion.registrationStartDate;
  const promotionStartDate = promotion.promotionStartDate;
  const promotionDays = Number(promotion.promotionDays);

  const openingTime = promotion.registrationOpeningTime;
  const closingTime = promotion.registrationClosingTime;

  const openingMinutes = getTimeInMinutes(openingTime);
  const closingMinutes = getTimeInMinutes(closingTime);

  const policy = promotion.registrationEndPolicy;

  // Validate schedule information.
  if (
    !registrationStartDate ||
    !promotionStartDate ||
    !Number.isInteger(promotionDays) ||
    promotionDays < 1 ||
    openingMinutes === null ||
    closingMinutes === null ||
    openingMinutes === closingMinutes ||
    !["promotionStart", "lastButOneDay"].includes(policy)
  ) {
    return {
      open: false,
      permanent: true,
      reason: "This promotion has an invalid registration schedule.",
    };
  }

  if (registrationStartDate > promotionStartDate) {
    return {
      open: false,
      permanent: true,
      reason: "This promotion has an invalid registration start date.",
    };
  }

  const lastServiceDate = addDaysToDate(promotionStartDate, promotionDays - 1);

  let finalRegistrationDate;

  if (policy === "promotionStart") {
    finalRegistrationDate = addDaysToDate(promotionStartDate, -1);
  } else {
    finalRegistrationDate = addDaysToDate(lastServiceDate, -1);
  }

  const overnight = openingMinutes > closingMinutes;

  // Determine whether the current time is inside the window.
  const withinHours = overnight
    ? currentMinutes >= openingMinutes || currentMinutes < closingMinutes
    : currentMinutes >= openingMinutes && currentMinutes < closingMinutes;

  // After midnight, an overnight session belongs to yesterday.
  const effectiveRegistrationDate =
    overnight && currentMinutes < closingMinutes
      ? addDaysToDate(today, -1)
      : today;

  // Check whether the current registration session is valid.
  if (
    withinHours &&
    effectiveRegistrationDate >= registrationStartDate &&
    effectiveRegistrationDate <= finalRegistrationDate
  ) {
    const closingDate =
      overnight && currentMinutes >= openingMinutes
        ? addDaysToDate(today, 1)
        : today;

    return {
      open: true,
      permanent: false,
      reason: "Registration is currently open.",
      nextChange: createLocalDateTime(closingDate, closingTime),
    };
  }

  // Registration has not started yet.
  if (today < registrationStartDate) {
    return {
      open: false,
      permanent: false,
      reason: "Registration has not opened yet.",
      nextChange: createLocalDateTime(registrationStartDate, openingTime),
    };
  }

  // Determine the next registration opening date.
  let nextOpeningDate;

  if (currentMinutes < openingMinutes) {
    nextOpeningDate = today;
  } else {
    nextOpeningDate = addDaysToDate(today, 1);
  }

  // Registration period has ended.
  if (
    today > finalRegistrationDate ||
    nextOpeningDate > finalRegistrationDate
  ) {
    return {
      open: false,
      permanent: true,
      reason: "Registration for this promotion has ended.",
    };
  }

  return {
    open: false,
    permanent: false,
    reason: "Registration has not opened for today.",
    nextChange: createLocalDateTime(nextOpeningDate, openingTime),
  };
}

// ==========================================
// CHECK REGISTRATION AVAILABILITY
// ==========================================

function checkRegistrationAvailability(promotion) {
  // MANUAL MODE

  if (promotion.registrationMode === "manual") {
    if (promotion.manualRegistrationOverride === "open") {
      return {
        open: true,
        manual: true,
        permanent: false,
        reason: "Registration is open.",
      };
    }

    return {
      open: false,
      manual: true,
      permanent: false,
      reason: "The seller has closed registration.",
    };
  }

  // AUTOMATIC MODE

  return checkAutomaticRegistration(promotion);
}

// ==========================================
// COUNTDOWN DISPLAY
// ==========================================

function updateCountdown(nextChange) {
  if (!nextChange) {
    countdownTimer.textContent = "--:--:--";

    return;
  }

  const remaining = nextChange.getTime() - Date.now();

  if (remaining <= 0) {
    countdownTimer.textContent = "00:00:00";

    return;
  }

  const days = Math.floor(remaining / (1000 * 60 * 60 * 24));

  const hours = Math.floor((remaining / (1000 * 60 * 60)) % 24);

  const minutes = Math.floor((remaining / (1000 * 60)) % 60);

  const seconds = Math.floor((remaining / 1000) % 60);

  const time =
    String(hours).padStart(2, "0") +
    ":" +
    String(minutes).padStart(2, "0") +
    ":" +
    String(seconds).padStart(2, "0");

  countdownTimer.textContent = days > 0 ? days + "d " + time : time;
}

// ==========================================
// UPDATE CUSTOMER REGISTRATION STATUS
// ==========================================

function updateRegistrationStatus() {
  if (!selectedPromotion) {
    return;
  }

  const result = checkRegistrationAvailability(selectedPromotion);

  registrationClosed = !result.open;

  countdownContainer.hidden = false;

  if (result.manual) {
    countdownLabel.textContent = "Registration status";

    countdownTimer.textContent = result.open ? "OPEN" : "CLOSED";

    countdownStatus.textContent = result.open
      ? "Registration is open. You can register now."
      : "Registration is currently closed by the seller.";

    countdownStatus.style.color = result.open ? "green" : "red";
  } else {
    if (result.open) {
      countdownLabel.textContent = "Registration closes in:";

      countdownStatus.textContent =
        "Registration is open. Complete your registration before closing time.";

      countdownStatus.style.color = "green";
    } else if (result.permanent) {
      countdownLabel.textContent = "Registration status";

      countdownTimer.textContent = "CLOSED";

      countdownStatus.textContent = result.reason;

      countdownStatus.style.color = "red";
    } else {
      countdownLabel.textContent = "Registration opens in:";

      countdownStatus.textContent = result.reason;

      countdownStatus.style.color = "#64748b";
    }

    if (!result.permanent) {
      updateCountdown(result.nextChange);
    }
  }

  // Update registration button.

  if (!formLocked && !registrationSaved) {
    submitBtn.disabled = !result.open;

    submitBtn.textContent = result.open ? "Register" : "Registration Closed";
  }

  // Hide branch selection when registration is closed.

  if (!result.open) {
    branchGroup.hidden = true;

    branchSelect.required = false;
  } else if (branchLoadedFor === selectedPromotion.promotionId) {
    branchGroup.hidden = false;
  }
}

// ==========================================
// START LIVE REGISTRATION STATUS UPDATES
// ==========================================

function startRegistrationStatusUpdates() {
  if (countdownInterval) {
    clearInterval(countdownInterval);
  }

  updateRegistrationStatus();

  countdownInterval = setInterval(function () {
    updateRegistrationStatus();
  }, 1000);
}

// ==========================================
// LOAD PROMOTION BRANCHES
// ==========================================

function loadPromotionBranches() {
  if (branchLoadPromise) {
    return branchLoadPromise;
  }

  branchLoadPromise = loadPromotionBranchesOnce().finally(function () {
    branchLoadPromise = null;
  });

  return branchLoadPromise;
}

async function loadPromotionBranchesOnce() {
  try {
    // Clear old options and branch data.
    branchSelect.innerHTML = '<option value="">Select a branch</option>';

    branchSelect.required = false;

    promotionBranches = [];

    branchLoadedFor = null;

    if (
      !selectedPromotion ||
      !selectedPromotion.branchIds ||
      selectedPromotion.branchIds.length === 0
    ) {
      branchGroup.hidden = true;

      showMessage("No branches are available for this promotion.");

      return false;
    }

    // Remove duplicate branch IDs from the promotion data.
    const uniqueBranchIds = [...new Set(selectedPromotion.branchIds)];

    const branchesRef = collection(
      db,
      "sellers",
      selectedPromotion.sellerId,
      "branches",
    );

    const branchesSnap = await getDocs(branchesRef);

    const addedBranchIds = new Set();

    branchesSnap.forEach(function (branchDoc) {
      if (
        uniqueBranchIds.includes(branchDoc.id) &&
        !addedBranchIds.has(branchDoc.id)
      ) {
        addedBranchIds.add(branchDoc.id);

        const branch = branchDoc.data();

        promotionBranches.push({
          id: branchDoc.id,
          branchName: branch.branchName,
          branchAddress: branch.branchAddress,
        });

        const option = document.createElement("option");

        option.value = branchDoc.id;

        option.textContent = branch.branchName + " - " + branch.branchAddress;

        branchSelect.appendChild(option);
      }
    });

    if (promotionBranches.length === 0) {
      branchGroup.hidden = true;

      showMessage("No participating branches were found.");

      return false;
    }

    branchLoadedFor = selectedPromotion.promotionId;

    branchGroup.hidden = false;

    branchSelect.required = true;

    return true;
  } catch (error) {
    console.error("Branch loading error:", error);

    branchGroup.hidden = true;

    showMessage("Could not load participating branches: " + error.message);

    return false;
  }
}

// ==========================================
// HANDLE LIVE PROMOTION CHANGES
// ==========================================

function listenForPromotionChanges(promotionReference) {
  if (promotionListener) {
    promotionListener();

    promotionListener = null;
  }

  promotionListener = onSnapshot(
    promotionReference,
    async function (snapshot) {
      if (!snapshot.exists()) {
        selectedPromotion = null;

        registrationClosed = true;

        branchGroup.hidden = true;

        showMessage("This promotion is no longer available.");

        return;
      }

      const promotion = snapshot.data();

      selectedPromotion = {
        ...selectedPromotion,

        ...promotion,

        promotionId: snapshot.id,

        ref: snapshot.ref,
      };

      updateRegistrationStatus();

      const availability = checkRegistrationAvailability(selectedPromotion);

      if (availability.open) {
        if (branchLoadedFor !== selectedPromotion.promotionId) {
          await loadPromotionBranches();
        }
      } else {
        branchGroup.hidden = true;
      }
    },
    function (error) {
      console.error("Promotion live update error:", error);

      showMessage(
        "Could not receive promotion updates. Please refresh the page.",
      );
    },
  );
}

// ==========================================
// LOOK UP PROMO ID
// ==========================================

async function lookupPromotion() {
  try {
    const promoID = promoInput.value.trim().toUpperCase();

    if (!promoID) {
      showMessage("Enter promo ID.");

      return false;
    }

    const promotionsQuery = query(
      collectionGroup(db, "promotions"),
      where("promoID", "==", promoID),
    );

    const promotionsSnap = await getDocs(promotionsQuery);

    if (promotionsSnap.empty) {
      selectedPromotion = null;

      registrationClosed = true;

      branchGroup.hidden = true;

      countdownContainer.hidden = true;

      if (promotionListener) {
        promotionListener();
        promotionListener = null;
      }

      showMessage("Promo ID not found. Please check the code.");

      return false;
    }

    if (promotionsSnap.size > 1) {
      selectedPromotion = null;

      registrationClosed = true;

      branchGroup.hidden = true;

      showMessage("Duplicated Promo ID. Please contact the organiser  .");
      if (promotionListener) {
        promotionListener();
        promotionListener = null;
      }

      return false;
    }

    const promotionDoc = promotionsSnap.docs[0];

    const promotion = promotionDoc.data();

    selectedPromotion = {
      ...promotion,

      promotionId: promotionDoc.id,

      sellerId: promotionDoc.ref.parent.parent.id,

      ref: promotionDoc.ref,

      branchIds: promotion.branchIds || [],
    };

    // Start listening for seller changes.

    listenForPromotionChanges(promotionDoc.ref);
    startRegistrationStatusUpdates();

    // Check current registration availability.

    updateRegistrationStatus();

    const availability = checkRegistrationAvailability(selectedPromotion);

    if (!availability.open) {
      branchGroup.hidden = true;

      showMessage(availability.reason);

      return false;
    }

    const branchesLoaded = await loadPromotionBranches();

    if (!branchesLoaded) {
      return false;
    }

    // Restore the customer's previously selected branch.
    const savedData = localStorage.getItem(PENDING_REGISTRATION_KEY);

    if (savedData) {
      try {
        const pending = JSON.parse(savedData);

        if (
          pending.branchId &&
          promotionBranches.some((branch) => branch.id === pending.branchId)
        ) {
          branchSelect.value = pending.branchId;
        }
      } catch (error) {
        console.error("Could not restore selected branch:", error);
      }
    }
    // Check again in case the seller closed registration
    // while branches were loading.

    updateRegistrationStatus();

    if (registrationClosed) {
      showMessage("Registration closed. Come back later.");

      return false;
    }

    showMessage("Valid Promo ID! Select your preferred branch.", true);

    return true;
  } catch (error) {
    console.error("Promo lookup error:", error);

    selectedPromotion = null;

    branchGroup.hidden = true;

    showMessage("Could not check Promo ID. Please try again. " + error.message);

    return false;
  }
}

// ==========================================
// SAVE PENDING REGISTRATION DETAILS
// ==========================================

function savePendingDetails() {
  const pendingData = {
    fullName: nameInput.value.trim(),

    email: emailInput.value.trim().toLowerCase(),

    promoID: promoInput.value.trim().toUpperCase(),

    branchId: branchSelect.value,
  };

  localStorage.setItem(PENDING_REGISTRATION_KEY, JSON.stringify(pendingData));
}

function restorePendingDetails() {
  const savedData = localStorage.getItem(PENDING_REGISTRATION_KEY);

  if (!savedData) return;

  try {
    const pending = JSON.parse(savedData);

    nameInput.value = pending.fullName || "";
    emailInput.value = pending.email || "";
    promoInput.value = pending.promoID || "";

    nameInput.readOnly = true;
    emailInput.readOnly = true;
    promoInput.readOnly = true;

    // Restore the branch after its options have loaded.
    if (pending.branchId) {
      branchSelect.value = pending.branchId;
    }
  } catch (error) {
    console.error("Could not restore pending registration:", error);
  }
}
// Do not automatically restore old pending details.
// restoreRegistration() handles the correct pending account after sign-in.
// ==========================================
// SEND EMAIL VERIFICATION
// ==========================================

async function sendVerificationEmail(user) {
  const signInUrl = new URL("register.html", window.location.href);
  signInUrl.searchParams.set("accountCreated", "success");

  const actionCodeSettings = {
    url: signInUrl.toString(),
    handleCodeInApp: false,
  };
  await sendEmailVerification(user, actionCodeSettings);
}

function showAvailableBranches(availableBranches) {
  branchSelect.innerHTML =
    '<option value="">Select an available branch</option>';

  promotionBranches = [];

  availableBranches.forEach(function (branch) {
    promotionBranches.push({
      id: branch.branchId,
      branchName: branch.branchName,
      branchAddress: branch.branchAddress,
    });

    const option = document.createElement("option");

    option.value = branch.branchId;
    option.textContent = branch.branchName + " - " + branch.branchAddress;

    branchSelect.appendChild(option);
  });

  branchGroup.hidden = false;
  branchSelect.required = true;
  branchSelect.disabled = false;
  branchSelect.value = "";
}

// ==========================================
// SAVE CUSTOMER REGISTRATION
// ==========================================

async function saveRegistration(user, pending) {
  if (registrationSaved || registrationSaveInProgress) {
    return registrationSaved;
  }

  registrationSaveInProgress = true;

  try {
    if (!user || !user.emailVerified) {
      showMessage("Please verify your email first.");
      return false;
    }

    await user.getIdToken(true);

    if (user.email.toLowerCase() !== pending.email.toLowerCase()) {
      showMessage("Email does not match.");
      return false;
    }

    // Use the customer's current selection, not an old saved selection.
    const selectedBranchId = branchSelect.value || pending.branchId;

    const valid = await lookupPromotion();

    if (!valid) {
      updateRegistrationStatus();
      return false;
    }

    // Restore the selected branch after checking the promotion.
    branchSelect.value = selectedBranchId || "";

    if (
      !selectedBranchId ||
      !promotionBranches.some(function (branch) {
        return branch.id === selectedBranchId;
      })
    ) {
      showMessage("Please select an available branch.");
      updateRegistrationStatus();
      return false;
    }

    const latestPromotionSnap = await getDoc(selectedPromotion.ref);

    if (!latestPromotionSnap.exists()) {
      showMessage("This promotion is no longer available.");
      return false;
    }

    selectedPromotion = {
      ...selectedPromotion,
      ...latestPromotionSnap.data(),
    };

    updateRegistrationStatus();

    if (registrationClosed) {
      showMessage(
        "Registration is currently closed. Your registration has not been saved.",
      );
      return false;
    }

    if (
      !selectedPromotion.branchIds ||
      !selectedPromotion.branchIds.includes(selectedBranchId)
    ) {
      showMessage(
        "Your selected branch is no longer participating in this promotion.",
      );
      return false;
    }

    // Check for an existing active registration.
    const existingRegistrationQuery = query(
      collection(db, "registrations"),
      where("customerId", "==", user.uid),
      where("promotionId", "==", selectedPromotion.promotionId),
    );

    const existingRegistrationSnapshot = await getDocs(
      existingRegistrationQuery,
    );

    const hasActiveRegistration = existingRegistrationSnapshot.docs.some(
      (registration) => registration.data().status === "registered",
    );

    if (hasActiveRegistration) {
      registrationSaved = true;
      formLocked = true;

      localStorage.removeItem(PENDING_REGISTRATION_KEY);

      showMessage("You are already registered for this promotion.", true);

      submitBtn.textContent = "Registration Already Completed";
      submitBtn.disabled = true;

      setTimeout(function () {
        window.location.href = "customer-ticket.html";
      }, 1500);

      return true;
    }

    // Save the latest details before contacting the backend.
    savePendingDetails();

    formLocked = true;
    submitBtn.disabled = true;
    submitBtn.textContent = "Saving Registration...";

    const idToken = await user.getIdToken();

    const response = await fetch(`${BACKEND_URL}/api/registrations/create`, {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        Authorization: `Bearer ${idToken}`,
      },
      body: JSON.stringify({
        fullName: pending.fullName,
        promoID: selectedPromotion.promoID,
        sellerId: selectedPromotion.sellerId,
        promotionId: selectedPromotion.promotionId,
        branchId: selectedBranchId,
      }),
    });

    const result = await response.json();

    // Handle a branch that has reached its capacity.
    if (result.code === "BRANCH_FULL") {
      formLocked = false;
      submitBtn.disabled = false;
      submitBtn.textContent = "Try Another Branch";

      const availableBranches = Array.isArray(result.availableBranches)
        ? result.availableBranches
        : [];

      if (availableBranches.length > 0) {
        showAvailableBranches(availableBranches);

        showMessage(
          "This branch is full. Please select another available branch.",
        );
      } else {
        showAvailableBranches([]);

        showMessage("All branches are currently full. Please try again later.");
      }

      return false;
    }

    if (!response.ok || result.success !== true) {
      throw new Error(result.message || "Could not save your registration.");
    }

    if (!result.registrationId) {
      throw new Error(
        "Registration was created, but its confirmation ID was not returned.",
      );
    }

    // Registration successfully created by the backend.
    registrationSaved = true;
    formLocked = true;

    localStorage.removeItem(PENDING_REGISTRATION_KEY);

    showMessage("Registration successful.", true);

    console.log("Registration ID:", result.registrationId);
    console.log("Customer UID:", user.uid);

    submitBtn.textContent = "Registration Completed";
    submitBtn.disabled = true;

    setTimeout(function () {
      window.location.href = "customer-ticket.html?accountCreated=success";
    }, 1500);

    return true;
  } catch (error) {
    console.error("Registration error:", error);

    showMessage("Could not save registration: " + error.message);

    formLocked = false;
    submitBtn.disabled = false;

    updateRegistrationStatus();

    return false;
  } finally {
    registrationSaveInProgress = false;
  }
}

// ==========================================
// RESTORE REGISTRATION AFTER EMAIL VERIFICATION
// ==========================================

async function restoreRegistration(user) {
  try {
    await reload(user);

    const currentUser = auth.currentUser;

    if (!currentUser) {
      return;
    }

    const savedData = localStorage.getItem(PENDING_REGISTRATION_KEY);

    if (!savedData) {
      return;
    }

    const pending = JSON.parse(savedData);

    if (currentUser.email.toLowerCase() !== pending.email.toLowerCase()) {
      showMessage(
        "The signed-in email does not match your registration email.",
      );

      return;
    }

    emailInput.value = currentUser.email;

    nameInput.value = pending.fullName;

    promoInput.value = pending.promoID;

    nameInput.readOnly = true;

    emailInput.readOnly = true;

    promoInput.readOnly = true;

    if (!currentUser.emailVerified) {
      formLocked = true;

      showMessage("Email not verified. Please check your inbox.");

      submitBtn.disabled = true;

      submitBtn.textContent = "Verify Your Email";

      return;
    }

    showMessage("Email verified! Completing your registration...", true);

    await saveRegistration(currentUser, pending);
  } catch (error) {
    console.error("Registration restoration error:", error);

    showMessage("Could not continue registration: " + error.message);
  }
}

// ==========================================
// CHECK PROMO ID WHEN CUSTOMER LEAVES FIELD
// ==========================================

promoInput.addEventListener("change", async function () {
  await lookupPromotion();
});

// ==========================================
// MAIN REGISTRATION BUTTON
// ==========================================

registerForm.addEventListener("submit", async function (event) {
  event.preventDefault();

  if (registrationSaved || formLocked) {
    return;
  }

  try {
    const fullName = nameInput.value.trim();

    const email = emailInput.value.trim().toLowerCase();

    const password = passwordInput.value;

    const confirmPassword = confirmPasswordInput.value;

    if (!fullName) {
      showMessage("Please enter your full name.");

      return;
    }

    if (!emailInput.checkValidity() || !email) {
      showMessage("Invalid email address.");

      return;
    }

    if (password.length < 6) {
      // Allow an already verified customer to retry registration
      // without entering their password again.
      const existingUser = auth.currentUser;

      if (
        existingUser &&
        existingUser.email &&
        existingUser.email.toLowerCase() === email
      ) {
        await reload(existingUser);

        const refreshedUser = auth.currentUser;

        if (refreshedUser && refreshedUser.emailVerified) {
          if (!branchSelect.value) {
            showMessage("Please select an available branch.");
            return;
          }

          savePendingDetails();

          await saveRegistration(refreshedUser, {
            fullName,
            email,
            promoID: promoInput.value.trim().toUpperCase(),
            branchId: branchSelect.value,
          });

          return;
        }
      }
      showMessage("Password must be at least 6 characters long.");

      return;
    }

    if (password !== confirmPassword) {
      showMessage("Your passwords do not match.");

      return;
    }

    submitBtn.disabled = true;

    submitBtn.textContent = "Checking Promotion...";

    submitBtn.disabled = true;

    submitBtn.textContent = "Checking Promotion...";

    // Remember the selected branch before looking up the promotion.

    const selectedBranchId = branchSelect.value;

    // Re-check the promotion.

    const valid = await lookupPromotion();

    if (!valid) {
      updateRegistrationStatus();

      return;
    }

    // Restore the selected branch.

    branchSelect.value = selectedBranchId;

    // Confirm that the branch is still available.

    if (
      !selectedBranchId ||
      !promotionBranches.some(function (branch) {
        return branch.id === selectedBranchId;
      })
    ) {
      showMessage("Select a branch.");

      updateRegistrationStatus();

      return;
    }
    if (registrationClosed) {
      showMessage("Registration for this promotion has closed.");

      updateRegistrationStatus();

      return;
    }

    savePendingDetails();

    let user = auth.currentUser;

    // REUSE OR CREATE CUSTOMER ACCOUNT

    if (user && user.email && user.email.toLowerCase() === email) {
      await reload(user);
      user = auth.currentUser;
    } else {
      try {
        submitBtn.textContent = "Signing In...";

        const result = await signInWithEmailAndPassword(auth, email, password);

        user = result.user;
      } catch (signInError) {
        if (
          signInError.code === "auth/user-not-found" ||
          signInError.code === "auth/invalid-credential"
        ) {
          // Try creating the account.
          // This succeeds if the old account was deleted.

          try {
            submitBtn.textContent = "Creating Account...";

            const result = await createUserWithEmailAndPassword(
              auth,
              email,
              password,
            );

            user = result.user;
          } catch (createError) {
            if (createError.code === "auth/email-already-in-use") {
              throw new Error(
                "This email already has an account, but the password is incorrect. Please check the password or reset it.",
              );
            }

            throw createError;
          }
        } else {
          throw signInError;
        }
      }
    }

    // CHECK EMAIL VERIFICATION

    await reload(user);

    user = auth.currentUser;

    if (user.emailVerified) {
      await saveRegistration(user, {
        fullName,

        email,

        promoID: promoInput.value.trim().toUpperCase(),

        branchId: branchSelect.value,
      });

      return;
    }

    // SAVE DETAILS AGAIN BEFORE SENDING EMAIL

    savePendingDetails();

    formLocked = true;

    submitBtn.textContent = "Sending Verification Email...";

    await sendVerificationEmail(user);

    showMessage("Verification email sent. Check your inbox.", true);

    submitBtn.textContent = "Verification Email Sent";

    submitBtn.disabled = true;

    nameInput.readOnly = true;

    emailInput.readOnly = true;

    promoInput.readOnly = true;

    branchSelect.disabled = true;
  } catch (error) {
    console.error("Registration error:", error);

    let errorText = error.message;

    if (
      error.code === "auth/invalid-credential" ||
      error.code === "auth/wrong-password" ||
      error.code === "auth/user-not-found"
    ) {
      errorText = "Unable to sign in. Please check your email and password.";
    } else if (error.code === "auth/email-already-in-use") {
      errorText =
        "This email already has an account. Please sign in using your existing password.";
    } else if (error.code === "auth/weak-password") {
      errorText = "Password is too weak.";
    } else if (error.code === "auth/invalid-email") {
      errorText = "Invalid email address.";
    }

    showMessage(errorText);

    formLocked = false;

    updateRegistrationStatus();
  }
});

// ==========================================
// INITIALIZE CUSTOMER REGISTRATION
// ==========================================

onAuthStateChanged(auth, async function (user) {
  if (user) {
    await restoreRegistration(user);
  }
});
