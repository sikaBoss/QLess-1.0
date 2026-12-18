const BACKEND_URL = "https://qless-backend-jeex.onrender.com";
import { auth, db } from "./firebase.js";

import {
  createUserWithEmailAndPassword,
  signInWithEmailAndPassword,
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

const otpSection = document.getElementById("otpSection");
const otpInput = document.getElementById("otpInput");
const otpHint = document.getElementById("otpHint");
const verifyOtpBtn = document.getElementById("verifyOtpBtn");
const resendOtpBtn = document.getElementById("resendOtpBtn");
const changeDetailsBtn = document.getElementById("changeDetailsBtn");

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

let promotionOtpVerified = false;
let otpResendInterval = null;
let otpResendSeconds = 0;
let otpActionInProgress = false;
let registrationSubmissionInProgress = false;

const PENDING_REGISTRATION_KEY = "qlessPendingRegistration";

// ==========================================
// DISPLAY MESSAGES
// ==========================================

let progressMessageActive = false;

function showMessage(text, success = false) {
  message.hidden = false;
  message.textContent = text;
  message.style.color = success ? "green" : "red";
}

function showProgressMessage(text) {
  progressMessageActive = true;
  message.hidden = false;
  message.textContent = text;
  message.style.color = "#2563eb";
}

function clearProgressMessage() {
  progressMessageActive = false;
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

async function readBackendResponse(response) {
  const responseText = await response.text();

  if (!responseText.trim()) {
    throw new Error(
      `The backend returned an empty response (HTTP ${response.status}).`,
    );
  }

  try {
    return JSON.parse(responseText);
  } catch (error) {
    throw new Error(
      `The backend returned an invalid JSON response (HTTP ${response.status}).`,
    );
  }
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

  if (
    !formLocked &&
    !registrationSaved &&
    !registrationSubmissionInProgress &&
    !otpActionInProgress
  ) {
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

    if (availability && !progressMessageActive) {
      showMessage("Valid Promo ID! Select your preferred branch.", true);
    }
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

  if (!savedData) {
    nameInput.readOnly = false;
    emailInput.readOnly = false;
    promoInput.readOnly = false;
    return;
  }

  try {
    const pending = JSON.parse(savedData);

    nameInput.value = pending.fullName || "";
    emailInput.value = pending.email || "";
    promoInput.value = pending.promoID || "";

    // Restored details must remain editable.
    nameInput.readOnly = false;
    emailInput.readOnly = false;
    promoInput.readOnly = false;

    if (pending.branchId) {
      branchSelect.value = pending.branchId;
    }

    formLocked = false;
  } catch (error) {
    console.error("Could not restore pending registration:", error);

    localStorage.removeItem(PENDING_REGISTRATION_KEY);

    nameInput.readOnly = false;
    emailInput.readOnly = false;
    promoInput.readOnly = false;
  }
}

// Do not automatically restore old pending details.
// restoreRegistration() handles the correct pending account after sign-in.

// ==========================================
// PROMOTION EMAIL OTP
// ==========================================


function startOtpResendCountdown(seconds) {
  if (otpResendInterval) {
    clearInterval(otpResendInterval);
    otpResendInterval = null;
  }

  const duration = Math.max(0, Number(seconds) || 0);
  const endTime = Date.now() + duration * 1000;

  function updateCountdown() {
    const remaining = Math.max(0, Math.ceil((endTime - Date.now()) / 1000));

    otpResendSeconds = remaining;

    if (remaining <= 0) {
      if (otpResendInterval) {
        clearInterval(otpResendInterval);
        otpResendInterval = null;
      }

      resendOtpBtn.disabled = false;
      resendOtpBtn.textContent = "Resend Code";
      return;
    }

    resendOtpBtn.disabled = true;
    resendOtpBtn.textContent = `Resend Code (${remaining}s)`;
  }

  updateCountdown();

  if (duration > 0) {
    otpResendInterval = setInterval(updateCountdown, 250);
  }
}

function lockRegistrationForOtp() {
  formLocked = true;

  nameInput.readOnly = true;
  emailInput.readOnly = true;
  promoInput.readOnly = true;

  submitBtn.disabled = true;
  submitBtn.textContent = "Verify Your Email";

  otpSection.hidden = false;
  otpInput.focus();
}

function unlockRegistrationForEditing() {
  // Do not allow changes while another operation is running.
  if (
    otpActionInProgress ||
    registrationSubmissionInProgress ||
    registrationSaveInProgress ||
    registrationSaved
  ) {
    return;
  }

  // Remove the saved pending registration from this browser.
  localStorage.removeItem(PENDING_REGISTRATION_KEY);

  // Reset OTP verification state.
  promotionOtpVerified = false;
  formLocked = false;
  otpInput.value = "";
  otpSection.hidden = true;

  // Unlock customer details.
  nameInput.readOnly = false;
  emailInput.readOnly = false;
  promoInput.readOnly = false;

  // Reset resend countdown.
  if (otpResendInterval) {
    clearInterval(otpResendInterval);
    otpResendInterval = null;
  }

  otpResendSeconds = 0;

  resendOtpBtn.disabled = true;
  resendOtpBtn.textContent = "Resend Code (60s)";

  verifyOtpBtn.disabled = true;
  verifyOtpBtn.textContent = "Verify Code";

  // Restore the registration button.
  submitBtn.disabled = false;
  submitBtn.textContent = "Register";

  // Clear any previous progress message.
  clearProgressMessage();

  showMessage(
    "You can now edit your registration details. Submit again to continue.",
  );

  // Recheck the promotion and registration availability.
  updateRegistrationStatus();

  nameInput.focus();
}

changeDetailsBtn.addEventListener("click", unlockRegistrationForEditing);

async function requestPromotionOtp(user, pending) {
  if (otpActionInProgress) return false;

  if (!user || !selectedPromotion) {
    showMessage("Please check your promotion details again.");
    return false;
  }

  otpActionInProgress = true;
  verifyOtpBtn.disabled = true;
  resendOtpBtn.disabled = true;

  showProgressMessage("Sending verification code...");

  try {
    const idToken = await user.getIdToken(true);

    const response = await fetch(
      `${BACKEND_URL}/api/registration-otp/request`,
      {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          Authorization: `Bearer ${idToken}`,
        },
        body: JSON.stringify({
          sellerId: selectedPromotion.sellerId,
          promotionId: selectedPromotion.promotionId,
          promoID: selectedPromotion.promoID,
        }),
      },
    );

    const result = await readBackendResponse(response);

    // Customer has already consumed their OTP through registration.
    if (result.code === "OTP_CONSUMED") {
      localStorage.removeItem(PENDING_REGISTRATION_KEY);

      promotionOtpVerified = false;
      registrationSaved = true;
      formLocked = true;

      otpSection.hidden = true;
      otpInput.value = "";

      showMessage(
        "You have already registered. Redirecting to your ticket...",
        true,
      );

      submitBtn.disabled = true;
      submitBtn.textContent = "Registration Completed";

      setTimeout(function () {
        window.location.href = "customer-ticket.html";
      }, 1500);

      return true;
    }

    // The customer has already verified this promotion.
    if (response.ok && result.alreadyVerified === true) {
      promotionOtpVerified = true;
      clearProgressMessage();

      otpSection.hidden = true;

      showMessage("Email already verified. Completing registration...", true);

      return await saveRegistration(user, pending);
    }

    // A code was recently sent. Keep the OTP entry available.
    if (response.status === 429) {
      lockRegistrationForOtp();

      otpHint.textContent =
        "A code was recently sent. Enter the code from your email.";

      startOtpResendCountdown(result.resendAfterSeconds || 60);

      clearProgressMessage();
      showMessage(
        result.message || "Please wait before requesting another code.",
      );

      return false;
    }

    if (!response.ok || result.success !== true) {
      throw new Error(
        result.message || "Could not send your verification code.",
      );
    }

    promotionOtpVerified = false;

    lockRegistrationForOtp();

    otpHint.textContent =
      "Enter the six-digit code sent to your email. The code expires in 10 minutes.";

    otpInput.value = "";

    startOtpResendCountdown(result.resendAfterSeconds || 60);

    clearProgressMessage();

    showMessage(
      "Verification code sent! Check your inbox, Spam or Junk folder for the six-digit code.",
      true,
    );

    return true;
  } catch (error) {
    console.error("OTP request error:", error);

    showMessage(error.message || "Could not send your verification code.");
    clearProgressMessage();

    // The OTP request failed. Allow the customer to correct their details.
formLocked = false;

nameInput.readOnly = false;
emailInput.readOnly = false;
promoInput.readOnly = false;

otpSection.hidden = true;
otpInput.value = "";

submitBtn.disabled = false;
submitBtn.textContent = "Continue";

verifyOtpBtn.disabled = true;
resendOtpBtn.disabled = true;

if (otpResendInterval) {
  clearInterval(otpResendInterval);
  otpResendInterval = null;
}

otpResendSeconds = 0;

resendOtpBtn.textContent = "Resend Code";

updateRegistrationStatus();

    resendOtpBtn.disabled = otpResendSeconds > 0;

    return false;
  } finally {
    otpActionInProgress = false;

    if (!registrationSaved) {
      verifyOtpBtn.disabled = otpSection.hidden;

      resendOtpBtn.disabled = otpSection.hidden || otpResendSeconds > 0;
    } else {
      verifyOtpBtn.disabled = true;
      resendOtpBtn.disabled = true;
    }
  }
}

async function verifyPromotionOtp() {
  if (otpActionInProgress) return;

  const otp = otpInput.value.trim();

  if (!/^\d{6}$/.test(otp)) {
    showMessage("Enter the six-digit verification code.");
    return;
  }

  const user = auth.currentUser;

  if (!user || !selectedPromotion) {
    showMessage("Your session has expired. Please sign in again.");
    return;
  }

  otpActionInProgress = true;
  verifyOtpBtn.disabled = true;
  resendOtpBtn.disabled = true;
  verifyOtpBtn.textContent = "Verifying...";

  showProgressMessage("Verifying your code...");

  try {
    const idToken = await user.getIdToken(true);

    const response = await fetch(`${BACKEND_URL}/api/registration-otp/verify`, {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        Authorization: `Bearer ${idToken}`,
      },
      body: JSON.stringify({
        sellerId: selectedPromotion.sellerId,
        promotionId: selectedPromotion.promotionId,
        promoID: selectedPromotion.promoID,
        otp: otp,
      }),
    });

    const result = await readBackendResponse(response);

    if (!response.ok || result.verified !== true) {
      const attemptsMessage =
        typeof result.attemptsRemaining === "number"
          ? ` ${result.attemptsRemaining} attempt(s) remaining.`
          : "";

      throw new Error(
        (result.message || "The verification code is incorrect or expired.") +
          attemptsMessage,
      );
    }

    promotionOtpVerified = true;
    otpSection.hidden = true;

    if (otpResendInterval) {
      clearInterval(otpResendInterval);
      otpResendInterval = null;
    }

    showProgressMessage("Email verified! Completing your registration...");

    const pending = {
      fullName: nameInput.value.trim(),
      email: emailInput.value.trim().toLowerCase(),
      promoID: promoInput.value.trim().toUpperCase(),
      branchId: branchSelect.value,
    };

    savePendingDetails();

    await saveRegistration(user, pending);
  } catch (error) {
    console.error("OTP verification error:", error);
    clearProgressMessage();
    showMessage(error.message || "Could not verify your code.");
  } finally {
    otpActionInProgress = false;

    if (promotionOtpVerified || registrationSaved || otpSection.hidden) {
      verifyOtpBtn.disabled = true;
      resendOtpBtn.disabled = true;
    } else {
      verifyOtpBtn.disabled = false;
      console.log("OTP RESTORATION COMPLETE");
      console.log("OTP section hidden:", otpSection.hidden);
      console.log("Verify button disabled:", verifyOtpBtn.disabled);
      console.log("Registration saved:", registrationSaved);
      console.log("Form locked:", formLocked);
      resendOtpBtn.disabled = otpResendSeconds > 0;
    }

    verifyOtpBtn.textContent = "Verify Code";
  }
}

// OTP BUTTON EVENTS

verifyOtpBtn.addEventListener("click", verifyPromotionOtp);

resendOtpBtn.addEventListener("click", async function () {
  const user = auth.currentUser;

  if (!user || !selectedPromotion || otpActionInProgress) return;

  const pending = {
    fullName: nameInput.value.trim(),
    email: emailInput.value.trim().toLowerCase(),
    promoID: promoInput.value.trim().toUpperCase(),
    branchId: branchSelect.value,
  };

  savePendingDetails();

  await requestPromotionOtp(user, pending);
});

otpInput.addEventListener("keydown", function (event) {
  if (event.key === "Enter") {
    event.preventDefault();
    verifyPromotionOtp();
  }
});

otpInput.addEventListener("input", function () {
  otpInput.value = otpInput.value.replace(/\D/g, "").slice(0, 6);
});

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
    if (!user || !promotionOtpVerified) {
      showMessage("Please verify your email for this promotion first.");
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

    showProgressMessage("Completing your registration...");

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

    const result = await readBackendResponse(response);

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
    clearProgressMessage();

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
    clearProgressMessage();

    showMessage("Could not save registration: " + error.message);
    clearProgressMessage();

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

    if (!currentUser) return;

    const savedData = localStorage.getItem(PENDING_REGISTRATION_KEY);

    if (!savedData) return;

    const pending = JSON.parse(savedData);

    if (
      !currentUser.email ||
      currentUser.email.toLowerCase() !== pending.email.toLowerCase()
    ) {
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

    const valid = await lookupPromotion();

    if (!valid) return;

    // Check whether this customer already has a registered ticket.
    const existingQuery = query(
      collection(db, "registrations"),
      where("customerId", "==", currentUser.uid),
      where("promotionId", "==", selectedPromotion.promotionId),
    );

    const existingSnapshot = await getDocs(existingQuery);

    const alreadyRegistered = existingSnapshot.docs.some(
      (registration) => registration.data().status === "registered",
    );

    if (alreadyRegistered) {
      // Registration is complete. Do not request another OTP.
      localStorage.removeItem(PENDING_REGISTRATION_KEY);

      registrationSaved = true;
      formLocked = true;

      if (otpSection) otpSection.hidden = true;
      if (otpInput) otpInput.value = "";

      nameInput.value = "";
      emailInput.value = "";
      promoInput.value = "";
      branchSelect.value = "";

      showMessage("You are already registered for this promotion.", true);

      submitBtn.textContent = "Registration Already Completed";
      submitBtn.disabled = true;

      setTimeout(function () {
        window.location.href = "customer-ticket.html";
      }, 1500);

      return;
    }

    // No completed registration exists. Restore the pending branch.
    branchSelect.value = pending.branchId || "";

    const branchIsValid = promotionBranches.some(function (branch) {
      return branch.id === branchSelect.value;
    });

    if (!branchIsValid) {
      formLocked = false;
      submitBtn.disabled = false;
      submitBtn.textContent = "Continue";

      showMessage("Please select an available branch to continue.");
      return;
    }

    // Only request OTP when registration is genuinely incomplete.
    // Restore the existing OTP entry without sending another email.
    promotionOtpVerified = false;

    lockRegistrationForOtp();

    otpSection.hidden = false;
    otpInput.value = "";

    otpHint.textContent =
      "Enter the verification code previously sent to your email. If it has expired, request a new code.";

    verifyOtpBtn.disabled = false;
    verifyOtpBtn.textContent = "Verify Code";

    resendOtpBtn.disabled = otpResendSeconds > 0;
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

  if (registrationSaved || formLocked || registrationSubmissionInProgress)
    return;

  registrationSubmissionInProgress = true;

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

    let user = auth.currentUser;

    // Reuse an account already signed in with this email.
    const matchingSignedInUser =
      user && user.email && user.email.toLowerCase() === email;

    if (!matchingSignedInUser) {
      if (password.length < 6) {
        showMessage("Password must be at least 6 characters long.");
        return;
      }

      if (password !== confirmPassword) {
        showMessage("Your passwords do not match.");
        return;
      }
    }

    submitBtn.disabled = true;
    submitBtn.textContent = "Checking Promotion...";

    showProgressMessage("Checking promotion...");

    // Remember the branch before looking up the promotion.
    const selectedBranchId = branchSelect.value;

    const valid = await lookupPromotion();

    if (!valid) {
      updateRegistrationStatus();
      return;
    }

    // Restore the customer's branch selection.
    branchSelect.value = selectedBranchId;

    if (
      !selectedBranchId ||
      !promotionBranches.some(function (branch) {
        return branch.id === selectedBranchId;
      })
    ) {
      showMessage("Please select an available branch.");
      updateRegistrationStatus();
      return;
    }

    if (registrationClosed) {
      showMessage("Registration for this promotion has closed.");
      updateRegistrationStatus();
      return;
    }

    savePendingDetails();

    // Reuse the currently signed-in account.
    if (matchingSignedInUser) {
      await reload(user);
      user = auth.currentUser;
    } else {
      try {
        submitBtn.textContent = "Signing In...";
        showProgressMessage("Signing in to your account...");

        const result = await signInWithEmailAndPassword(auth, email, password);

        user = result.user;
      } catch (signInError) {
        if (
          signInError.code === "auth/user-not-found" ||
          signInError.code === "auth/invalid-credential"
        ) {
          // Create a new account if the account does not exist.
          try {
            submitBtn.textContent = "Creating Account...";
            showProgressMessage("Creating your account...");

            const result = await createUserWithEmailAndPassword(
              auth,
              email,
              password,
            );

            user = result.user;
          } catch (createError) {
            if (createError.code === "auth/email-already-in-use") {
              throw new Error(
                "This email already has an account. Please sign in using your existing password.",
              );
            }
            throw createError;
          }
        } else {
          throw signInError;
        }
      }
    }

    if (!user || !user.email || user.email.toLowerCase() !== email) {
      throw new Error("The signed-in account does not match your email.");
    }

    await reload(user);
    user = auth.currentUser;

    const pending = {
      fullName,
      email,
      promoID: promoInput.value.trim().toUpperCase(),
      branchId: branchSelect.value,
    };

    savePendingDetails();

    // If this promotion's OTP was already verified, retry registration.
    if (promotionOtpVerified) {
      await saveRegistration(user, pending);
      return;
    }

    // Otherwise request a new promotion-specific OTP.
    await requestPromotionOtp(user, pending);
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

    clearProgressMessage();
    showMessage(errorText);

    formLocked = false;
    submitBtn.disabled = false;
    submitBtn.textContent = "Continue";

    updateRegistrationStatus();
  } finally {
    registrationSubmissionInProgress = false;
  }
});

// ==========================================
// INITIALIZE CUSTOMER REGISTRATION
// ==========================================

onAuthStateChanged(auth, async function (user) {
  if (user && !registrationSubmissionInProgress) {
    await restoreRegistration(user);
  }
});
