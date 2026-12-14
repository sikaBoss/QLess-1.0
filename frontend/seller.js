// ==========================================
// QLESS - SELLER DASHBOARD
// ==========================================

import { auth, db } from "./firebase.js";

import {
  onAuthStateChanged,
  signOut,
  EmailAuthProvider,
  reauthenticateWithCredential,
  updatePassword,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  doc,
  getDoc,
  collection,
  addDoc,
  getDocs,
  updateDoc,
  deleteDoc,
  serverTimestamp,
  query,
  where,
  orderBy,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

let registrationsChartInstance = null;
let registrationAnalyticsChartInstance = null;
let branchAnalyticsChartInstance = null;
let groupAnalyticsChartInstance = null;
// ==========================================
// SHARED REGISTRATION TIME INTERVAL
// ==========================================

let registrationTimeInterval = "hours";

let redrawRegistrationsChart = null;
let redrawAnalyticsRegistrationChart = null;

// Group registrations by the selected time interval.
function groupRegistrationsByInterval(
  registrations,
  interval,
  registrationStart,
) {
  const startDate = registrationStart ? new Date(registrationStart) : null;

  if (!startDate || isNaN(startDate.getTime())) {
    return {
      labels: [],
      counts: [],
      axisTitle: "Registration Time",
    };
  }

  // Sort registrations by their actual timestamps.
  const validRegistrations = registrations
    .map((registration) => {
      if (!registration.registeredAt) return null;

      const date = registration.registeredAt.toDate
        ? registration.registeredAt.toDate()
        : new Date(registration.registeredAt);

      return isNaN(date.getTime()) ? null : date;
    })
    .filter((date) => date && date >= startDate)
    .sort((a, b) => a - b);

  // Find the latest registration.
  const lastRegistration =
    validRegistrations.length > 0
      ? validRegistrations[validRegistrations.length - 1]
      : startDate;

  const buckets = [];

  let current = new Date(startDate);

  // Create every interval from the scheduled opening time.
  while (current <= lastRegistration) {
    const next = new Date(current);

    if (interval === "minutes") {
      next.setMinutes(next.getMinutes() + 1);
    } else if (interval === "hours") {
      next.setHours(next.getHours() + 1);
    } else {
      next.setDate(next.getDate() + 1);
    }

    const count = validRegistrations.filter(
      (registration) => registration >= current && registration < next,
    ).length;

    buckets.push({
      date: new Date(current),
      count,
    });

    current = next;
  }

  const multipleDates =
    new Set(buckets.map((bucket) => bucket.date.toDateString())).size > 1;

  const labels = buckets.map((bucket) => {
    const date = bucket.date;

    const day = String(date.getDate()).padStart(2, "0");
    const month = String(date.getMonth() + 1).padStart(2, "0");
    const year = date.getFullYear();

    const hours = String(date.getHours()).padStart(2, "0");
    const minutes = String(date.getMinutes()).padStart(2, "0");

    if (interval === "days") {
      return `${day}/${month}/${year}`;
    }

    const time = `${hours}:${minutes}`;

    return multipleDates ? `${day}/${month} ${time}` : time;
  });

  const intervalNames = {
    minutes: "Minute",
    hours: "Hour",
    days: "Day",
  };

  return {
    labels,
    counts: buckets.map((bucket) => bucket.count),
    axisTitle: `Registration (${intervalNames[interval]})`,
  };
}
// Keep both selectors and charts synchronized.
function setRegistrationInterval(interval) {
  registrationTimeInterval = interval;

  const registrationsSelector = document.getElementById(
    "registrationInterval",
  );

  const analyticsSelector = document.getElementById(
    "analyticsRegistrationInterval",
  );

  if (registrationsSelector) {
    registrationsSelector.value = interval;
  }

  if (analyticsSelector) {
    analyticsSelector.value = interval;
  }

  if (redrawRegistrationsChart) {
    redrawRegistrationsChart();
  }

  if (redrawAnalyticsRegistrationChart) {
    redrawAnalyticsRegistrationChart();
  }
}

// ==========================================
// DASHBOARD NOTIFICATION MESSAGE
// ==========================================

function showDashboardMessage(message, type = "success") {
  const messageBox = document.getElementById("dashboardMessage");

  if (!messageBox) {
    console.error(message);
    return;
  }

  messageBox.textContent = message;
  messageBox.hidden = false;

  messageBox.style.padding = "12px 16px";
  messageBox.style.marginBottom = "15px";
  messageBox.style.borderRadius = "8px";
  messageBox.style.fontWeight = "500";

  if (type === "success") {
    messageBox.style.background = "#e8f5e9";
    messageBox.style.color = "#2e7d32";
    messageBox.style.border = "1px solid #a5d6a7";
  } else {
    messageBox.style.background = "#ffebee";
    messageBox.style.color = "#c62828";
    messageBox.style.border = "1px solid #ef9a9a";
  }
}

// ==========================================
// SELLER AUTHENTICATION
// ==========================================

onAuthStateChanged(auth, async function (user) {
  if (!user) {
    window.location.href = "seller-login.html";
    return;
  }

  try {
    const sellerRef = doc(db, "sellers", user.uid);
    const sellerSnap = await getDoc(sellerRef);

    if (!sellerSnap.exists() || sellerSnap.data().role !== "seller") {
      showDashboardMessage("Access denied. Seller account not found.", "error");

      await signOut(auth);

      window.location.href = "seller-login.html";

      return;
    }

    const seller = sellerSnap.data();

    console.log("Seller verified:", seller.fullName);

    // ==========================================
    // SETTINGS - LOAD SELLER PROFILE
    // ==========================================

    const sellerBusinessName = document.getElementById("sellerBusinessName");
    const sellerFullName = document.getElementById("sellerFullName");
    const sellerPhone = document.getElementById("sellerPhone");
    const sellerEmail = document.getElementById("sellerEmail");

    const settingsAccountEmail = document.getElementById(
      "settingsAccountEmail",
    );
    const profileMessage = document.getElementById("profileMessage");

    const sellerProfileForm = document.getElementById("sellerProfileForm");

    // Load existing seller information

    sellerBusinessName.value = seller.businessName || "";
    sellerFullName.value = seller.fullName || "";
    sellerPhone.value = seller.phoneNumber || "";

    sellerEmail.value = user.email || "";
    settingsAccountEmail.textContent = user.email || "No email available";

    // ==========================================
    // SETTINGS - CHANGE PASSWORD
    // ==========================================

    const changePasswordForm = document.getElementById("changePasswordForm");

    const passwordMessage = document.getElementById("passwordMessage");

    changePasswordForm.addEventListener("submit", async function (e) {
      e.preventDefault();

      const currentPassword = document.getElementById("currentPassword").value;

      const newPassword = document.getElementById("newPassword").value;

      const confirmPassword = document.getElementById("confirmPassword").value;

      if (newPassword !== confirmPassword) {
        passwordMessage.textContent = "New passwords do not match.";

        return;
      }

      if (newPassword.length < 6) {
        passwordMessage.textContent =
          "Password must contain at least 6 characters.";

        return;
      }

      try {
        passwordMessage.textContent = "Updating password...";

        const credential = EmailAuthProvider.credential(
          user.email,
          currentPassword,
        );

        await reauthenticateWithCredential(user, credential);

        await updatePassword(user, newPassword);

        passwordMessage.textContent = "Password changed successfully!";

        changePasswordForm.reset();
      } catch (error) {
        console.error("Password change error:", error);

        if (
          error.code === "auth/invalid-credential" ||
          error.code === "auth/wrong-password" ||
          error.code === "auth/invalid-login-credentials"
        ) {
          passwordMessage.textContent = "Your current password is incorrect.";
        } else if (error.code === "auth/weak-password") {
          passwordMessage.textContent = "Please choose a stronger password.";
        } else {
          passwordMessage.textContent =
            "Unable to change password. Please try again.";
        }
      }
    });

    // ==========================================
    // SAVE SELLER PROFILE
    // ==========================================

    sellerProfileForm.addEventListener("submit", async function (e) {
      e.preventDefault();

      const businessName = sellerBusinessName.value.trim();
      const fullName = sellerFullName.value.trim();
      const phoneNumber = sellerPhone.value.trim();

      if (!businessName || !fullName) {
        profileMessage.textContent = "Please complete all required fields.";
        return;
      }

      try {
        await updateDoc(sellerRef, {
          businessName: businessName,
          fullName: fullName,
          phoneNumber: phoneNumber,
        });

        profileMessage.textContent = "Profile updated successfully!";
      } catch (error) {
        console.error("Profile update error:", error);

        profileMessage.textContent =
          "Unable to update profile. Please try again.";
      }
    });

    // ==========================================
    // BREAK SETTINGS
    // ==========================================

    const includeBreak = document.getElementById("includeBreak");

    const breakDurationGroup = document.getElementById("breakDurationGroup");

    const breakDurationInput = document.getElementById("breakDuration");

    const breakFrequency = document.getElementById("breakFrequency");

    const groupsBeforeBreakGroup = document.getElementById(
      "groupsBeforeBreakGroup",
    );

    const groupsBeforeBreakInput = document.getElementById("groupsBeforeBreak");

    // ==========================================
    // ANALYTICS ELEMENTS
    // ==========================================

    const analyticsPromotionFilter = document.getElementById(
      "analyticsPromotionFilter",
    );

    const analyticsBranchFilter = document.getElementById(
      "analyticsBranchFilter",
    );

    const analyticsTotalRegistrations = document.getElementById(
      "analyticsTotalRegistrations",
    );

    const analyticsServed = document.getElementById("analyticsServed");

    const analyticsAwaiting = document.getElementById("analyticsAwaiting");

    const analyticsActivePromotions = document.getElementById(
      "analyticsActivePromotions",
    );

    const registrationAnalytics = document.getElementById(
      "registrationAnalytics",
    );

    const branchAnalytics = document.getElementById("branchAnalytics");

    const groupAnalytics = document.getElementById("groupAnalytics");

    // SHOW OR HIDE BREAK SETTINGS

    includeBreak.addEventListener("change", function () {
      if (includeBreak.checked) {
        breakDurationGroup.hidden = false;
        breakDurationInput.required = true;

        updateBreakFrequency();
      } else {
        breakDurationGroup.hidden = true;
        breakDurationInput.required = false;

        groupsBeforeBreakGroup.hidden = true;
        groupsBeforeBreakInput.required = false;
      }
    });

    // SHOW GROUP COUNT WHEN NEEDED

    function updateBreakFrequency() {
      if (includeBreak.checked && breakFrequency.value === "afterGroups") {
        groupsBeforeBreakGroup.hidden = false;
        groupsBeforeBreakInput.required = true;
      } else {
        groupsBeforeBreakGroup.hidden = true;
        groupsBeforeBreakInput.required = false;
      }
    }

    breakFrequency.addEventListener("change", updateBreakFrequency);

    const editPromotionModal = document.getElementById("editPromotionModal");

    const editBranchModal = document.getElementById("editBranchModal");

    const editPromotionForm = document.getElementById("editPromotionForm");

    const editBranchForm = document.getElementById("editBranchForm");

    let selectedPromotionId = null;
    let selectedBranchId = null;

    // ==========================================
    // PROMOTION BREAK SETTINGS
    // ==========================================

    const editIncludeBreak = document.getElementById("editIncludeBreak");

    const editBreakSettings = document.getElementById("editBreakSettings");

    const editBreakFrequency = document.getElementById("editBreakFrequency");

    const editGroupsBeforeBreakGroup = document.getElementById(
      "editGroupsBeforeBreakGroup",
    );

    const editBreakDuration = document.getElementById("editBreakDuration");

    const editGroupsBeforeBreak = document.getElementById(
      "editGroupsBeforeBreak",
    );

    function updateEditBreakSettings() {
      editBreakSettings.hidden = !editIncludeBreak.checked;

      editBreakDuration.required = editIncludeBreak.checked;

      if (
        editIncludeBreak.checked &&
        editBreakFrequency.value === "afterGroups"
      ) {
        editGroupsBeforeBreakGroup.hidden = false;
        editGroupsBeforeBreak.required = true;
      } else {
        editGroupsBeforeBreakGroup.hidden = true;
        editGroupsBeforeBreak.required = false;
      }
    }

    editIncludeBreak.addEventListener("change", updateEditBreakSettings);

    editBreakFrequency.addEventListener("change", updateEditBreakSettings);

    // ==========================================
    // LOAD BRANCHES
    // ==========================================

    async function loadBranches() {
      const allBranches = document.getElementById("allBranches");

      try {
        const branchesRef = collection(db, "sellers", user.uid, "branches");

        const branchesSnap = await getDocs(branchesRef);

        allBranches.innerHTML = "";

        if (branchesSnap.empty) {
          allBranches.innerHTML = "<p>No branches added yet.</p>";

          return;
        }

        branchesSnap.forEach(function (branchDoc) {
          const branch = branchDoc.data();

          const branchCard = document.createElement("div");

          branchCard.className = "stat-card";

          const name = document.createElement("h3");
          name.textContent = branch.branchName;

          const address = document.createElement("p");
          address.textContent = branch.branchAddress;

          const capacity = document.createElement("p");

          capacity.textContent =
            "Capacity: " + branch.branchCapacity + " customers";

          // EDIT BRANCH

          const editButton = document.createElement("button");

          editButton.type = "button";
          editButton.textContent = "Edit";
          editButton.className = "primary-btn";

          editButton.addEventListener("click", function () {
            selectedBranchId = branchDoc.id;

            document.getElementById("editBranchName").value =
              branch.branchName || "";

            document.getElementById("editBranchAddress").value =
              branch.branchAddress || "";

            document.getElementById("editBranchCapacity").value =
              branch.branchCapacity || "";

            document.getElementById("editBranchMessage").textContent = "";

            editBranchModal.hidden = false;
          });

          // DELETE BRANCH

          const deleteButton = document.createElement("button");

          deleteButton.type = "button";
          deleteButton.textContent = "Delete";
          deleteButton.className = "secondary-btn";

          deleteButton.addEventListener("click", async function () {
            const confirmDelete = confirm(
              "Are you sure you want to delete " + branch.branchName + "?",
            );

            if (!confirmDelete) return;

            try {
              await deleteDoc(
                doc(db, "sellers", user.uid, "branches", branchDoc.id),
              );

              showDashboardMessage("Branch deleted successfully!");

              await loadBranches();
              await loadBranchCheckboxes();
            } catch (error) {
              console.error(error);

              showDashboardMessage(
                "Could not delete branch: " + error.message,
                "error",
              );
            }
          });

          branchCard.appendChild(name);
          branchCard.appendChild(address);
          branchCard.appendChild(capacity);
          branchCard.appendChild(editButton);
          branchCard.appendChild(deleteButton);

          allBranches.appendChild(branchCard);
        });
      } catch (error) {
        console.error("Error loading branches:", error);

        allBranches.innerHTML = "<p>Could not load branches.</p>";
      }
    }

    // ==========================================
    // LOAD BRANCHES AS PROMOTION CHECKBOXES
    // ==========================================

    async function loadBranchCheckboxes() {
      const container = document.getElementById("branchCheckboxes");

      try {
        const branchesRef = collection(db, "sellers", user.uid, "branches");

        const branchesSnap = await getDocs(branchesRef);

        container.innerHTML = "";

        if (branchesSnap.empty) {
          container.innerHTML = "<p>No branches available yet.</p>";

          return;
        }

        branchesSnap.forEach(function (branchDoc) {
          const branch = branchDoc.data();

          const label = document.createElement("label");

          const checkbox = document.createElement("input");

          checkbox.type = "checkbox";
          checkbox.value = branchDoc.id;
          checkbox.name = "participatingBranches";

          label.appendChild(checkbox);

          label.appendChild(document.createTextNode(" " + branch.branchName));

          container.appendChild(label);
        });
      } catch (error) {
        console.error("Error loading promotion branches:", error);

        container.innerHTML = "<p>Could not load branches.</p>";
      }
    }

    // ==========================================
    // COPY TEXT TO CLIPBOARD
    // ==========================================

    async function copyText(textToCopy) {
      try {
        await navigator.clipboard.writeText(textToCopy);

        return true;
      } catch (error) {
        console.error("Clipboard error:", error);

        return false;
      }
    }

    // ==========================================
    // LOAD SAVED PROMOTIONS
    // ==========================================

    async function loadPromotions() {
      const allPromotions = document.getElementById("allPromotions");

      const recentPromotions = document.getElementById("recentPromotions");

      const totalPromotions = document.getElementById("totalPromotions");

      try {
        const promotionsRef = collection(db, "sellers", user.uid, "promotions");

        const promotionsSnap = await getDocs(promotionsRef);

        const branchesRef = collection(db, "sellers", user.uid, "branches");

        const branchesSnap = await getDocs(branchesRef);

        const branchNames = {};

        branchesSnap.forEach(function (branchDoc) {
          branchNames[branchDoc.id] = branchDoc.data().branchName;
        });

        totalPromotions.textContent = promotionsSnap.size;

        allPromotions.innerHTML = "";
        recentPromotions.innerHTML = "";

        if (promotionsSnap.empty) {
          allPromotions.innerHTML = "<p>No promotions created yet.</p>";

          recentPromotions.innerHTML = "<p>No promotions created yet.</p>";

          return;
        }

        promotionsSnap.forEach(function (promotionDoc) {
          const promotion = promotionDoc.data();

          const branchIds = Array.isArray(promotion.branchIds)
            ? promotion.branchIds
            : [];

          const branchList = branchIds
            .map(function (branchId) {
              return branchNames[branchId] || "Unknown branch";
            })
            .join(", ");

          // REGISTRATION SETTINGS

          const registrationMode = promotion.registrationMode || "automatic";

          const manualStatus = promotion.manualRegistrationOverride || "closed";

          const endPolicy = promotion.registrationEndPolicy || "promotionStart";

          const endPolicyText =
            endPolicy === "lastButOneDay"
              ? "Ends on the last-but-one service day"
              : "Ends when promotion starts";

          // PROMOTION CARD

          const card = document.createElement("div");

          card.className = "stat-card";

          const name = document.createElement("h3");

          name.textContent = promotion.promotionName;

          const promoID = document.createElement("p");

          promoID.textContent = "Promo ID: " + promotion.promoID;

          const registrationStart = document.createElement("p");

          registrationStart.textContent =
            "Registration Starts: " +
            (promotion.registrationStartDate || "Not set");

          const registrationHours = document.createElement("p");

          registrationHours.textContent =
            "Daily Registration Hours: " +
            (promotion.registrationOpeningTime || "07:00") +
            " - " +
            (promotion.registrationClosingTime || "16:00");

          const promotionStart = document.createElement("p");

          promotionStart.textContent =
            "First Service Date: " +
            (promotion.promotionStartDate || "Not set");

          const promotionDays = document.createElement("p");

          promotionDays.textContent =
            "Number of Service Days: " + (promotion.promotionDays || 3);

          const startingTime = document.createElement("p");

          startingTime.textContent =
            "Daily Service Starts: " + (promotion.startingTime || "Not set");

          const endingTime = document.createElement("p");

          endingTime.textContent =
            "Daily Service Ends: " + (promotion.endingTime || "Not set");

          const registrationPolicy = document.createElement("p");

          registrationPolicy.textContent =
            "Registration End Policy: " + endPolicyText;

          const registrationStatus = document.createElement("p");

          if (registrationMode === "manual") {
            registrationStatus.textContent =
              "Registration Mode: Manual (" + manualStatus.toUpperCase() + ")";
          } else {
            registrationStatus.textContent = "Registration Mode: Automatic";
          }

          const groupSize = document.createElement("p");

          groupSize.textContent =
            "Customers Per Group: " + promotion.customersPerGroup;

          const groupHours = document.createElement("p");

          groupHours.textContent =
            "Hours Per Group: " + promotion.hoursPerGroup;

          const breakInfo = document.createElement("p");

          if (promotion.includeBreak) {
            if (promotion.breakFrequency === "afterGroups") {
              breakInfo.textContent =
                "Break: " +
                promotion.breakDuration +
                " minutes after every " +
                promotion.groupsBeforeBreak +
                " groups";
            } else {
              breakInfo.textContent =
                "Break: " +
                promotion.breakDuration +
                " minutes after every group";
            }
          } else {
            breakInfo.textContent = "Break: Not included";
          }

          const arrivalInfo = document.createElement("p");

          arrivalInfo.textContent =
            "Customer Arrival: " +
            (promotion.arrivalMinutesBefore ?? 20) +
            " minutes before service";

          const branches = document.createElement("p");

          branches.textContent = "Participating Branches: " + branchList;

          // ADD INFORMATION TO CARD

          card.appendChild(name);
          card.appendChild(promoID);
          card.appendChild(registrationStart);
          card.appendChild(registrationHours);
          card.appendChild(promotionStart);
          card.appendChild(promotionDays);
          card.appendChild(startingTime);
          card.appendChild(endingTime);
          card.appendChild(registrationPolicy);
          card.appendChild(registrationStatus);
          card.appendChild(groupSize);
          card.appendChild(groupHours);
          card.appendChild(breakInfo);
          card.appendChild(arrivalInfo);
          card.appendChild(branches);

          // DASHBOARD COPY WITHOUT ACTION BUTTONS

          recentPromotions.appendChild(card.cloneNode(true));

          // MANUAL REGISTRATION BUTTON

          if (registrationMode === "manual") {
            const manualButton = document.createElement("button");

            manualButton.type = "button";

            manualButton.className = "primary-btn";

            manualButton.textContent =
              manualStatus === "open"
                ? "Close Registration"
                : "Open Registration";

            manualButton.addEventListener("click", async function () {
              const nextStatus = manualStatus === "open" ? "closed" : "open";

              manualButton.disabled = true;

              manualButton.textContent = "Saving...";

              try {
                await updateDoc(
                  doc(db, "sellers", user.uid, "promotions", promotionDoc.id),
                  {
                    manualRegistrationOverride: nextStatus,
                  },
                );

                showDashboardMessage(
                  nextStatus === "open"
                    ? "Registration opened successfully!"
                    : "Registration closed successfully!",
                );

                await loadPromotions();
              } catch (error) {
                console.error("Registration status update error:", error);

                showDashboardMessage(
                  "Could not update registration status: " + error.message,
                  "error",
                );

                manualButton.disabled = false;

                manualButton.textContent =
                  manualStatus === "open"
                    ? "Close Registration"
                    : "Open Registration";
              }
            });

            card.appendChild(manualButton);
          }

          // EDIT PROMOTION

          const editButton = document.createElement("button");

          editButton.type = "button";
          editButton.textContent = "Edit Promotion";
          editButton.className = "primary-btn";

          editButton.addEventListener("click", function () {
            selectedPromotionId = promotionDoc.id;

            document.getElementById("editPromotionName").value =
              promotion.promotionName || "";

            document.getElementById("editPromoID").value =
              promotion.promoID || "";

            document.getElementById("editRegistrationStartDate").value =
              promotion.registrationStartDate || "";

            document.getElementById("editRegistrationOpeningTime").value =
              promotion.registrationOpeningTime || "07:00";

            document.getElementById("editRegistrationClosingTime").value =
              promotion.registrationClosingTime || "16:00";

            document.getElementById("editPromotionStartDate").value =
              promotion.promotionStartDate || "";

            document.getElementById("editPromotionDays").value =
              promotion.promotionDays || 3;

            document.getElementById("editStartingTime").value =
              promotion.startingTime || "07:00";

            document.getElementById("editEndingTime").value =
              promotion.endingTime || "16:00";

            document.getElementById("editRegistrationMode").value =
              registrationMode;

            document.getElementById("editRegistrationEndPolicy").value =
              endPolicy;

            document.getElementById("editCustomersPerGroup").value =
              promotion.customersPerGroup || "";

            document.getElementById("editHoursPerGroup").value =
              promotion.hoursPerGroup || "";

            document.getElementById("editArrivalMinutesBefore").value = String(
              promotion.arrivalMinutesBefore ?? 20,
            );

            editIncludeBreak.checked = Boolean(promotion.includeBreak);

            editBreakDuration.value = promotion.breakDuration || 20;

            editBreakFrequency.value = promotion.breakFrequency || "everyGroup";

            editGroupsBeforeBreak.value = promotion.groupsBeforeBreak || 3;

            updateEditBreakSettings();

            document.getElementById("editPromotionMessage").textContent = "";

            editPromotionModal.hidden = false;
          });

          // DELETE PROMOTION

          const deleteButton = document.createElement("button");

          deleteButton.type = "button";
          deleteButton.textContent = "Delete Promotion";
          deleteButton.className = "secondary-btn";

          deleteButton.addEventListener("click", async function () {
            const confirmDelete = confirm(
              "Are you sure you want to delete " +
                promotion.promotionName +
                "?",
            );

            if (!confirmDelete) return;

            try {
              await deleteDoc(
                doc(db, "sellers", user.uid, "promotions", promotionDoc.id),
              );

              showDashboardMessage("Promotion deleted successfully!");

              await loadPromotions();
            } catch (error) {
              console.error("Promotion deletion error:", error);

              showDashboardMessage(
                "Could not delete promotion: " + error.message,
                "error",
              );
            }
          });

          // ADD ACTION BUTTONS

          card.appendChild(editButton);
          card.appendChild(deleteButton);

          allPromotions.appendChild(card);
        });
      } catch (error) {
        console.error("Error loading promotions:", error);

        allPromotions.innerHTML = "<p>Could not load promotions.</p>";
      }
    }

    // ==========================================
    // UPCOMING AND ACTIVE PROMOTIONS
    // ==========================================

    async function loadUpcomingActiveRegistrations() {
      const resultsContainer = document.getElementById(
        "upcomingActiveRegistrationsList",
      );

      resultsContainer.innerHTML = "<p>Loading promotions...</p>";

      try {
        // LOAD PROMOTIONS
        const promotionsRef = collection(db, "sellers", user.uid, "promotions");

        const promotionsSnap = await getDocs(promotionsRef);

        // LOAD REGISTRATIONS
        const registrationsRef = collection(db, "registrations");

        const registrationsQuery = query(
          registrationsRef,
          where("sellerId", "==", user.uid),
        );

        const registrationsSnap = await getDocs(registrationsQuery);

        const registrations = [];

        registrationsSnap.forEach((registrationDoc) => {
          registrations.push(registrationDoc.data());
        });

        // GET TODAY'S DATE
        const today = new Date();

        const todayString =
          today.getFullYear() +
          "-" +
          String(today.getMonth() + 1).padStart(2, "0") +
          "-" +
          String(today.getDate()).padStart(2, "0");

        const upcomingPromotions = [];
        const activePromotions = [];

        promotionsSnap.forEach((promotionDoc) => {
          const promotion = promotionDoc.data();

          const startDate = promotion.promotionStartDate;
          const days = Number(promotion.promotionDays || 1);

          if (!startDate || days < 1) return;

          const start = new Date(startDate + "T00:00:00");

          if (isNaN(start.getTime())) return;

          const end = new Date(start);
          end.setDate(end.getDate() + days - 1);

          const endString =
            end.getFullYear() +
            "-" +
            String(end.getMonth() + 1).padStart(2, "0") +
            "-" +
            String(end.getDate()).padStart(2, "0");

          const registrationCount = registrations.filter(
            (registration) =>
              registration.promotionId === promotionDoc.id &&
              registration.status === "registered",
          ).length;

          const promotionInfo = {
            id: promotionDoc.id,
            name: promotion.promotionName || "Unnamed Promotion",
            startDate,
            endDate: endString,
            registrationCount,
          };

          if (todayString < startDate) {
            upcomingPromotions.push(promotionInfo);
          } else if (todayString <= endString) {
            activePromotions.push(promotionInfo);
          }
        });

        // DISPLAY RESULTS
        resultsContainer.innerHTML = "";

        function createPromotionCard(promotion, status) {
          const card = document.createElement("div");
          card.className = "stat-card";

          const name = document.createElement("h3");
          name.textContent = promotion.name;

          const statusText = document.createElement("p");
          statusText.textContent = "Status: " + status;

          const dates = document.createElement("p");
          dates.textContent =
            "Service Dates: " +
            promotion.startDate +
            " to " +
            promotion.endDate;

          const count = document.createElement("p");
          count.textContent =
            "Active Registrations: " + promotion.registrationCount;

          card.appendChild(name);
          card.appendChild(statusText);
          card.appendChild(dates);
          card.appendChild(count);

          resultsContainer.appendChild(card);
        }

        // UPCOMING PROMOTIONS
        const upcomingHeading = document.createElement("h3");
        upcomingHeading.textContent = "Upcoming Promotions";
        resultsContainer.appendChild(upcomingHeading);

        if (upcomingPromotions.length === 0) {
          const empty = document.createElement("p");
          empty.textContent = "No upcoming promotions.";
          resultsContainer.appendChild(empty);
        } else {
          upcomingPromotions.forEach((promotion) => {
            createPromotionCard(promotion, "Upcoming");
          });
        }

        // ACTIVE PROMOTIONS
        const activeHeading = document.createElement("h3");
        activeHeading.textContent = "Active Promotions";
        resultsContainer.appendChild(activeHeading);

        if (activePromotions.length === 0) {
          const empty = document.createElement("p");
          empty.textContent = "No active promotions.";
          resultsContainer.appendChild(empty);
        } else {
          activePromotions.forEach((promotion) => {
            createPromotionCard(promotion, "Active");
          });
        }
      } catch (error) {
        console.error("Upcoming and active promotions error:", error);

        resultsContainer.innerHTML =
          "<p>Could not load upcoming and active promotions.</p>";
      }
    }

    // OPEN UPCOMING AND ACTIVE REGISTRATIONS
    document
      .getElementById("upcomingActiveRegistrationsBtn")
      .addEventListener("click", async function () {
        document.getElementById("upcomingActiveRegistrations").hidden = false;

        await loadUpcomingActiveRegistrations();
      });

    // CLOSE UPCOMING AND ACTIVE REGISTRATIONS
    document
      .getElementById("closeUpcomingActiveRegistrations")
      .addEventListener("click", function () {
        document.getElementById("upcomingActiveRegistrations").hidden = true;
      });

    // ==========================================
    // ADD BRANCH
    // ==========================================

    const branchForm = document.getElementById("branchForm");

    branchForm.addEventListener("submit", async function (event) {
      event.preventDefault();

      const branchName = document.getElementById("branchName").value.trim();

      const branchAddress = document
        .getElementById("branchAddress")
        .value.trim();

      const branchCapacity = Number(
        document.getElementById("branchCapacity").value,
      );

      if (
        !branchName ||
        !branchAddress ||
        !Number.isInteger(branchCapacity) ||
        branchCapacity < 1
      ) {
        showDashboardMessage("Please enter valid branch details.", "error");

        return;
      }

      const branchButton = branchForm.querySelector("button[type='submit']");

      try {
        branchButton.disabled = true;
        branchButton.textContent = "Saving...";

        await addDoc(collection(db, "sellers", user.uid, "branches"), {
          branchName: branchName,
          branchAddress: branchAddress,
          branchCapacity: branchCapacity,
          createdAt: serverTimestamp(),
        });

        showDashboardMessage("Branch added successfully!");

        branchForm.reset();

        await loadBranches();
        await loadBranchCheckboxes();
      } catch (error) {
        console.error("Branch saving error:", error);

        showDashboardMessage(
          "Could not save branch: " + error.message,
          "error",
        );
      } finally {
        branchButton.disabled = false;
        branchButton.textContent = "Add Branch";
      }
    });

    // ==========================================
    // CREATE PROMOTION
    // ==========================================

    const promotionForm = document.getElementById("promotionForm");

    const promotionFormContainer = document.getElementById(
      "promotionFormContainer",
    );

    promotionForm.addEventListener("submit", async function (event) {
      event.preventDefault();

      // BASIC DETAILS

      const promotionName = document
        .getElementById("promotionName")
        .value.trim();

      const promoID = document
        .getElementById("promoID")
        .value.trim()
        .toUpperCase();
      const registrationMode =
        document.getElementById("registrationMode").value;

      // REGISTRATION SETTINGS

      const registrationStartDate = document.getElementById(
        "registrationStartDate",
      ).value;

      const registrationOpeningTime = document.getElementById(
        "registrationOpeningTime",
      ).value;

      const registrationClosingTime = document.getElementById(
        "registrationClosingTime",
      ).value;

      // PROMOTION SETTINGS

      const promotionStartDate =
        document.getElementById("promotionStartDate").value;

      const promotionDays = Number(
        document.getElementById("promotionDays").value,
      );

      const startingTime = document.getElementById("startingTime").value;

      const endingTime = document.getElementById("endingTime").value;

      const registrationEndPolicy = document.getElementById(
        "registrationEndPolicy",
      ).value;

      // OTHER SETTINGS

      const arrivalMinutesBefore = Number(
        document.getElementById("arrivalMinutesBefore").value,
      );

      const customersPerGroup = Number(
        document.getElementById("customersPerGroup").value,
      );

      const hoursPerGroup = Number(
        document.getElementById("hoursPerGroup").value,
      );

      // BREAK SETTINGS

      const includeBreak = document.getElementById("includeBreak").checked;

      const breakDuration = includeBreak
        ? Number(document.getElementById("breakDuration").value)
        : 0;

      const breakFrequency = includeBreak
        ? document.getElementById("breakFrequency").value
        : "everyGroup";

      const groupsBeforeBreak =
        includeBreak && breakFrequency === "afterGroups"
          ? Number(document.getElementById("groupsBeforeBreak").value)
          : 0;

      // SELECTED BRANCHES

      const selectedBranches = document.querySelectorAll(
        'input[name="participatingBranches"]:checked',
      );

      const branchIds = [];

      selectedBranches.forEach(function (checkbox) {
        branchIds.push(checkbox.value);
      });

      if (branchIds.length === 0) {
        showDashboardMessage(
          "Please select at least one participating branch.",
          "error",
        );

        return;
      }

      // VALIDATE REQUIRED FIELDS

      if (
        !promotionName ||
        !promoID ||
        !registrationStartDate ||
        !registrationOpeningTime ||
        !registrationClosingTime ||
        !promotionStartDate ||
        !startingTime ||
        !endingTime
      ) {
        showDashboardMessage(
          "Please complete all promotion schedule fields.",
          "error",
        );

        return;
      }
      if (!["automatic", "manual"].includes(registrationMode)) {
        showDashboardMessage("Invalid registration mode.", "error");
        return;
      }

      // VALIDATE REGISTRATION DATES AND TIMES

      if (registrationStartDate > promotionStartDate) {
        showDashboardMessage(
          "Registration must start on or before the promotion start date.",
          "error",
        );

        return;
      }

      if (registrationClosingTime === registrationOpeningTime) {
        showDashboardMessage(
          "Registration opening and closing times cannot be the same.",
          "error",
        );

        return;
      }

      // VALIDATE PROMOTION DURATION AND SERVICE TIMES

      if (!Number.isInteger(promotionDays) || promotionDays < 1) {
        showDashboardMessage(
          "Number of service days must be at least 1.",
          "error",
        );

        return;
      }

      if (endingTime <= startingTime) {
        showDashboardMessage(
          "Daily ending service time must be later than starting time.",
          "error",
        );

        return;
      }

      if (
        !["promotionStart", "lastButOneDay"].includes(registrationEndPolicy)
      ) {
        showDashboardMessage(
          "Please select a valid registration end policy.",
          "error",
        );

        return;
      }

      // VALIDATE GROUP SETTINGS

      if (
        !Number.isInteger(customersPerGroup) ||
        customersPerGroup < 1 ||
        !Number.isFinite(hoursPerGroup) ||
        hoursPerGroup <= 0
      ) {
        showDashboardMessage("Please enter valid group values.", "error");

        return;
      }

      // VALIDATE ARRIVAL TIME

      if (![10, 20, 30].includes(arrivalMinutesBefore)) {
        showDashboardMessage(
          "Please select a valid customer arrival time.",
          "error",
        );

        return;
      }

      // VALIDATE BREAK SETTINGS

      if (
        includeBreak &&
        (!Number.isInteger(breakDuration) ||
          breakDuration < 1 ||
          !["everyGroup", "afterGroups"].includes(breakFrequency) ||
          (breakFrequency === "afterGroups" &&
            (!Number.isInteger(groupsBeforeBreak) || groupsBeforeBreak < 2)))
      ) {
        showDashboardMessage("Please enter valid break settings.", "error");

        return;
      }

      // SAVE PROMOTION

      const saveButton = promotionForm.querySelector("button[type='submit']");

      try {
        saveButton.disabled = true;
        saveButton.textContent = "Saving...";

        await addDoc(collection(db, "sellers", user.uid, "promotions"), {
          promotionName: promotionName,

          promoID: promoID,

          // REGISTRATION SCHEDULE
          registrationStartDate: registrationStartDate,
          registrationOpeningTime: registrationOpeningTime,
          registrationClosingTime: registrationClosingTime,
          registrationEndPolicy: registrationEndPolicy,

          // PROMOTION SCHEDULE
          promotionStartDate: promotionStartDate,
          promotionDays: promotionDays,
          startingTime: startingTime,
          endingTime: endingTime,

          // MANUAL REGISTRATION CONTROL
          registrationMode: registrationMode,

          manualRegistrationOverride:
            registrationMode === "manual" ? "closed" : null,
          // CUSTOMER SETTINGS
          arrivalMinutesBefore: arrivalMinutesBefore,
          customersPerGroup: customersPerGroup,
          hoursPerGroup: hoursPerGroup,

          // BREAK SETTINGS
          includeBreak: includeBreak,
          breakDuration: breakDuration,
          breakFrequency: breakFrequency,
          groupsBeforeBreak: groupsBeforeBreak,

          // BRANCHES
          branchIds: branchIds,

          status: "created",

          createdAt: serverTimestamp(),
        });

        showDashboardMessage("Promotion created successfully!", "success");

        promotionForm.reset();
        document.getElementById("registrationMode").value = "automatic";

        // Restore default values

        document.getElementById("registrationOpeningTime").value = "07:00";

        document.getElementById("registrationClosingTime").value = "16:00";

        document.getElementById("promotionDays").value = "3";

        document.getElementById("startingTime").value = "07:00";

        document.getElementById("endingTime").value = "16:00";

        document.getElementById("arrivalMinutesBefore").value = "20";

        breakDurationGroup.hidden = true;
        breakDurationInput.required = false;

        groupsBeforeBreakGroup.hidden = true;
        groupsBeforeBreakInput.required = false;

        promotionFormContainer.hidden = true;

        await loadPromotions();
      } catch (error) {
        console.error("Promotion saving error:", error);

        showDashboardMessage(
          "Could not save promotion: " + error.message,
          "error",
        );
      } finally {
        saveButton.disabled = false;
        saveButton.textContent = "Save Promotion";
      }
    });

    // ==========================================
    // SHOW AND HIDE PROMOTION FORM
    // ==========================================

    const showPromotionForm = document.getElementById("showPromotionForm");

    const cancelPromotion = document.getElementById("cancelPromotion");

    showPromotionForm.addEventListener("click", function () {
      promotionFormContainer.hidden = false;
    });

    cancelPromotion.addEventListener("click", function () {
      promotionFormContainer.hidden = true;
    });

    // ==========================================
    // MOBILE MENU
    // ==========================================

    const menuBtn = document.getElementById("menuBtn");

    const sidebar = document.getElementById("sidebar");

    if (menuBtn && sidebar) {
      menuBtn.addEventListener("click", function () {
        sidebar.classList.toggle("open");
      });
    }

    // ==========================================
    // DASHBOARD NAVIGATION
    // ==========================================

    const navLinks = document.querySelectorAll(".nav-link");

    const pages = document.querySelectorAll(".page");

    function openPage(pageName) {
      navLinks.forEach(function (link) {
        link.classList.remove("active");
      });

      pages.forEach(function (page) {
        page.classList.remove("active");
      });

      const selectedPage = document.getElementById(pageName);

      if (selectedPage) {
        selectedPage.classList.add("active");
      }

      navLinks.forEach(function (link) {
        if (link.getAttribute("data-page") === pageName) {
          link.classList.add("active");
        }
      });

      if (sidebar) {
        sidebar.classList.remove("open");
      }
    }

    navLinks.forEach(function (link) {
      link.addEventListener("click", function (event) {
        event.preventDefault();

        const pageName = link.getAttribute("data-page");

        openPage(pageName);
      });
    });

    // VIEW ALL PROMOTIONS BUTTON

    const viewAllButton = document.querySelector(
      '.section-heading button[data-page="promotions"]',
    );

    if (viewAllButton) {
      viewAllButton.addEventListener("click", function () {
        openPage("promotions");
      });
    }

    // ==========================================
    // LOG OUT
    // ==========================================

    const logoutBtn = document.getElementById("logoutBtn");

    if (logoutBtn) {
      logoutBtn.addEventListener("click", async function (event) {
        event.preventDefault();

        await signOut(auth);

        window.location.href = "seller-login.html";
      });
    }

    // ==========================================
    // LOAD CUSTOMER REGISTRATIONS
    // ==========================================

    async function loadRegistrations() {
      const registrationChartCanvas =
        document.getElementById("registrationsChart");
      const registrationCount = document.getElementById("registrationCount");
      const totalRegistrations = document.getElementById("totalRegistrations");
      const promotionFilter = document.getElementById(
        "registrationPromotionFilter",
      );

      try {
        if (!registrationChartCanvas) {
          console.error("Registrations chart canvas was not found.");
          return;
        }

        // GET SELLER PROMOTIONS
        const promotionsRef = collection(db, "sellers", user.uid, "promotions");
        const promotionsSnap = await getDocs(promotionsRef);

        const promotionOptions = [];

        promotionsSnap.forEach((promotionDoc) => {
          const promotion = promotionDoc.data();

          promotionOptions.push({
            id: promotionDoc.id,
            name: promotion.promotionName || "Unnamed Promotion",
            registrationStartDate: promotion.registrationStartDate,
            registrationOpeningTime: promotion.registrationOpeningTime,
          });
        });

        // POPULATE PROMOTION FILTER
        if (promotionFilter) {
          promotionFilter.innerHTML =
            '<option value="all">All Promotions</option>';

          promotionOptions.forEach((promotion) => {
            const option = document.createElement("option");
            option.value = promotion.id;
            option.textContent = promotion.name;
            promotionFilter.appendChild(option);
          });
        }

        // GET CUSTOMER REGISTRATIONS
        const registrationsRef = collection(db, "registrations");

        const registrationsQuery = query(
          registrationsRef,
          where("sellerId", "==", user.uid),
          orderBy("registeredAt", "desc"),
        );

        const registrationsSnap = await getDocs(registrationsQuery);

        // Keep registration information needed for dashboard statistics.
        const registrations = [];

        registrationsSnap.forEach((registrationDoc) => {
          const data = registrationDoc.data();

          registrations.push({
            promotionId: data.promotionId,
            branchId: data.branchId,
            registeredAt: data.registeredAt,
            status: data.status || "registered",
          });
        });

        // UPDATE STATISTICS
        const activeRegistrations = registrations.filter(
          (registration) => registration.status === "registered",
        );

        if (totalRegistrations) {
          totalRegistrations.textContent = activeRegistrations.length;
        }

        if (registrationCount) {
          registrationCount.textContent = activeRegistrations.length;
        }

        // DRAW REGISTRATION CHART
        function displayRegistrations() {
          const selectedPromotion = promotionFilter
            ? promotionFilter.value
            : "all";

          const filteredRegistrations =
            selectedPromotion === "all"
              ? registrations.filter(
                  (registration) => registration.status === "registered",
                )
              : registrations.filter(
                  (registration) =>
                    registration.promotionId === selectedPromotion &&
                    registration.status === "registered",
                );

          // GROUP REGISTRATIONS BY HOUR
          // GROUP REGISTRATIONS USING THE SELECTED INTERVAL

          // GET THE REGISTRATION OPENING TIME

          const selectedPromotions =
            selectedPromotion === "all"
              ? promotionOptions
              : promotionOptions.filter(
                  (promotion) => promotion.id === selectedPromotion,
                );

          const registrationStartTimes = selectedPromotions
            .filter(
              (promotion) =>
                promotion.registrationStartDate &&
                promotion.registrationOpeningTime,
            )
            .map(
              (promotion) =>
                new Date(
                  `${promotion.registrationStartDate}T${promotion.registrationOpeningTime}:00`,
                ),
            )
            .filter((date) => !isNaN(date.getTime()));

          const earliestRegistrationStart =
            registrationStartTimes.length > 0
              ? new Date(
                  Math.min(
                    ...registrationStartTimes.map((date) => date.getTime()),
                  ),
                )
              : null;

          const groupedRegistrations = groupRegistrationsByInterval(
            filteredRegistrations,
            registrationTimeInterval,
            earliestRegistrationStart,
          );

          if (registrationsChartInstance) {
            registrationsChartInstance.destroy();
            registrationsChartInstance = null;
          }

          registrationsChartInstance = new Chart(
            registrationChartCanvas.getContext("2d"),
            {
              type: "line",
              data: {
                labels: groupedRegistrations.labels,
                datasets: [
                  {
                    label: "Registrations",
                    data: groupedRegistrations.counts,
                    borderColor: "#2563eb",
                    backgroundColor: "rgba(37, 99, 235, 0.12)",
                    fill: true,
                    tension: 0.35,
                    pointRadius: 4,
                    pointBackgroundColor: "#2563eb",
                  },
                ],
              },
              options: {
                responsive: true,
                maintainAspectRatio: false,
                plugins: {
                  legend: {
                    display: true,
                  },
                  tooltip: {
                    callbacks: {
                      label: (context) => ` ${context.parsed.y} registrations`,
                    },
                  },
                },
                scales: {
                  x: {
                    title: {
                      display: true,
                      text: groupedRegistrations.axisTitle,
                    },
                  },
                  y: {
                    beginAtZero: true,
                    title: {
                      display: true,
                      text: "Number of Registrations",
                    },
                    ticks: {
                      precision: 0,
                      stepSize: 1,
                    },
                  },
                },
              },
            },
          );
        }

        redrawRegistrationsChart = displayRegistrations;

        const registrationIntervalSelector = document.getElementById(
          "registrationInterval",
        );

        if (registrationIntervalSelector) {
          registrationIntervalSelector.value = registrationTimeInterval;

          registrationIntervalSelector.onchange = function () {
            setRegistrationInterval(this.value);
          };
        }

        displayRegistrations();

        if (promotionFilter) {
          promotionFilter.onchange = displayRegistrations;
        }
      } catch (error) {
        console.error("Registration loading error:", error);
        console.error("Could not load registration statistics.");
      }
    }

    // ==========================================
    // ANALYTICS DATA
    // ==========================================

    let analyticsRegistrations = [];
    let analyticsTickets = [];
    let analyticsPromotions = [];
    let analyticsBranches = [];

    async function loadAnalyticsData() {
      try {
        // LOAD PROMOTIONS

        const promotionsRef = collection(db, "sellers", user.uid, "promotions");

        const promotionsSnap = await getDocs(promotionsRef);

        analyticsPromotions = [];

        promotionsSnap.forEach(function (promotionDoc) {
          analyticsPromotions.push({
            id: promotionDoc.id,
            ...promotionDoc.data(),
          });
        });

        // ==========================================
        // DISPLAY ANALYTICS
        // ==========================================

        function displayAnalytics() {
          const selectedPromotion = analyticsPromotionFilter.value;
          const selectedBranch = analyticsBranchFilter.value;

          console.log("Selected promotion:", selectedPromotion);
          console.log("Selected branch:", selectedBranch);
          console.log(
            "Promotion branch IDs:",
            analyticsPromotions.map((promotion) => ({
              name: promotion.promotionName,
              branchIds: promotion.branchIds,
            })),
          );

          // FILTER ACTIVE REGISTRATIONS ONLY
          const filteredRegistrations = analyticsRegistrations.filter(
            (registration) => {
              const promotionMatches =
                selectedPromotion === "all" ||
                registration.promotionId === selectedPromotion;

              const branchMatches =
                selectedBranch === "all" ||
                registration.branchId === selectedBranch;

              const isRegistered = registration.status === "registered";

              return promotionMatches && branchMatches && isRegistered;
            },
          );

          // FILTER TICKETS
          const filteredTickets = analyticsTickets.filter((ticket) => {
            const promotionMatches =
              selectedPromotion === "all" ||
              ticket.promotionId === selectedPromotion;

            const branchMatches =
              selectedBranch === "all" || ticket.branchId === selectedBranch;

            return promotionMatches && branchMatches;
          });

          // CALCULATE TICKET STATISTICS
          const servedCount = filteredTickets.filter(
            (ticket) => ticket.status === "served",
          ).length;

          const awaitingCount = filteredTickets.filter(
            (ticket) => ticket.status === "awaiting",
          ).length;

          const cancelledCount = filteredTickets.filter(
            (ticket) => ticket.status === "cancelled",
          ).length;

          document.getElementById(
            "analyticsCancelledRegistrations",
          ).textContent = cancelledCount;

          analyticsTotalRegistrations.textContent =
            filteredRegistrations.length;

          analyticsServed.textContent = servedCount;
          analyticsAwaiting.textContent = awaitingCount;

          // ACTIVE PROMOTIONS
          const today = new Date();
          console.log("Today's date:", today.toISOString());
          console.log("Promotions loaded:", analyticsPromotions);

          console.table(
            analyticsPromotions.map((promotion) => ({
              name: promotion.promotionName,
              startDate: promotion.promotionStartDate,
              days: promotion.promotionDays,
              branchIds: JSON.stringify(promotion.branchIds),
            })),
          );

          const todayDateString =
            today.getFullYear() +
            "-" +
            String(today.getMonth() + 1).padStart(2, "0") +
            "-" +
            String(today.getDate()).padStart(2, "0");

          const activePromotions = analyticsPromotions.filter((promotion) => {
            const promotionMatches =
              selectedPromotion === "all" || promotion.id === selectedPromotion;

            const branchMatches =
              selectedBranch === "all" ||
              (promotion.branchIds || []).includes(selectedBranch);

            const promotionStartDate = promotion.promotionStartDate;
            const promotionDays = Number(promotion.promotionDays || 1);

            if (!promotionStartDate || promotionDays < 1) {
              return false;
            }

            const startDate = new Date(promotionStartDate + "T00:00:00");
            startDate.setDate(startDate.getDate() + promotionDays - 1);

            const lastServiceDate =
              startDate.getFullYear() +
              "-" +
              String(startDate.getMonth() + 1).padStart(2, "0") +
              "-" +
              String(startDate.getDate()).padStart(2, "0");

            return (
              promotionMatches &&
              branchMatches &&
              todayDateString >= promotionStartDate &&
              todayDateString <= lastServiceDate
            );
          });

          analyticsActivePromotions.textContent = analyticsPromotions.length;

          const dashboardActivePromotions =
            document.getElementById("activePromotions");

          if (dashboardActivePromotions) {
            dashboardActivePromotions.textContent = analyticsPromotions.length;
          }

          console.log("Active promotions found:", activePromotions.length);
          console.log(
            "Active promotion names:",
            activePromotions.map((promotion) => promotion.promotionName),
          );
          console.log(
            "Displayed active promotion number:",
            analyticsActivePromotions.textContent,
          );

          // ==========================================
          // REGISTRATION TREND CHART
          // ==========================================

          // ==========================================
          // REGISTRATION TIME CHART
          // ==========================================

          // GROUP REGISTRATIONS USING THE SELECTED INTERVAL

          // GET PROMOTIONS MATCHING THE SELECTED FILTERS

          const selectedPromotions = analyticsPromotions.filter((promotion) => {
            const promotionMatches =
              selectedPromotion === "all" || promotion.id === selectedPromotion;

            const branchMatches =
              selectedBranch === "all" ||
              (promotion.branchIds || []).includes(selectedBranch);

            return promotionMatches && branchMatches;
          });

          // GET THE EARLIEST REGISTRATION OPENING TIME

          const registrationStartTimes = selectedPromotions
            .filter(
              (promotion) =>
                promotion.registrationStartDate &&
                promotion.registrationOpeningTime,
            )
            .map(
              (promotion) =>
                new Date(
                  `${promotion.registrationStartDate}T${promotion.registrationOpeningTime}:00`,
                ),
            )
            .filter((date) => !isNaN(date.getTime()));

          const earliestRegistrationStart =
            registrationStartTimes.length > 0
              ? new Date(
                  Math.min(
                    ...registrationStartTimes.map((date) => date.getTime()),
                  ),
                )
              : null;

          // GROUP REGISTRATIONS FROM THE SCHEDULED OPENING TIME

          const groupedAnalyticsRegistrations = groupRegistrationsByInterval(
            filteredRegistrations,
            registrationTimeInterval,
            earliestRegistrationStart,
          );

          const registrationCanvas = document.getElementById(
            "registrationAnalytics",
          );

          if (registrationAnalyticsChartInstance) {
            registrationAnalyticsChartInstance.destroy();
            registrationAnalyticsChartInstance = null;
          }

          if (registrationCanvas) {
            registrationAnalyticsChartInstance = new Chart(
              registrationCanvas.getContext("2d"),
              {
                type: "line",
                data: {
                  labels: groupedAnalyticsRegistrations.labels,
                  datasets: [
                    {
                      label: "Registrations",
                      data: groupedAnalyticsRegistrations.counts,
                      borderColor: "#2563eb",
                      backgroundColor: "rgba(37, 99, 235, 0.12)",
                      fill: true,
                      tension: 0.35,
                      pointRadius: 4,
                    },
                  ],
                },
                options: {
                  responsive: true,
                  maintainAspectRatio: false,
                  plugins: {
                    legend: { display: true },
                  },
                  scales: {
                    x: {
                      title: {
                        display: true,
                        text: groupedAnalyticsRegistrations.axisTitle,
                      },
                    },
                    y: {
                      beginAtZero: true,
                      title: {
                        display: true,
                        text: "Number of Registrations",
                      },
                      ticks: {
                        precision: 0,
                        stepSize: 1,
                      },
                    },
                  },
                },
              },
            );
          }

          // ==========================================
          // BRANCH PERFORMANCE CHART
          // ==========================================

          const branchPerformance = {};

          analyticsBranches.forEach((branch) => {
            if (selectedBranch !== "all" && branch.id !== selectedBranch) {
              return;
            }

            branchPerformance[branch.id] = {
              name: branch.branchName || "Unnamed Branch",
              registrations: 0,
              served: 0,
              awaiting: 0,
            };
          });

          filteredRegistrations.forEach((registration) => {
            const branch = branchPerformance[registration.branchId];

            if (branch) {
              branch.registrations++;
            }
          });

          filteredTickets.forEach((ticket) => {
            const branch = branchPerformance[ticket.branchId];

            if (!branch) return;

            if (ticket.status === "served") {
              branch.served++;
            }

            if (ticket.status === "awaiting") {
              branch.awaiting++;
            }
          });

          const displayedBranches = Object.values(branchPerformance);

          const branchCanvas = document.getElementById("branchAnalytics");

          if (branchAnalyticsChartInstance) {
            branchAnalyticsChartInstance.destroy();
            branchAnalyticsChartInstance = null;
          }

          if (branchCanvas) {
            branchAnalyticsChartInstance = new Chart(
              branchCanvas.getContext("2d"),
              {
                type: "bar",
                data: {
                  labels: displayedBranches.map((branch) => branch.name),
                  datasets: [
                    {
                      label: "Registrations",
                      data: displayedBranches.map(
                        (branch) => branch.registrations,
                      ),
                      backgroundColor: "#2563eb",
                    },
                    {
                      label: "Served",
                      data: displayedBranches.map((branch) => branch.served),
                      backgroundColor: "#16a34a",
                    },
                    {
                      label: "Awaiting",
                      data: displayedBranches.map((branch) => branch.awaiting),
                      backgroundColor: "#f59e0b",
                    },
                  ],
                },
                options: {
                  responsive: true,
                  maintainAspectRatio: false,
                  plugins: {
                    legend: { position: "bottom" },
                  },
                  scales: {
                    y: {
                      beginAtZero: true,
                      ticks: { precision: 0 },
                    },
                  },
                },
              },
            );
          }

          // ==========================================
          // TICKET STATUS DOUGHNUT CHART
          // ==========================================

          const groupCanvas = document.getElementById("groupAnalytics");

          if (groupAnalyticsChartInstance) {
            groupAnalyticsChartInstance.destroy();
            groupAnalyticsChartInstance = null;
          }

          if (groupCanvas) {
            groupAnalyticsChartInstance = new Chart(
              groupCanvas.getContext("2d"),
              {
                type: "doughnut",
                data: {
                  labels: ["Served", "Awaiting", "Cancelled"],
                  datasets: [
                    {
                      data: [servedCount, awaitingCount, cancelledCount],
                      backgroundColor: ["#16a34a", "#f59e0b", "#dc2626"],
                      borderWidth: 1,
                    },
                  ],
                },
                options: {
                  responsive: true,
                  maintainAspectRatio: false,
                  plugins: {
                    legend: { position: "bottom" },
                  },
                },
              },
            );
          }
        }

        // ==========================================
        // EDIT MODAL ELEMENTS
        // ==========================================

        // ==========================================
        // LOAD BRANCHES
        // ==========================================

        const branchesRef = collection(db, "sellers", user.uid, "branches");

        const branchesSnap = await getDocs(branchesRef);

        analyticsBranches = [];

        branchesSnap.forEach(function (branchDoc) {
          analyticsBranches.push({
            id: branchDoc.id,
            ...branchDoc.data(),
          });
        });

        // ==========================================
        // OPEN AND CLOSE MODALS
        // ==========================================

        function closePromotionModal() {
          editPromotionModal.hidden = true;
          editPromotionForm.reset();

          document.getElementById("editPromotionMessage").textContent = "";

          selectedPromotionId = null;
        }

        function closeBranchModal() {
          editBranchModal.hidden = true;
          editBranchForm.reset();

          document.getElementById("editBranchMessage").textContent = "";

          selectedBranchId = null;
        }

        document
          .getElementById("closePromotionModal")
          .addEventListener("click", closePromotionModal);

        document
          .getElementById("cancelPromotionEdit")
          .addEventListener("click", closePromotionModal);

        document
          .getElementById("closeBranchModal")
          .addEventListener("click", closeBranchModal);

        document
          .getElementById("cancelBranchEdit")
          .addEventListener("click", closeBranchModal);

        editPromotionModal.addEventListener("click", function (event) {
          if (event.target === editPromotionModal) {
            closePromotionModal();
          }
        });

        editBranchModal.addEventListener("click", function (event) {
          if (event.target === editBranchModal) {
            closeBranchModal();
          }
        });

        // ==========================================
        // SAVE PROMOTION EDITS
        // ==========================================

        editPromotionForm.addEventListener("submit", async function (event) {
          event.preventDefault();

          const message = document.getElementById("editPromotionMessage");

          const saveButton = document.getElementById("savePromotionChanges");

          if (!selectedPromotionId) return;

          // PROMOTION DETAILS

          const newName = document
            .getElementById("editPromotionName")
            .value.trim();

          const newPromoID = document
            .getElementById("editPromoID")
            .value.trim()
            .toUpperCase();

          // REGISTRATION SCHEDULE

          const newRegistrationStartDate = document.getElementById(
            "editRegistrationStartDate",
          ).value;

          const newRegistrationOpeningTime = document.getElementById(
            "editRegistrationOpeningTime",
          ).value;

          const newRegistrationClosingTime = document.getElementById(
            "editRegistrationClosingTime",
          ).value;

          // PROMOTION SCHEDULE

          const newPromotionStartDate = document.getElementById(
            "editPromotionStartDate",
          ).value;

          const newPromotionDays = Number(
            document.getElementById("editPromotionDays").value,
          );

          const newStartingTime =
            document.getElementById("editStartingTime").value;

          const newEndingTime = document.getElementById("editEndingTime").value;

          // REGISTRATION SETTINGS

          const newRegistrationMode = document.getElementById(
            "editRegistrationMode",
          ).value;

          const newRegistrationEndPolicy = document.getElementById(
            "editRegistrationEndPolicy",
          ).value;

          // GROUP SETTINGS

          const newCustomers = Number(
            document.getElementById("editCustomersPerGroup").value,
          );

          const newHours = Number(
            document.getElementById("editHoursPerGroup").value,
          );

          const newArrivalMinutesBefore = Number(
            document.getElementById("editArrivalMinutesBefore").value,
          );

          // BREAK SETTINGS

          const newIncludeBreak = editIncludeBreak.checked;

          const newBreakDuration = newIncludeBreak
            ? Number(editBreakDuration.value)
            : 0;

          const newBreakFrequency = newIncludeBreak
            ? editBreakFrequency.value
            : "everyGroup";

          const newGroupsBeforeBreak =
            newIncludeBreak && newBreakFrequency === "afterGroups"
              ? Number(editGroupsBeforeBreak.value)
              : 0;

          // VALIDATE PROMOTION DETAILS

          if (
            !newName ||
            !newPromoID ||
            !newRegistrationStartDate ||
            !newRegistrationOpeningTime ||
            !newRegistrationClosingTime ||
            !newPromotionStartDate ||
            !newStartingTime ||
            !newEndingTime ||
            !Number.isInteger(newPromotionDays) ||
            newPromotionDays < 1 ||
            !Number.isInteger(newCustomers) ||
            newCustomers < 1 ||
            !Number.isFinite(newHours) ||
            newHours <= 0 ||
            ![10, 20, 30].includes(newArrivalMinutesBefore)
          ) {
            message.textContent =
              "Please complete all promotion details correctly.";

            return;
          }

          // VALIDATE REGISTRATION SCHEDULE
          if (newRegistrationClosingTime === newRegistrationOpeningTime) {
            message.textContent =
              "Registration opening and closing times cannot be the same.";

            return;
          }
          // VALIDATE SERVICE SCHEDULE

          if (newEndingTime <= newStartingTime) {
            message.textContent =
              "Service ending time must be later than starting time.";

            return;
          }

          // VALIDATE REGISTRATION SETTINGS

          if (
            !["automatic", "manual"].includes(newRegistrationMode) ||
            !["promotionStart", "lastButOneDay"].includes(
              newRegistrationEndPolicy,
            )
          ) {
            message.textContent = "Please select valid registration settings.";

            return;
          }

          // VALIDATE BREAK SETTINGS

          if (
            newIncludeBreak &&
            (!Number.isInteger(newBreakDuration) ||
              newBreakDuration < 1 ||
              !["everyGroup", "afterGroups"].includes(newBreakFrequency) ||
              (newBreakFrequency === "afterGroups" &&
                (!Number.isInteger(newGroupsBeforeBreak) ||
                  newGroupsBeforeBreak < 2)))
          ) {
            message.textContent = "Please enter valid break settings.";

            return;
          }

          try {
            saveButton.disabled = true;
            saveButton.textContent = "Saving...";

            // GET THE EXISTING PROMOTION

            const promotionRef = doc(
              db,
              "sellers",
              user.uid,
              "promotions",
              selectedPromotionId,
            );

            const existingPromotionSnap = await getDoc(promotionRef);

            if (!existingPromotionSnap.exists()) {
              message.textContent = "This promotion could not be found.";

              return;
            }

            const existingPromotion = existingPromotionSnap.data();

            const previousMode =
              existingPromotion.registrationMode || "automatic";

            // PRESERVE OR RESET MANUAL STATUS

            let newManualOverride = null;

            if (newRegistrationMode === "manual") {
              if (previousMode === "manual") {
                newManualOverride =
                  existingPromotion.manualRegistrationOverride || "closed";
              } else {
                newManualOverride = "closed";
              }
            }

            // UPDATE FIRESTORE

            await updateDoc(promotionRef, {
              promotionName: newName,

              promoID: newPromoID,

              registrationStartDate: newRegistrationStartDate,

              registrationOpeningTime: newRegistrationOpeningTime,

              registrationClosingTime: newRegistrationClosingTime,

              promotionStartDate: newPromotionStartDate,

              promotionDays: newPromotionDays,

              startingTime: newStartingTime,

              endingTime: newEndingTime,

              registrationMode: newRegistrationMode,

              manualRegistrationOverride: newManualOverride,

              registrationEndPolicy: newRegistrationEndPolicy,

              arrivalMinutesBefore: newArrivalMinutesBefore,

              customersPerGroup: newCustomers,

              hoursPerGroup: newHours,

              includeBreak: newIncludeBreak,

              breakDuration: newBreakDuration,

              breakFrequency: newBreakFrequency,

              groupsBeforeBreak: newGroupsBeforeBreak,
            });

            message.textContent = "Promotion updated successfully!";

            await loadPromotions();

            setTimeout(closePromotionModal, 700);
          } catch (error) {
            console.error("Promotion update error:", error);

            message.textContent =
              "Could not update promotion: " + error.message;
          } finally {
            saveButton.disabled = false;
            saveButton.textContent = "Save Changes";
          }
        });

        // ==========================================
        // SAVE BRANCH EDITS
        // ==========================================

        editBranchForm.addEventListener("submit", async function (event) {
          event.preventDefault();

          const message = document.getElementById("editBranchMessage");

          const saveButton = document.getElementById("saveBranchChanges");

          if (!selectedBranchId) return;

          const newName = document
            .getElementById("editBranchName")
            .value.trim();

          const newAddress = document
            .getElementById("editBranchAddress")
            .value.trim();

          const newCapacity = Number(
            document.getElementById("editBranchCapacity").value,
          );

          if (
            !newName ||
            !newAddress ||
            !Number.isInteger(newCapacity) ||
            newCapacity < 1
          ) {
            message.textContent = "Please enter valid branch details.";

            return;
          }

          try {
            saveButton.disabled = true;
            saveButton.textContent = "Saving...";

            await updateDoc(
              doc(db, "sellers", user.uid, "branches", selectedBranchId),
              {
                branchName: newName,
                branchAddress: newAddress,
                branchCapacity: newCapacity,
              },
            );

            message.textContent = "Branch updated successfully!";

            await loadBranches();
            await loadBranchCheckboxes();

            setTimeout(closeBranchModal, 700);
          } catch (error) {
            console.error("Branch update error:", error);

            message.textContent = "Could not update branch: " + error.message;
          } finally {
            saveButton.disabled = false;
            saveButton.textContent = "Save Changes";
          }
        });

        // ==========================================
        // LOAD REGISTRATIONS
        // ==========================================

        const registrationsRef = collection(db, "registrations");

        const registrationsQuery = query(
          registrationsRef,
          where("sellerId", "==", user.uid),
        );

        const registrationsSnap = await getDocs(registrationsQuery);

        analyticsRegistrations = [];

        registrationsSnap.forEach(function (registrationDoc) {
          analyticsRegistrations.push({
            id: registrationDoc.id,
            ...registrationDoc.data(),
          });
        });

        // ==========================================
        // LOAD TICKETS FROM EACH PROMOTION
        // ==========================================

        analyticsTickets = [];

        for (const promotion of analyticsPromotions) {
          const ticketsRef = collection(
            db,
            "sellers",
            user.uid,
            "promotions",
            promotion.id,
            "tickets",
          );

          const ticketsSnap = await getDocs(ticketsRef);

          ticketsSnap.forEach(function (ticketDoc) {
            analyticsTickets.push({
              id: ticketDoc.id,
              ...ticketDoc.data(),
              promotionId: promotion.id,
            });
          });
        }

        // ==========================================
        // POPULATE PROMOTION FILTER
        // ==========================================

        analyticsPromotionFilter.innerHTML =
          '<option value="all">All Promotions</option>';

        analyticsPromotions.forEach(function (promotion) {
          const option = document.createElement("option");

          option.value = promotion.id;
          option.textContent = promotion.promotionName;

          analyticsPromotionFilter.appendChild(option);
        });

        // ==========================================
        // POPULATE BRANCH FILTER
        // ==========================================

        analyticsBranchFilter.innerHTML =
          '<option value="all">All Branches</option>';

        analyticsBranches.forEach(function (branch) {
          const option = document.createElement("option");

          option.value = branch.id;
          option.textContent = branch.branchName;

          analyticsBranchFilter.appendChild(option);
        });

        // ==========================================
        // ANALYTICS FILTER EVENTS
        // ==========================================

        analyticsPromotionFilter.onchange = displayAnalytics;
        analyticsBranchFilter.onchange = displayAnalytics;

        // CONNECT THE ANALYTICS TIME INTERVAL SELECTOR

        redrawAnalyticsRegistrationChart = displayAnalytics;

        const analyticsIntervalSelector = document.getElementById(
          "analyticsRegistrationInterval",
        );

        if (analyticsIntervalSelector) {
          analyticsIntervalSelector.value = registrationTimeInterval;

          analyticsIntervalSelector.onchange = function () {
            setRegistrationInterval(this.value);
          };
        }

        // DISPLAY ANALYTICS AFTER DATA HAS LOADED

        displayAnalytics();

        console.log("Analytics data loaded successfully.");
      } catch (error) {
        console.error("Analytics loading error:", error);

        showDashboardMessage(
          "Could not load analytics data. Please refresh.",
          "error",
        );
      }
    }

    // ==========================================
    // INITIAL LOAD - SELLER DASHBOARD
    // ==========================================

    await Promise.all([
      loadBranches(),
      loadBranchCheckboxes(),
      loadPromotions(),
      loadRegistrations(),
      loadAnalyticsData(),
    ]);

    console.log("Seller dashboard initialized successfully.");
  } catch (error) {
    console.error("Seller dashboard initialization error:", error);
    showDashboardMessage(
      "Could not initialize the seller dashboard. Please refresh.",
      "error",
    );
  }
});