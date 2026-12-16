import { auth, db } from "./firebase.js";

import {
  onAuthStateChanged,
  signOut,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  doc,
  getDoc,
  getDocs,
  collection,
  collectionGroup,
  query,
  where,
  onSnapshot,
  serverTimestamp,
  runTransaction,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

// =====================================
// HTML ELEMENTS
// =====================================
const branchSelector = document.getElementById("branchSelector");
const promotionSelector = document.getElementById("promotionSelector");
const branchSelectionMessage = document.getElementById(
  "branchSelectionMessage",
);
const staffName = document.getElementById("staffName");
const branchName = document.getElementById("branchName");
const waitingCount = document.getElementById("waitingCount");
const servedCount = document.getElementById("servedCount");
const ticketsList = document.getElementById("ticketsList");
const loadingMessage = document.getElementById("loadingMessage");
const errorMessage = document.getElementById("errorMessage");
const ticketSearch = document.getElementById("ticketSearch");
const logoutBtn = document.getElementById("logoutBtn");

const startScannerBtn = document.getElementById("startScannerBtn");
const stopScannerBtn = document.getElementById("stopScannerBtn");
const scanMessage = document.getElementById("scanMessage");

const scannedTicketDetails = document.getElementById("scannedTicketDetails");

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

let selectedBranchId = null;
let selectedPromotionId = null;
let selectedBranchAssignments = [];
let ticketUnsubscribers = [];
let assignmentTicketMaps = new Map();

let qrScanner = null;
let scannerRunning = false;
let isProcessingScan = false;
let pendingScannedTicket = null;

// =====================================
// ASSIGNMENT HELPERS
// =====================================

// Assignment document ID:
// promotionId_branchId

function getAssignmentId(promotionId, branchId) {
  return `${promotionId}_${branchId}`;
}

function getAssignmentReference(staffId, promotionId, branchId) {
  const assignmentId = getAssignmentId(promotionId, branchId);

  return doc(db, "staffProfiles", staffId, "assignments", assignmentId);
}

function hasActiveAssignment(assignments, sellerId, promotionId, branchId) {
  return assignments.some(function (assignment) {
    return (
      assignment.active === true &&
      assignment.sellerId === sellerId &&
      assignment.promotionId === promotionId &&
      assignment.branchId === branchId
    );
  });
}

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

    const profile = staffSnap.data();

    // Inactive staff cannot use the dashboard.
    // Missing status is temporarily accepted for
    // compatibility with older staff profiles.

    if (profile.status && profile.status !== "active") {
      alert("Your staff account is inactive. Please contact your seller.");

      await signOut(auth);
      window.location.href = "staff-login.html";
      return;
    }

    currentStaff = {
      ...profile,
      staffId: user.uid,
      assignments: [],
    };

    staffName.textContent = currentStaff.staffName || "Staff";

    await loadStaffAssignments();
  } catch (error) {
    console.error("Staff verification error:", error);

    errorMessage.hidden = false;
    errorMessage.textContent =
      "Could not verify your staff account: " + error.message;

    loadingMessage.hidden = true;
  }
});

// =====================================
// LOAD STAFF ASSIGNMENTS
// =====================================

