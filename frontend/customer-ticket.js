import { auth, db } from "./firebase.js";
const BACKEND_URL = "https://qless-backend-jeex.onrender.com";
import {
  signInWithEmailAndPassword,
  signOut,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  collection,
  query,
  where,
  getDocs,
  doc,
  getDoc,
  onSnapshot,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

// ==========================================
// HTML ELEMENTS
// ==========================================

const lookupForm = document.getElementById("ticketLookupForm");

const emailInput = document.getElementById("email");
const passwordInput = document.getElementById("password");
const promoInput = document.getElementById("promoID");

const lookupBtn = document.getElementById("lookupBtn");

const loadingMessage = document.getElementById("loadingMessage");
const errorMessage = document.getElementById("errorMessage");
const ticketCard = document.getElementById("ticketCard");

const logoutBtn = document.getElementById("logoutBtn");

const cancelTicketBtn = document.getElementById("cancelTicketBtn");

const cancellationMessage = document.getElementById("cancellationMessage");
// ==========================================
// VARIABLES
// ==========================================

let authenticatedCustomer = null;
let unsubscribeTicket = null;
let currentRegistration = null;

// ==========================================
// SHOW ERROR
// ==========================================

function showError(message) {
  loadingMessage.hidden = true;

  ticketCard.hidden = true;

  errorMessage.hidden = false;

  errorMessage.style.color = "red";

  errorMessage.textContent = message;
}

// ==========================================
// FORMAT DATE AND TIME
// ==========================================


function formatTime(value) {
  if (!value) return "Not available";

  // Handle Firestore Timestamp
  if (typeof value.toDate === "function") {
    value = value.toDate();
  }

  // Handle time strings such as "07:00" or "6:40"
  if (typeof value === "string") {
    const timeMatch = value.match(/^(\d{1,2}):(\d{2})$/);

    if (timeMatch) {
      let hours = Number(timeMatch[1]);
      const minutes = Number(timeMatch[2]);

      if (hours > 23 || minutes > 59) {
        return "Not available";
      }

      const period = hours >= 12 ? "PM" : "AM";

      hours = hours % 12 || 12;

      return `${hours}:${String(minutes).padStart(2, "0")} ${period}`;
    }
  }

  // Handle JavaScript Date or timestamp values
  const date = value instanceof Date ? value : new Date(value);

  if (isNaN(date.getTime())) {
    return "Not available";
  }

  return date.toLocaleTimeString("en-GH", {
    hour: "numeric",
    minute: "2-digit",
    hour12: true,
    timeZone: "Africa/Accra",
  });
}


// ==========================================
// GENERATE CUSTOMER TICKET QR CODE
// ==========================================

function generateTicketQR(ticket, registration) {
  const qrContainer = document.getElementById("ticketQrCode");

  qrContainer.innerHTML = "";

  if (typeof QRCode === "undefined") {
    console.error("QR Code library was not loaded.");

    qrContainer.textContent = "QR code could not be generated.";

    return;
  }

  const qrData = {
    type: "QLessTicket",

    ticketId: ticket.id,

    ticketNumber: ticket.ticketNumber || ticket.id,

    sellerId: registration.sellerId,

    promotionId: registration.promotionId,

    promoID: registration.promoID,

    branchId: ticket.branchId || registration.branchId,

    customerId: ticket.customerId,
  };

  new QRCode(qrContainer, {
    text: JSON.stringify(qrData),

    width: 200,

    height: 200,

    colorDark: "#000000",

    colorLight: "#ffffff",

    correctLevel: QRCode.CorrectLevel.H,
  });
}

// ==========================================
// REQUEST TICKET GENERATION FROM C++ BACKEND
// ==========================================

async function requestTicketGeneration(registration, customer) {
  const idToken = await customer.getIdToken();

  const response = await fetch(`${BACKEND_URL}/api/tickets/generate`, {
    method: "POST",

    headers: {
      "Content-Type": "application/json",
      "Authorization": `Bearer ${idToken}`,
    },

    body: JSON.stringify({
      registrationId: registration.id,
    }),
  });

  const result = await response.json();

  if (!response.ok) {
    throw new Error(
      result.message || "Could not generate your ticket."
    );
  }

  return result;
}


// ==========================================
// REQUEST TICKET CANCELLATION FROM C++ BACKEND
// ==========================================

async function requestTicketCancellation(registrationId, customer) {
  const idToken = await customer.getIdToken();

  const response = await fetch(`${BACKEND_URL}/api/tickets/cancel`, {
    method: "POST",

    headers: {
      "Content-Type": "application/json",
      "Authorization": `Bearer ${idToken}`,
    },

    body: JSON.stringify({
      registrationId: registrationId,
    }),
  });

  const result = await response.json();

  if (!response.ok) {
    throw new Error(
      result.message || "Could not cancel your ticket."
    );
  }

  return result;
}


// ==========================================
// FIND CUSTOMER REGISTRATION
// ==========================================

async function findCustomerRegistration(customer) {
  try {
    loadingMessage.hidden = false;

    loadingMessage.textContent = "Finding your registration...";

    errorMessage.hidden = true;

    ticketCard.hidden = true;

    const promoID = promoInput.value.trim().toUpperCase();

    if (!promoID) {
      showError("Please enter your Promo ID.");

      return;
    }

    // FIND REGISTRATION USING CUSTOMER UID
    // AND THE SELECTED PROMO ID

    const registrationQuery = query(
      collection(db, "registrations"),

      where("customerId", "==", customer.uid),

      where("promoID", "==", promoID),
    );

    const registrationSnapshot = await getDocs(registrationQuery);
    console.log("Logged-in customer UID:", customer.uid);
    console.log("Entered Promo ID:", promoID);
    console.log("Matching registrations:", registrationSnapshot.size);

    registrationSnapshot.forEach((doc) => {
      console.log("Registration found:", doc.id, doc.data());
    });

    if (registrationSnapshot.empty) {
      showError(
        "Ticket not available. Check again later or contact the seller for assistance.",
      );

      return;
    }

    const registrationDoc = registrationSnapshot.docs[0];

    const registration = {
      id: registrationDoc.id,
      ...registrationDoc.data(),
    };

    currentRegistration = registration;

    // GENERATE THE TICKET AUTOMATICALLY

    loadingMessage.textContent = "Generating your ticket..." +
                                  "Please do not refresh this page...";

    await requestTicketGeneration(registration, customer);

    // LOAD THE CUSTOMER'S TICKET
    loadCustomerTicket(registration, customer.uid);
  } catch (error) {
    console.error("Registration lookup error:", error);

    showError("Could not retrieve your registration: " + error.message);
  }
}

// ==========================================
// LOAD CUSTOMER TICKET IN REAL TIME
// ==========================================

function loadCustomerTicket(registration, customerId) {
  const ticketsQuery = query(
    collection(
      db,

      "sellers",

      registration.sellerId,

      "promotions",

      registration.promotionId,

      "tickets",
    ),

    where("customerId", "==", customerId),
  );

  if (unsubscribeTicket) {
    unsubscribeTicket();

    unsubscribeTicket = null;
  }

  unsubscribeTicket = onSnapshot(
    ticketsQuery,

    async function (ticketSnapshot) {
      try {
        if (ticketSnapshot.empty) {
          loadingMessage.hidden = false;

          loadingMessage.textContent =
            "Your ticket has not been generated yet. Please check again later.";

          ticketCard.hidden = true;

          errorMessage.hidden = true;

          return;
        }

        const ticketDoc = ticketSnapshot.docs[0];

        const ticket = {
          id: ticketDoc.id,

          ...ticketDoc.data(),
        };

        // LOAD PROMOTION DETAILS

        const promotionRef = doc(
          db,

          "sellers",

          registration.sellerId,

          "promotions",

          registration.promotionId,
        );

        const promotionSnap = await getDoc(promotionRef);

        let promotionName = "QLess Promotion";

        if (promotionSnap.exists()) {
          promotionName = promotionSnap.data().promotionName || promotionName;
        }

        // LOAD BRANCH DETAILS

        const branchRef = doc(
          db,

          "sellers",

          registration.sellerId,

          "branches",

          registration.branchId,
        );

        const branchSnap = await getDoc(branchRef);

        let branchName = "Assigned Branch";

        if (branchSnap.exists()) {
          branchName = branchSnap.data().branchName || branchName;
        }

        // DISPLAY TICKET DETAILS

        document.getElementById("ticketNumber").textContent =
          ticket.ticketNumber || ticket.id;

        document.getElementById("customerName").textContent =
          ticket.fullName || registration.fullName || "Customer";

        document.getElementById("promotionName").textContent = promotionName;

        document.getElementById("branchName").textContent = branchName;

        document.getElementById("groupNumber").textContent = ticket.groupNumber
          ? "Group " + ticket.groupNumber
          : "Not assigned";

        document.getElementById("serviceStart").textContent = formatTime(
          ticket.serviceStart,
        );

        document.getElementById("serviceEnd").textContent = formatTime(
          ticket.serviceEnd,
        );

        document.getElementById("arrivalTime").textContent = formatTime(
          ticket.arrivalTime,
        );

        document.getElementById("ticketStatus").textContent =
          ticket.status || "Awaiting";

          // SHOW CANCELLATION ONLY FOR AWAITING TICKETS

const canCancel = ticket.status === "awaiting";

cancelTicketBtn.hidden = !canCancel;

cancelTicketBtn.disabled = false;

cancellationMessage.hidden = true;

        // GENERATE TICKET QR CODE

        generateTicketQR(ticket, registration);

        // SHOW TICKET

        loadingMessage.hidden = true;

        errorMessage.hidden = true;

        ticketCard.hidden = false;
      } catch (error) {
        console.error("Ticket display error:", error);

        showError("Could not display your ticket: " + error.message);
      }
    },

    function (error) {
      console.error("Ticket listener error:", error);

      showError("Could not monitor your ticket: " + error.message);
    },
  );
}

// ==========================================
// CUSTOMER LOGIN AND TICKET LOOKUP
// ==========================================

lookupForm.addEventListener("submit", async function (event) {
  event.preventDefault();

  const email = emailInput.value.trim().toLowerCase();

  const password = passwordInput.value;

  const promoID = promoInput.value.trim().toUpperCase();

  // VALIDATE INPUTS

  if (!emailInput.checkValidity() || !email) {
    showError("Please enter a valid email address.");

    return;
  }

  if (!password) {
    showError("Please enter your password.");

    return;
  }

  if (!promoID) {
    showError("Please enter your Promo ID.");

    return;
  }

  try {
    lookupBtn.disabled = true;

    lookupBtn.textContent = "Checking...";

    loadingMessage.hidden = false;

    loadingMessage.textContent = "Signing you in...";

    errorMessage.hidden = true;

    ticketCard.hidden = true;

    // STOP ANY PREVIOUS TICKET LISTENER

    if (unsubscribeTicket) {
      unsubscribeTicket();

      unsubscribeTicket = null;
    }

    // SIGN OUT AN EXISTING SESSION FIRST
    // SO THE ENTERED PASSWORD IS ALWAYS CHECKED

    if (auth.currentUser) {
      await signOut(auth);
    }

    // SIGN IN USING EMAIL AND PASSWORD

    const result = await signInWithEmailAndPassword(
      auth,

      email,

      password,
    );

    authenticatedCustomer = result.user;

    // REMOVE PASSWORD AFTER SUCCESSFUL LOGIN
    passwordInput.value = "";
    // ALLOW CUSTOMER TO CHECK THEIR OTHER PROMOTIONS

    emailInput.readOnly = true;

    logoutBtn.hidden = false;

    loadingMessage.textContent = "Finding your registration...";

    // FIND THE REGISTRATION FOR THIS PROMO ID

    await findCustomerRegistration(authenticatedCustomer);
  } catch (error) {
    console.error("Customer login error:", error);

    if (
      error.code === "auth/invalid-credential" ||
      error.code === "auth/wrong-password" ||
      error.code === "auth/user-not-found"
    ) {
      showError(
        "Incorrect email or password. Please check your details and try again.",
      );
    } else if (error.code === "auth/invalid-email") {
      showError("Please enter a valid email address.");
    } else if (error.code === "auth/too-many-requests") {
      showError("Too many unsuccessful attempts. Please try again later.");
    } else if (error.code === "auth/network-request-failed") {
      showError("Network error. Please check your internet connection.");
    } else {
      showError("Could not sign in: " + error.message);
    }
  } finally {
    lookupBtn.disabled = false;

    lookupBtn.textContent = "Find My Ticket";
  }
});


// ==========================================
// CANCEL CUSTOMER TICKET
// ==========================================

cancelTicketBtn.addEventListener("click", async function () {
  if (!currentRegistration || !authenticatedCustomer) {
    alert("Please retrieve your ticket first.");
    return;
  }

  const confirmed = confirm(
    "Are you sure you want to cancel your ticket? This action cannot be undone."
  );

  if (!confirmed) {
    return;
  }

  try {
    cancelTicketBtn.disabled = true;
    cancelTicketBtn.textContent = "Cancelling...";

    cancellationMessage.hidden = true;

    const result = await requestTicketCancellation(
      currentRegistration.id,
      authenticatedCustomer
    );

    cancellationMessage.textContent =
      result.message || "Ticket cancelled successfully.";

    cancellationMessage.style.color = "green";
    cancellationMessage.hidden = false;

  } catch (error) {
    console.error("Ticket cancellation error:", error);

    cancellationMessage.textContent = error.message;
    cancellationMessage.style.color = "red";
    cancellationMessage.hidden = false;

    cancelTicketBtn.disabled = false;
    cancelTicketBtn.textContent = "Cancel My Ticket";
  }
});


// ==========================================
// SIGN OUT
// ==========================================

logoutBtn.addEventListener("click", async function () {
  try {
    if (unsubscribeTicket) {
      unsubscribeTicket();

      unsubscribeTicket = null;
    }

    await signOut(auth);

    authenticatedCustomer = null;

    window.location.href = "register.html";
  } catch (error) {
    console.error("Sign out error:", error);

    alert("Could not sign out. Please try again.");
  }
});

// ==========================================
// INITIALIZE CUSTOMER TICKET PAGE
// ==========================================

function initializeTicketPage() {
  // CUSTOMER MUST ENTER EMAIL, PASSWORD
  // AND PROMO ID TO CHECK A TICKET.

  logoutBtn.hidden = true;

  ticketCard.hidden = true;

  loadingMessage.hidden = true;

  errorMessage.hidden = true;
}

// ==========================================
// SHOW / HIDE PASSWORD
// ==========================================

const togglePassword = document.getElementById("togglePassword");

const eyeIcon = document.getElementById("eyeIcon");

togglePassword.addEventListener("click", function () {
  const isPassword = passwordInput.type === "password";

  passwordInput.type = isPassword ? "text" : "password";

  togglePassword.setAttribute(
    "aria-label",
    isPassword ? "Hide password" : "Show password",
  );

  eyeIcon.innerHTML = isPassword
    ? `
            <path d="M3 3l18 18"></path>
            <path d="M10.6 10.6a2 2 0 0 0 2.8 2.8"></path>
            <path d="M9.9 5.2A11 11 0 0 1 12 5c6.5 0 10 7 10 7a14 14 0 0 1-3 3.8"></path>
            <path d="M6.2 6.2C3.5 8 2 12 2 12s3.5 7 10 7a10 10 0 0 0 4-.8"></path>
          `
    : `
            <path d="M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7-10-7-10-7Z"></path>
            <circle cx="12" cy="12" r="3"></circle>
          `;
});

// ==========================================
// START
// ==========================================

initializeTicketPage();
