import { auth, db } from "./firebase.js";

import {
  onAuthStateChanged,
  signOut,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  doc,
  getDoc,
  collectionGroup,
  query,
  where,
  onSnapshot,
  updateDoc,
  serverTimestamp,
  runTransaction,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

// =====================================
// HTML ELEMENTS
// =====================================

const staffName = document.getElementById("staffName");
const branchName = document.getElementById("branchName");
const waitingCount = document.getElementById("waitingCount");
const servedCount = document.getElementById("servedCount");
const ticketsList = document.getElementById("ticketsList");
const loadingMessage = document.getElementById("loadingMessage");
const errorMessage = document.getElementById("errorMessage");
const ticketSearch = document.getElementById("ticketSearch");
const logoutBtn = document.getElementById("logoutBtn");

// QR scanner elements
const startScannerBtn = document.getElementById("startScannerBtn");
const stopScannerBtn = document.getElementById("stopScannerBtn");
const scanMessage = document.getElementById("scanMessage");
const scannedTicketDetails = document.getElementById(
  "scannedTicketDetails",
);
const scannedCustomerName = document.getElementById("scannedCustomerName");
const scannedTicketNumber = document.getElementById("scannedTicketNumber");
const confirmScannedTicketBtn = document.getElementById(
  "confirmScannedTicketBtn",
);

// =====================================
// VARIABLES
// =====================================

let allTickets = [];
let currentStaff = null;
let unsubscribeTickets = null;

let qrScanner = null;
let scannerRunning = false;
let isProcessingScan = false;
let pendingScannedTicket = null;

// =====================================
// CHECK STAFF LOGIN
// =====================================

onAuthStateChanged(auth, async function (user) {
  if (!user) {
    window.location.href = "staff-login.html";
    return;
  }

  try {
    const staffRef = doc(db, "staffProfiles", user.uid);

    const staffSnap = await getDoc(staffRef);

    if (!staffSnap.exists() || staffSnap.data().role !== "staff") {
      await signOut(auth);
      window.location.href = "staff-login.html";
      return;
    }

    currentStaff = {
      ...staffSnap.data(),
      staffId: user.uid,
    };

    staffName.textContent = currentStaff.staffName;
    branchName.textContent = currentStaff.branchName;

    loadBranchTickets();
  } catch (error) {
    console.error("Staff verification error:", error);

    errorMessage.hidden = false;
    errorMessage.textContent =
      "Could not verify your staff account: " + error.message;

    loadingMessage.hidden = true;
  }
});

// =====================================
// LOAD BRANCH TICKETS
// =====================================

function loadBranchTickets() {
  loadingMessage.textContent = "Loading customer queue...";

  const ticketsQuery = query(
    collectionGroup(db, "tickets"),
    where("sellerId", "==", currentStaff.sellerId),
    where("branchId", "==", currentStaff.branchId),
  );

  unsubscribeTickets = onSnapshot(
    ticketsQuery,

    function (snapshot) {
      allTickets = snapshot.docs.map(function (ticketDoc) {
        return {
          id: ticketDoc.id,
          ref: ticketDoc.ref,
          ...ticketDoc.data(),
        };
      });

      waitingCount.textContent = allTickets.filter(
        (ticket) => ticket.status === "awaiting",
      ).length;

      servedCount.textContent = allTickets.filter(
        (ticket) => ticket.status === "served",
      ).length;

      loadingMessage.hidden = true;
      errorMessage.hidden = true;

      displayTickets();
    },

    function (error) {
      console.error("Ticket loading error:", error);

      loadingMessage.hidden = true;
      errorMessage.hidden = false;

      errorMessage.textContent = "Could not load tickets: " + error.message;
    },
  );
}

// =====================================
// DISPLAY TICKETS
// =====================================

function displayTickets() {
  ticketsList.innerHTML = "";

  const searchText = ticketSearch.value.trim().toLowerCase();

  const filteredTickets = allTickets.filter(function (ticket) {
    const ticketNumber = (ticket.ticketNumber || "").toLowerCase();

    const customer = (ticket.fullName || "").toLowerCase();

    return ticketNumber.includes(searchText) || customer.includes(searchText);
  });

  filteredTickets.sort(function (a, b) {
    if (a.status === "awaiting" && b.status !== "awaiting") {
      return -1;
    }

    if (a.status !== "awaiting" && b.status === "awaiting") {
      return 1;
    }

    return (a.groupNumber || 0) - (b.groupNumber || 0);
  });

  if (filteredTickets.length === 0) {
    ticketsList.innerHTML = "<p>No customer tickets found.</p>";

    return;
  }

  filteredTickets.forEach(function (ticket) {
    const card = document.createElement("div");
    card.className = "ticket-card";

    const heading = document.createElement("h3");
    heading.textContent = "Ticket: " + ticket.ticketNumber;

    const name = document.createElement("p");
    name.textContent = "Customer: " + ticket.fullName;

    const group = document.createElement("p");
    group.textContent = "Group: " + ticket.groupNumber;

    const status = document.createElement("p");
    status.textContent = "Status: " + ticket.status;

    card.appendChild(heading);
    card.appendChild(name);
    card.appendChild(group);
    card.appendChild(status);

    if (ticket.status === "awaiting") {
      const serveButton = document.createElement("button");

      serveButton.textContent = "Mark as Served";

      serveButton.addEventListener("click", function () {
        markTicketAsServed(ticket);
      });

      card.appendChild(serveButton);
    }

    ticketsList.appendChild(card);
  });
}

// =====================================
// MARK TICKET AS SERVED
// =====================================

async function markTicketAsServed(ticket) {
  const confirmServe = confirm(
    "Mark ticket " + ticket.ticketNumber + " as served?",
  );

  if (!confirmServe) return;

  try {
    await updateDoc(ticket.ref, {
      status: "served",
      servedBy: currentStaff.staffId,
      servedAt: serverTimestamp(),
    });

    alert("Customer marked as served successfully.");
  } catch (error) {
    console.error("Serve ticket error:", error);

    alert("Could not update ticket: " + error.message);
  }
}

// =====================================
// START QR SCANNER
// =====================================

async function startQRScanner() {
  try {
    if (typeof Html5Qrcode === "undefined") {
      scanMessage.textContent =
        "QR scanner library could not load. Refresh the page and try again.";

      return;
    }

    if (pendingScannedTicket) {
      scanMessage.textContent =
        "Please mark the displayed ticket as served before scanning another ticket.";

      return;
    }

    if (scannerRunning) return;

    if (!qrScanner) {
      qrScanner = new Html5Qrcode("qr-reader");
    }

    scanMessage.textContent = "Starting camera...";

    await qrScanner.start(
      { facingMode: "environment" },

      {
        fps: 10,
        qrbox: {
          width: 250,
          height: 250,
        },
      },

      async function (decodedText) {
        if (isProcessingScan) return;

        isProcessingScan = true;

        try {
          await stopQRScanner();

          await processScannedTicket(decodedText);
        } catch (error) {
          console.error("QR scan error:", error);

          scanMessage.textContent =
            "Could not process QR code: " + error.message;
        } finally {
          isProcessingScan = false;
        }
      },

      function () {
        // Ignore normal camera scanning errors.
      },
    );

    scannerRunning = true;

    startScannerBtn.hidden = true;
    stopScannerBtn.hidden = false;

    scanMessage.textContent =
      "Camera active. Point it at the customer's QR code.";
  } catch (error) {
    console.error("Scanner start error:", error);

    scanMessage.textContent = "Could not start camera: " + error.message;
  }
}

// =====================================
// STOP QR SCANNER
// =====================================

async function stopQRScanner() {
  if (qrScanner && scannerRunning) {
    await qrScanner.stop();

    scannerRunning = false;
  }

  startScannerBtn.hidden = false;
  stopScannerBtn.hidden = true;
}

// =====================================
// PROCESS SCANNED TICKET
// =====================================


async function processScannedTicket(decodedText) {
  try {
    scanMessage.textContent = "Checking ticket...";

    scannedTicketDetails.hidden = true;
    pendingScannedTicket = null;

    let qrData;

    try {
      qrData = JSON.parse(decodedText);
    } catch (error) {
      scanMessage.textContent =
        "Invalid QR code. This is not a valid QLess ticket.";
      return;
    }

    if (qrData.type !== "QLessTicket") {
      scanMessage.textContent = "This QR code does not belong to QLess.";
      return;
    }

    if (
      !qrData.ticketId ||
      !qrData.ticketNumber ||
      !qrData.sellerId ||
      !qrData.promotionId ||
      !qrData.branchId
    ) {
      scanMessage.textContent = "Invalid ticket information.";
      return;
    }

    if (
      qrData.sellerId !== currentStaff.sellerId ||
      qrData.branchId !== currentStaff.branchId
    ) {
      scanMessage.textContent =
        "Ticket rejected. This ticket does not belong to your assigned branch.";
      return;
    }

    const ticketRef = doc(
      db,
      "sellers",
      qrData.sellerId,
      "promotions",
      qrData.promotionId,
      "tickets",
      qrData.ticketId,
    );

    // VALIDATE THE TICKET WITHOUT UPDATING IT

    const result = await runTransaction(db, async function (transaction) {
      const ticketSnap = await transaction.get(ticketRef);

      if (!ticketSnap.exists()) {
        throw new Error("Ticket not found in Firebase.");
      }

      const ticket = ticketSnap.data();

      if (
        ticket.sellerId !== currentStaff.sellerId ||
        ticket.promotionId !== qrData.promotionId ||
        ticket.branchId !== currentStaff.branchId ||
        ticket.ticketNumber !== qrData.ticketNumber
      ) {
        throw new Error("Ticket information does not match Firebase records.");
      }

      if (ticket.status === "served") {
        throw new Error("This ticket has already been served.");
      }

      if (ticket.status !== "awaiting") {
        throw new Error("This ticket is not currently awaiting service.");
      }

      return {
        ticketNumber: ticket.ticketNumber,
        customerName: ticket.fullName,
      };
    });

    // SAVE THE TICKET FOR STAFF CONFIRMATION

    pendingScannedTicket = {
      ref: ticketRef,
      ticketNumber: result.ticketNumber,
      customerName: result.customerName,
      sellerId: qrData.sellerId,
      promotionId: qrData.promotionId,
      branchId: qrData.branchId,
    };

    scannedCustomerName.textContent = result.customerName;
    scannedTicketNumber.textContent = result.ticketNumber;

    scannedTicketDetails.hidden = false;

    scanMessage.textContent =
      "Ticket verified. Review the details and press Mark as Served when the customer has been served.";
  } catch (error) {
    console.error("Ticket validation error:", error);

    scanMessage.textContent = "Ticket rejected: " + error.message;
  }
}

// MARK A SCANNED TICKET AS SERVED AFTER STAFF CONFIRMATION

async function confirmScannedTicketAsServed() {
  if (!pendingScannedTicket) {
    scanMessage.textContent = "Please scan a valid ticket first.";
    return;
  }

  const ticket = pendingScannedTicket;

  confirmScannedTicketBtn.disabled = true;
  confirmScannedTicketBtn.textContent = "Processing...";

  try {
    await runTransaction(db, async function (transaction) {
      const ticketSnap = await transaction.get(ticket.ref);

      if (!ticketSnap.exists()) {
        throw new Error("Ticket not found in Firebase.");
      }

      const currentTicket = ticketSnap.data();

      if (
        currentTicket.sellerId !== currentStaff.sellerId ||
        currentTicket.promotionId !== ticket.promotionId ||
        currentTicket.branchId !== currentStaff.branchId ||
        currentTicket.ticketNumber !== ticket.ticketNumber
      ) {
        throw new Error("Ticket information no longer matches.");
      }

      if (currentTicket.status === "served") {
        throw new Error("This ticket has already been served.");
      }

      if (currentTicket.status !== "awaiting") {
        throw new Error("This ticket is no longer awaiting service.");
      }

      // THE STATUS CHANGES ONLY AFTER THE BUTTON IS PRESSED

      transaction.update(ticket.ref, {
        status: "served",
        servedBy: currentStaff.staffId,
        servedAt: serverTimestamp(),
      });
    });

    scanMessage.textContent =
      "SUCCESS! Ticket " +
      ticket.ticketNumber +
      " for " +
      ticket.customerName +
      " has been marked as served.";

    pendingScannedTicket = null;
    scannedTicketDetails.hidden = true;
  } catch (error) {
    console.error("Ticket service confirmation error:", error);

    scanMessage.textContent =
      "Could not mark ticket as served: " + error.message;
  } finally {
    confirmScannedTicketBtn.disabled = false;
    confirmScannedTicketBtn.textContent = "Mark as Served";
  }
}

// =====================================
// SCANNER BUTTONS
// =====================================

startScannerBtn.addEventListener("click", startQRScanner);
confirmScannedTicketBtn.addEventListener(
  "click",
  confirmScannedTicketAsServed,
);

stopScannerBtn.addEventListener("click", async function () {
  try {
    await stopQRScanner();

    scanMessage.textContent = "Scanner stopped.";
  } catch (error) {
    console.error("Scanner stop error:", error);
  }
});

// =====================================
// SEARCH TICKETS
// =====================================

ticketSearch.addEventListener("input", displayTickets);

// =====================================
// SIGN OUT
// =====================================

logoutBtn.addEventListener("click", async function () {
  try {
    if (unsubscribeTickets) {
      unsubscribeTickets();
    }

    await stopQRScanner();

    await signOut(auth);

    window.location.href = "staff-login.html";
  } catch (error) {
    console.error("Sign out error:", error);

    alert("Could not sign out: " + error.message);
  }
});