async function loadStaffAssignments() {
  loadingMessage.hidden = false;
  loadingMessage.textContent =
    "Loading your assigned promotions and branches...";

  const assignmentsRef = collection(
    db,
    "staffProfiles",
    currentStaff.staffId,
    "assignments",
  );

  const snapshot = await getDocs(assignmentsRef);
  console.log("Staff profile:", currentStaff);
  console.log("Assignments found:", snapshot.size);

  snapshot.docs.forEach(function (assignmentDoc) {
    const data = assignmentDoc.data();

    console.log(
      "ASSIGNMENT DETAILS:\n" +
        JSON.stringify(
          {
            documentId: assignmentDoc.id,
            active: data.active,
            sellerId: data.sellerId,
            promotionId: data.promotionId,
            branchId: data.branchId,
            staffSellerId: currentStaff.sellerId,
            sellerMatches: data.sellerId === currentStaff.sellerId,
          },
          null,
          2,
        ),
    );
  });

  console.log("SELLER ID FROM STAFF PROFILE:", currentStaff.sellerId);
  currentStaff.assignments = snapshot.docs
    .map(function (assignmentDoc) {
      return {
        id: assignmentDoc.id,
        ...assignmentDoc.data(),
      };
    })
    .filter(function (assignment) {
      return (
        assignment.active === true &&
        assignment.sellerId === currentStaff.sellerId &&
        typeof assignment.promotionId === "string" &&
        typeof assignment.branchId === "string"
      );
    });

  if (currentStaff.assignments.length === 0) {
    branchName.textContent = "No active assignments";

    branchSelector.replaceChildren();
    branchSelector.add(new Option("No assigned branches", ""));
    branchSelector.disabled = true;

    promotionSelector.replaceChildren();
    promotionSelector.add(new Option("No assigned promotions", ""));
    promotionSelector.disabled = true;

    loadingMessage.hidden = true;

    ticketsList.innerHTML =
      "<p>You have not been assigned to any active promotion and branch.</p>";

    waitingCount.textContent = "0";
    servedCount.textContent = "0";

    return;
  }

  // Load the actual branch and promotion names.
  await Promise.all(
    currentStaff.assignments.map(async function (assignment) {
      const promotionRef = doc(
        db,
        "sellers",
        assignment.sellerId,
        "promotions",
        assignment.promotionId,
      );

      const branchRef = doc(
        db,
        "sellers",
        assignment.sellerId,
        "branches",
        assignment.branchId,
      );

      const [promotionSnap, branchSnap] = await Promise.all([
        getDoc(promotionRef),
        getDoc(branchRef),
      ]);

      console.log("PROMOTION CHECK:", {
        promotionId: assignment.promotionId,
        exists: promotionSnap.exists(),
        data: promotionSnap.exists() ? promotionSnap.data() : null,
      });

      console.log("BRANCH CHECK:", {
        branchId: assignment.branchId,
        exists: branchSnap.exists(),
        data: branchSnap.exists() ? branchSnap.data() : null,
      });

      const promotion = promotionSnap.exists() ? promotionSnap.data() : {};

      const branch = branchSnap.exists() ? branchSnap.data() : {};

      assignment.promotionName =
        promotion.promotionName ||
        promotion.name ||
        promotion.promoID ||
        assignment.promotionId;

      assignment.branchName =
        branch.branchName || branch.name || assignment.branchId;
    }),
  );

  // Build a unique list of branches.
  const uniqueBranches = new Map();

  currentStaff.assignments.forEach(function (assignment) {
    if (!uniqueBranches.has(assignment.branchId)) {
      uniqueBranches.set(assignment.branchId, assignment.branchName);
    }
  });

  branchSelector.replaceChildren();

  uniqueBranches.forEach(function (name, id) {
    branchSelector.add(new Option(name, id));
  });

  branchSelector.disabled = false;

  // Automatically select the first branch.
  await selectWorkingBranch(branchSelector.value);
}

// =====================================
// SELECT WORKING BRANCH
// =====================================

async function selectWorkingBranch(branchId) {
  if (!branchId) return;

  const branchAssignments = currentStaff.assignments.filter(
    function (assignment) {
      return assignment.branchId === branchId;
    },
  );

  if (branchAssignments.length === 0) {
    branchSelectionMessage.textContent = "You are not assigned to this branch.";
    return;
  }

  // Stop the camera before switching.
  if (scannerRunning) {
    await stopQRScanner();
  }

  // Clear the previous selection and queue.
  stopTicketListeners();

  assignmentTicketMaps.clear();
  allTickets = [];

  pendingScannedTicket = null;
  scannedTicketDetails.hidden = true;

  selectedBranchId = branchId;
  selectedPromotionId = null;
  selectedBranchAssignments = [];

  const branchLabel = branchAssignments[0].branchName;

  branchName.textContent = branchLabel;

  waitingCount.textContent = "0";
  servedCount.textContent = "0";

  ticketsList.innerHTML = "";

  // Show only promotions assigned to this branch.
  const uniquePromotions = new Map();

  branchAssignments.forEach(function (assignment) {
    if (!uniquePromotions.has(assignment.promotionId)) {
      uniquePromotions.set(assignment.promotionId, assignment.promotionName);
    }
  });

  promotionSelector.replaceChildren();

  uniquePromotions.forEach(function (name, id) {
    promotionSelector.add(new Option(name, id));
  });

  promotionSelector.disabled = false;

  branchSelectionMessage.textContent =
    "Choose the promotion you are handling at " + branchLabel + ".";

  // Automatically select the first available promotion.
  await selectWorkingPromotion(promotionSelector.value);
}

