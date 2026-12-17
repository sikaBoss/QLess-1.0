import { auth, db, staffAuth } from "./firebase.js";

import {
  onAuthStateChanged,
  createUserWithEmailAndPassword,
  sendEmailVerification,
  signOut,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  collection,
  doc,
  getDoc,
  getDocs,
  query,
  where,
  setDoc,
  updateDoc,
  writeBatch,
  serverTimestamp,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

// --------------------------------------------------
// ELEMENTS
// --------------------------------------------------

const staffForm = document.getElementById("staffForm");
const staffFullName = document.getElementById("staffFullName");
const staffEmail = document.getElementById("staffEmail");
const staffPassword = document.getElementById("staffPassword");
const staffPasswordGroup = document.getElementById("staffPasswordGroup");

const staffAssignmentOptions = document.getElementById(
  "staffAssignmentOptions",
);

const staffFormMessage = document.getElementById("staffFormMessage");
const staffList = document.getElementById("staffList");

const staffFormTitle = document.getElementById("staffFormTitle");
const staffFormDescription = document.getElementById("staffFormDescription");

const saveStaffBtn = document.getElementById("saveStaffBtn");
const cancelStaffEdit = document.getElementById("cancelStaffEdit");

// --------------------------------------------------
// PASSWORD VISIBILITY
// --------------------------------------------------

document.querySelectorAll(".toggle-password").forEach((button) => {
  button.addEventListener("click", () => {
    const passwordId = button.dataset.password;
    const passwordInput = document.getElementById(passwordId);

    if (!passwordInput) return;

    const isHidden = passwordInput.type === "password";

    passwordInput.type = isHidden ? "text" : "password";

    button.setAttribute(
      "aria-label",
      isHidden ? "Hide password" : "Show password",
    );

    button.setAttribute("aria-pressed", String(isHidden));
  });
});

// --------------------------------------------------
// STATE
// --------------------------------------------------

let sellerId = null;
let availableAssignments = [];
let editingStaffId = null;

// --------------------------------------------------
// MESSAGES
// --------------------------------------------------

function showFormMessage(message, type = "error") {
  staffFormMessage.textContent = message;
  staffFormMessage.style.color = type === "success" ? "green" : "red";
}

function clearFormMessage() {
  staffFormMessage.textContent = "";
}

// --------------------------------------------------
// LOAD AVAILABLE PROMOTIONS AND BRANCHES
// --------------------------------------------------

async function loadAvailableAssignments() {
  staffAssignmentOptions.textContent =
    "Loading available promotions and branches...";

  const branchesRef = collection(db, "sellers", sellerId, "branches");

  const promotionsRef = collection(db, "sellers", sellerId, "promotions");

  const [branchesSnap, promotionsSnap] = await Promise.all([
    getDocs(branchesRef),
    getDocs(promotionsRef),
  ]);

  const branches = branchesSnap.docs.map((branchDoc) => ({
    id: branchDoc.id,
    ...branchDoc.data(),
  }));

  const promotions = promotionsSnap.docs.map((promotionDoc) => ({
    id: promotionDoc.id,
    ...promotionDoc.data(),
  }));

  availableAssignments = [];

  promotions.forEach((promotion) => {
    const promotionBranchIds = Array.isArray(promotion.branchIds)
      ? promotion.branchIds
      : [];

    promotionBranchIds.forEach((branchId) => {
      const branch = branches.find((item) => item.id === branchId);

      // Only show branches actually attached to this promotion.
      if (!branch) return;

      availableAssignments.push({
        promotionId: promotion.id,
        promotionName:
          promotion.promotionName ||
          promotion.name ||
          promotion.promoID ||
          "Unnamed promotion",

        branchId: branch.id,
        branchName: branch.branchName || branch.name || "Unnamed branch",
      });
    });
  });

  renderAssignmentOptions();
}

function renderAssignmentOptions(selectedPairs = []) {
  staffAssignmentOptions.replaceChildren();

  if (availableAssignments.length === 0) {
    const message = document.createElement("p");
    message.textContent =
      "No promotion and branch combinations are available. Create a promotion and assign a branch first.";
    staffAssignmentOptions.appendChild(message);
    return;
  }

  const selectedSet = new Set(selectedPairs);

  availableAssignments.forEach((assignment, index) => {
    const pairValue = `${assignment.promotionId}::${assignment.branchId}`;

    const wrapper = document.createElement("label");
    wrapper.className = "staff-assignment-option";

    const checkbox = document.createElement("input");
    checkbox.type = "checkbox";
    checkbox.name = "staffAssignment";
    checkbox.value = pairValue;
    checkbox.checked = selectedSet.has(pairValue);

    const description = document.createElement("span");
    description.textContent = `${assignment.promotionName} — ${assignment.branchName}`;

    wrapper.append(checkbox, description);
    staffAssignmentOptions.appendChild(wrapper);
  });
}

function getSelectedAssignments() {
  return Array.from(
    staffAssignmentOptions.querySelectorAll(
      'input[name="staffAssignment"]:checked',
    ),
  ).map((checkbox) => {
    const [promotionId, branchId] = checkbox.value.split("::");

    return {
      promotionId,
      branchId,
    };
  });
}

// --------------------------------------------------
// RESET FORM
// --------------------------------------------------

function resetStaffForm() {
  editingStaffId = null;

  staffForm.reset();

  staffEmail.readOnly = false;
  staffPassword.required = true;
  staffPasswordGroup.hidden = false;

  staffFormTitle.textContent = "Register New Staff";

  staffFormDescription.textContent =
    "Create one account for an employee and select the promotions and branches they will manage.";

  saveStaffBtn.textContent = "Create Staff Account";
  cancelStaffEdit.hidden = true;

  renderAssignmentOptions();
  clearFormMessage();
}

// --------------------------------------------------
// CREATE OR UPDATE STAFF
// --------------------------------------------------

staffForm.addEventListener("submit", async (event) => {
  event.preventDefault();

  if (!sellerId) {
    showFormMessage("Your seller session is not ready. Please refresh.");
    return;
  }

  const fullName = staffFullName.value.trim();
  const email = staffEmail.value.trim().toLowerCase();
  const password = staffPassword.value;

  const selectedAssignments = getSelectedAssignments();

  if (!fullName || !email) {
    showFormMessage("Please enter the staff member's name and email.");
    return;
  }

  if (selectedAssignments.length === 0) {
    showFormMessage(
      "Please select at least one promotion and branch assignment.",
    );
    return;
  }

  saveStaffBtn.disabled = true;
    clearFormMessage();
    let successMessage = "";

  try {
    if (editingStaffId) {
      // --------------------------------------------
      // UPDATE EXISTING STAFF
      // --------------------------------------------

      const staffRef = doc(db, "staffProfiles", editingStaffId);

      await updateDoc(staffRef, {
        staffName: fullName,
        updatedAt: serverTimestamp(),
      });

      const assignmentsRef = collection(
        db,
        "staffProfiles",
        editingStaffId,
        "assignments",
      );

      const existingAssignmentsSnap = await getDocs(assignmentsRef);

      const selectedKeys = new Set(
        selectedAssignments.map(
          (item) => `${item.promotionId}::${item.branchId}`,
        ),
      );

      const batch = writeBatch(db);

      // Keep old assignments but deactivate ones that were unselected.
      existingAssignmentsSnap.forEach((assignmentDoc) => {
        const assignment = assignmentDoc.data();

        const key = `${assignment.promotionId}::${assignment.branchId}`;

        batch.set(
          assignmentDoc.ref,
          {
            active: selectedKeys.has(key),
            updatedAt: serverTimestamp(),
          },
          { merge: true },
        );
      });

      // Activate selected assignments or create new ones.
      selectedAssignments.forEach((assignment) => {
        const assignmentDocId = `${assignment.promotionId}_${assignment.branchId}`;

        const assignmentRef = doc(
          db,
          "staffProfiles",
          editingStaffId,
          "assignments",
          assignmentDocId,
        );

        batch.set(
          assignmentRef,
          {
            sellerId,
            promotionId: assignment.promotionId,
            branchId: assignment.branchId,
            active: true,
            updatedAt: serverTimestamp(),
          },
          { merge: true },
        );
      });

      await batch.commit();

      successMessage = "Staff details and assignments updated successfully.";
    } else {
      // --------------------------------------------
      // CREATE NEW STAFF ACCOUNT
      // --------------------------------------------

      if (password.length < 6) {
        showFormMessage(
          "The temporary password must contain at least 6 characters.",
        );
        return;
      }

      let newStaffUser = null;

      try {
        const credential = await createUserWithEmailAndPassword(
          staffAuth,
          email,
          password,
        );

        newStaffUser = credential.user;

        await sendEmailVerification(newStaffUser);

        const newStaffId = newStaffUser.uid;

        await setDoc(doc(db, "staffProfiles", newStaffId), {
          staffId: newStaffId,
          staffName: fullName,
          email,
          sellerId,
          role: "staff",
          status: "active",
          createdAt: serverTimestamp(),
        });

        const batch = writeBatch(db);

        selectedAssignments.forEach((assignment) => {
          const assignmentDocId = `${assignment.promotionId}_${assignment.branchId}`;

          const assignmentRef = doc(
            db,
            "staffProfiles",
            newStaffId,
            "assignments",
            assignmentDocId,
          );

          batch.set(assignmentRef, {
            sellerId,
            promotionId: assignment.promotionId,
            branchId: assignment.branchId,
            active: true,
            createdAt: serverTimestamp(),
          });
        });

        await batch.commit();

        await signOut(staffAuth);

        successMessage =
          "Staff account created successfully! A verification email has been sent to the staff member.";
      } catch (creationError) {
        console.error("Staff account creation error:", creationError);

        if (staffAuth.currentUser) {
          try {
            await signOut(staffAuth);
          } catch (signOutError) {
            console.error("Secondary sign-out error:", signOutError);
          }
        }

        throw creationError;
      }
    }

    resetStaffForm();

    try {
      await loadStaffList();
    } catch (listError) {
      console.error("Unable to refresh staff list:", listError);
    }

    showFormMessage(successMessage, "success");
  } catch (error) {
    console.error("Staff management error:", error);

    if (error.code === "auth/email-already-in-use") {
      showFormMessage(
        "This email already has a Firebase account. Use a different email address.",
      );
    } else if (error.code === "auth/weak-password") {
      showFormMessage("Please use a stronger temporary password.");
    } else if (error.code === "permission-denied") {
      showFormMessage(
        "Permission denied. Your Firestore security rules may need the staff-management updates.",
      );
    } else {
      showFormMessage(
        error.message || "Something went wrong. Please try again.",
      );
    }
  } finally {
    saveStaffBtn.disabled = false;
  }
});

// --------------------------------------------------
// LOAD STAFF MEMBERS
// --------------------------------------------------

async function loadStaffList() {
  staffList.textContent = "Loading staff members...";

  const staffQuery = query(
    collection(db, "staffProfiles"),
    where("sellerId", "==", sellerId),
  );

  const staffSnap = await getDocs(staffQuery);

  staffList.replaceChildren();

  const staffMembers = staffSnap.docs
    .map((staffDoc) => ({
      id: staffDoc.id,
      ...staffDoc.data(),
    }))
    .filter((staff) => staff.role === "staff");

  if (staffMembers.length === 0) {
    const emptyMessage = document.createElement("p");
    emptyMessage.textContent = "You have not registered any staff members yet.";
    staffList.appendChild(emptyMessage);
    return;
  }

  for (const staff of staffMembers) {
    const assignmentsSnap = await getDocs(
      collection(db, "staffProfiles", staff.id, "assignments"),
    );

    const activeAssignments = assignmentsSnap.docs.filter(
      (assignmentDoc) => assignmentDoc.data().active === true,
    );

    const card = document.createElement("div");
    card.className = "promotion-card staff-member-card";

    const details = document.createElement("div");

    const name = document.createElement("h3");
    name.textContent = staff.staffName || "Unnamed staff member";

    const email = document.createElement("p");
    email.textContent = staff.email || "";

    const status = document.createElement("p");
    status.textContent = `Account: ${staff.status === "inactive" ? "Inactive" : "Active"}`;

    const assignmentCount = document.createElement("p");
    assignmentCount.textContent = `Active assignments: ${activeAssignments.length}`;

    details.append(name, email, status, assignmentCount);

    const actions = document.createElement("div");
    actions.className = "form-actions";

    const editButton = document.createElement("button");
    editButton.type = "button";
    editButton.className = "secondary-btn";
    editButton.textContent = "Edit";
    editButton.addEventListener("click", () => {
      editStaff(staff, assignmentsSnap);
    });

    const statusButton = document.createElement("button");
    statusButton.type = "button";
    statusButton.className = "secondary-btn";

    const isInactive = staff.status === "inactive";

    statusButton.textContent = isInactive ? "Reactivate" : "Deactivate";

    statusButton.addEventListener("click", () => {
      changeStaffStatus(staff.id, isInactive ? "active" : "inactive");
    });

    actions.append(editButton, statusButton);
    card.append(details, actions);
    staffList.appendChild(card);
  }
}

// --------------------------------------------------
// EDIT STAFF
// --------------------------------------------------

function editStaff(staff, assignmentsSnap) {
  editingStaffId = staff.id;

  staffFullName.value = staff.staffName || "";
  staffEmail.value = staff.email || "";

  // Email and password are not changed when editing.
  staffEmail.readOnly = true;
  staffPassword.value = "";
  staffPassword.required = false;
  staffPasswordGroup.hidden = true;

  staffFormTitle.textContent = "Edit Staff Member";

  staffFormDescription.textContent =
    "Update the staff member's name and promotion and branch assignments.";

  saveStaffBtn.textContent = "Save Changes";
  cancelStaffEdit.hidden = false;

  const selectedPairs = assignmentsSnap.docs
    .filter((assignmentDoc) => assignmentDoc.data().active === true)
    .map((assignmentDoc) => {
      const assignment = assignmentDoc.data();

      return `${assignment.promotionId}::${assignment.branchId}`;
    });

  renderAssignmentOptions(selectedPairs);
  clearFormMessage();

  staffForm.scrollIntoView({
    behavior: "smooth",
    block: "start",
  });
}

// --------------------------------------------------
// DEACTIVATE OR REACTIVATE STAFF
// --------------------------------------------------

async function changeStaffStatus(staffId, newStatus) {
  const action = newStatus === "inactive" ? "deactivate" : "reactivate";

  const confirmed = window.confirm(
    `Are you sure you want to ${action} this staff account?`,
  );

  if (!confirmed) return;

  try {
    await updateDoc(doc(db, "staffProfiles", staffId), {
      status: newStatus,
      updatedAt: serverTimestamp(),
    });

    await loadStaffList();
  } catch (error) {
    console.error("Staff status update error:", error);

    showFormMessage(
      error.message || "Unable to update the staff account status.",
    );
  }
}

// --------------------------------------------------
// CANCEL EDIT
// --------------------------------------------------

cancelStaffEdit.addEventListener("click", () => {
  resetStaffForm();
});

// --------------------------------------------------
// SELLER AUTHENTICATION
// --------------------------------------------------

onAuthStateChanged(auth, async (user) => {
  if (!user) {
    sellerId = null;
    return;
  }

  try {
    const sellerRef = doc(db, "sellers", user.uid);
    const sellerSnap = await getDoc(sellerRef);

    if (!sellerSnap.exists() || sellerSnap.data().role !== "seller") {
      sellerId = null;
      staffList.textContent = "Only a seller account can manage staff.";
      return;
    }

    sellerId = user.uid;

    await Promise.all([loadAvailableAssignments(), loadStaffList()]);
  } catch (error) {
    console.error("Staff management initialization error:", error);

    staffAssignmentOptions.textContent =
      "Unable to load promotions and branches.";

    staffList.textContent =
      "Unable to load staff members. Please refresh the page.";
  }
});