// =====================================
// SELECT WORKING PROMOTION
// =====================================

async function selectWorkingPromotion(promotionId) {
  if (!selectedBranchId || !promotionId) return;

  const assignment = currentStaff.assignments.find(function (item) {
    return (
      item.active === true &&
      item.branchId === selectedBranchId &&
      item.promotionId === promotionId &&
      item.sellerId === currentStaff.sellerId
    );
  });

  if (!assignment) {
    branchSelectionMessage.textContent =
      "You are not assigned to this promotion at this branch.";
    return;
  }

  // Stop the camera before changing promotions.
  if (scannerRunning) {
    await stopQRScanner();
  }

  // Stop the old promotion's ticket listener.
  stopTicketListeners();

  assignmentTicketMaps.clear();
  allTickets = [];

  pendingScannedTicket = null;
  scannedTicketDetails.hidden = true;

  selectedPromotionId = promotionId;

  // Only this exact branch-and-promotion assignment is active.
  selectedBranchAssignments = [assignment];

  branchName.textContent =
    assignment.branchName + " — " + assignment.promotionName;

  branchSelectionMessage.textContent =
    "Now operating at " +
    assignment.branchName +
    " for " +
    assignment.promotionName +
    ".";

  waitingCount.textContent = "0";
  servedCount.textContent = "0";

  ticketsList.innerHTML = "";

  loadingMessage.hidden = false;
  loadingMessage.textContent =
    "Loading tickets for " + assignment.promotionName + "...";

  errorMessage.hidden = true;

  loadAssignedTickets();
}


// =====================================
// LOAD TICKETS FOR EACH ASSIGNMENT
// =====================================

function loadAssignedTickets() {
  stopTicketListeners();

  assignmentTicketMaps.clear();
  allTickets = [];

  loadingMessage.hidden = false;
  loadingMessage.textContent = "Loading customer queue...";

  errorMessage.hidden = true;

  const completedInitialLoads = new Set();
  const totalAssignments = selectedBranchAssignments.length;

  selectedBranchAssignments.forEach(function (assignment) {
    const assignmentKey = `${assignment.promotionId}_${assignment.branchId}`;

    const ticketsQuery = query(
      collectionGroup(db, "tickets"),
      where("sellerId", "==", assignment.sellerId),
      where("promotionId", "==", assignment.promotionId),
      where("branchId", "==", assignment.branchId),
    );

    const unsubscribe = onSnapshot(
      ticketsQuery,

      function (snapshot) {
        const assignmentTickets = new Map();

        snapshot.docs.forEach(function (ticketDoc) {
          assignmentTickets.set(ticketDoc.ref.path, {
            id: ticketDoc.id,
            ref: ticketDoc.ref,
            ...ticketDoc.data(),
          });
        });

        assignmentTicketMaps.set(assignmentKey, assignmentTickets);

        completedInitialLoads.add(assignmentKey);

        refreshCombinedTicketList();

        if (completedInitialLoads.size >= totalAssignments) {
          loadingMessage.hidden = true;
        }
      },

      function (error) {
        console.error("Ticket loading error:", error);

        loadingMessage.hidden = true;
        errorMessage.hidden = false;

        errorMessage.textContent =
          "Could not load tickets for " +
          (assignment.promotionName || assignment.promotionId) +
          ": " +
          error.message;
      },
    );

    ticketUnsubscribers.push(unsubscribe);
  });
}

// =====================================
// STOP TICKET LISTENERS
// =====================================

function stopTicketListeners() {
  ticketUnsubscribers.forEach(function (unsubscribe) {
    unsubscribe();
  });

  ticketUnsubscribers = [];
}

// =====================================
// COMBINE TICKETS FROM ALL ASSIGNMENTS
// =====================================

function refreshCombinedTicketList() {
  const combinedTickets = new Map();

  assignmentTicketMaps.forEach(function (ticketMap) {
    ticketMap.forEach(function (ticket, path) {
      combinedTickets.set(path, ticket);
    });
  });

  allTickets = Array.from(combinedTickets.values());

  waitingCount.textContent = allTickets.filter(
    (ticket) => ticket.status === "awaiting",
  ).length;

  servedCount.textContent = allTickets.filter(
    (ticket) => ticket.status === "served",
  ).length;

  displayTickets();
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
    name.textContent = "Customer: " + (ticket.fullName || "Unknown");

    const group = document.createElement("p");
    group.textContent = "Group: " + (ticket.groupNumber ?? "N/A");

    const promotion = document.createElement("p");
    promotion.textContent =
      "Promotion: " + (ticket.promotionName || ticket.promotionId);

    const status = document.createElement("p");
    status.textContent = "Status: " + ticket.status;

    card.appendChild(heading);
    card.appendChild(name);
    card.appendChild(group);
    card.appendChild(promotion);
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
// VALIDATE STAFF AND ASSIGNMENT
// =====================================

async function validateStaffAssignment(
  transaction,
  sellerId,
  promotionId,
  branchId,
  ticketRef,
) {
  const staffRef = doc(db, "staffProfiles", currentStaff.staffId);

  const assignmentRef = getAssignmentReference(
    currentStaff.staffId,
    promotionId,
    branchId,
  );

  // Complete all transaction reads before writing.

  const staffSnap = await transaction.get(staffRef);

  const assignmentSnap = await transaction.get(assignmentRef);

  const ticketSnap = await transaction.get(ticketRef);
  if (branchId !== selectedBranchId || promotionId !== selectedPromotionId) {
    throw new Error(
      "Your selected branch or promotion has changed. Please select the correct assignment.",
    );
  }

  if (branchId !== selectedBranchId) {
    throw new Error(
      "You have switched branches. Please select a ticket from your current branch.",
    );
  }

  if (!staffSnap.exists()) {
    throw new Error("Staff account no longer exists.");
  }

  const profile = staffSnap.data();

  if (
    profile.role !== "staff" ||
    profile.sellerId !== sellerId ||
    profile.status === "inactive"
  ) {
    throw new Error(
      "Your staff account is not authorised to perform this action.",
    );
  }

  if (!assignmentSnap.exists()) {
    throw new Error("You are not assigned to this promotion and branch.");
  }

  const assignment = assignmentSnap.data();

  if (
    assignment.active !== true ||
    assignment.sellerId !== sellerId ||
    assignment.promotionId !== promotionId ||
    assignment.branchId !== branchId
  ) {
    throw new Error(
      "This promotion and branch assignment is inactive or invalid.",
    );
  }

  if (!ticketSnap.exists()) {
    throw new Error("Ticket not found in Firebase.");
  }

  return {
    profile,
    assignment,
    ticket: ticketSnap.data(),
  };
}

// =====================================
// MARK TICKET AS SERVED FROM THE QUEUE
// =====================================

async function markTicketAsServed(ticket) {
  const confirmServe = confirm(
    "Mark ticket " + ticket.ticketNumber + " as served?",
  );

  if (!confirmServe) return;

  try {
    await runTransaction(db, async function (transaction) {
      const result = await validateStaffAssignment(
        transaction,
        ticket.sellerId,
        ticket.promotionId,
        ticket.branchId,
        ticket.ref,
      );

      const currentTicket = result.ticket;

      if (
        currentTicket.sellerId !== ticket.sellerId ||
        currentTicket.promotionId !== ticket.promotionId ||
        currentTicket.branchId !== ticket.branchId ||
        currentTicket.ticketNumber !== ticket.ticketNumber
      ) {
        throw new Error("Ticket information no longer matches.");
      }

      if (currentTicket.status === "served") {
        throw new Error("This ticket has already been served.");
      }

      if (currentTicket.status !== "awaiting") {
        throw new Error("This ticket is not awaiting service.");
      }

      transaction.update(ticket.ref, {
        status: "served",
        servedBy: currentStaff.staffId,
        servedAt: serverTimestamp(),
      });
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

    if (currentStaff.assignments.length === 0) {
      scanMessage.textContent =
        "You do not have an active promotion and branch assignment.";

      return;
    }

    if (pendingScannedTicket) {
      scanMessage.textContent =
        "Please finish the displayed ticket before scanning another ticket.";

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

    if (qrData.sellerId !== currentStaff.sellerId) {
      scanMessage.textContent =
        "Ticket rejected. This ticket belongs to another seller.";

      return;
    }

    if (qrData.branchId !== selectedBranchId) {
      scanMessage.textContent =
        "Ticket rejected. This ticket belongs to another branch.";

      return;
    }

    if (qrData.promotionId !== selectedPromotionId) {
      scanMessage.textContent =
        "Ticket rejected. This ticket belongs to another promotion.";

      return;
    }

    if (
      !hasActiveAssignment(
        selectedBranchAssignments,
        qrData.sellerId,
        qrData.promotionId,
        qrData.branchId,
      )
    ) {
      scanMessage.textContent =
        "Ticket rejected. You do not have an active assignment for this ticket.";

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

    const result = await runTransaction(db, async function (transaction) {
      const validation = await validateStaffAssignment(
        transaction,
        qrData.sellerId,
        qrData.promotionId,
        qrData.branchId,
        ticketRef,
      );

      const ticket = validation.ticket;

      if (
        ticket.sellerId !== qrData.sellerId ||
        ticket.promotionId !== qrData.promotionId ||
        ticket.branchId !== qrData.branchId ||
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

    pendingScannedTicket = {
      ref: ticketRef,
      ticketNumber: result.ticketNumber,
      customerName: result.customerName,
      sellerId: qrData.sellerId,
      promotionId: qrData.promotionId,
      branchId: qrData.branchId,
    };

    scannedCustomerName.textContent = result.customerName || "Unknown";

    scannedTicketNumber.textContent = result.ticketNumber;

    scannedTicketDetails.hidden = false;

    scanMessage.textContent =
      "Ticket verified. Review the details and press Mark as Served when the customer has been served.";
  } catch (error) {
    console.error("Ticket validation error:", error);

    scanMessage.textContent = "Ticket rejected: " + error.message;
  }
}

// =====================================
// CONFIRM SCANNED TICKET AS SERVED
// =====================================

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
      const result = await validateStaffAssignment(
        transaction,
        ticket.sellerId,
        ticket.promotionId,
        ticket.branchId,
        ticket.ref,
      );

      const currentTicket = result.ticket;

      if (
        currentTicket.sellerId !== ticket.sellerId ||
        currentTicket.promotionId !== ticket.promotionId ||
        currentTicket.branchId !== ticket.branchId ||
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

confirmScannedTicketBtn.addEventListener("click", confirmScannedTicketAsServed);

stopScannerBtn.addEventListener("click", async function () {
  try {
    await stopQRScanner();

    scanMessage.textContent = "Scanner stopped.";
  } catch (error) {
    console.error("Scanner stop error:", error);
  }
});

branchSelector.addEventListener("change", async function () {
  try {
    await selectWorkingBranch(branchSelector.value);
  } catch (error) {
    console.error("Branch selection error:", error);
    branchSelectionMessage.textContent =
      "Could not switch branch: " + error.message;
  }
});

promotionSelector.addEventListener("change", async function () {
  try {
    await selectWorkingPromotion(promotionSelector.value);
  } catch (error) {
    console.error("Promotion selection error:", error);
    branchSelectionMessage.textContent =
      "Could not switch promotion: " + error.message;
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
    stopTicketListeners();

    await stopQRScanner();

    await signOut(auth);

    window.location.href = "staff-login.html";
  } catch (error) {
    console.error("Sign out error:", error);

    alert("Could not sign out: " + error.message);
  }
});
