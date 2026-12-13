import { auth, db, staffAuth } from "./firebase.js";

import {
  onAuthStateChanged,
  createUserWithEmailAndPassword,
  sendEmailVerification,
  signOut,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  doc,
  getDoc,
  collection,
  getDocs,
  setDoc,
  serverTimestamp,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

async function sendStaffVerificationEmail(staffUser) {
  await sendEmailVerification(staffUser, {
    url: `${window.location.origin}/staff-login.html`,
    handleCodeInApp: false,
  });
}
// ==========================================
// HTML ELEMENTS
// ==========================================

const staffRegisterForm = document.getElementById("staffRegisterForm");

const staffName = document.getElementById("staffName");

const staffEmail = document.getElementById("staffEmail");

const staffPassword = document.getElementById("staffPassword");

const staffBranch = document.getElementById("staffBranch");

const sellerAccountInfo = document.getElementById("sellerAccountInfo");

const registerBtn = document.getElementById("registerBtn");

const registerMessage = document.getElementById("registerMessage");

let currentSeller = null;

// ==========================================
// DISPLAY MESSAGE
// ==========================================

function showMessage(text, success = false) {
  registerMessage.textContent = text;

  registerMessage.style.color = success ? "green" : "red";
}

// ==========================================
// CHECK RETURN AFTER EMAIL VERIFICATION
// ==========================================

const urlParams = new URLSearchParams(window.location.search);

if (urlParams.get("verification") === "success") {
  showMessage("Email verified successfully. Sign in to continue.", true);
}

// ==========================================
// LOAD SELLER AND VERIFY ROLE
// ==========================================

onAuthStateChanged(auth, async function (user) {
  if (!user) {
    sellerAccountInfo.textContent = "Please sign in as a manager first.";

    registerBtn.disabled = true;

    return;
  }

  try {
    const sellerRef = doc(db, "sellers", user.uid);

    const sellerSnap = await getDoc(sellerRef);

    if (!sellerSnap.exists() || sellerSnap.data().role !== "seller") {
      sellerAccountInfo.textContent = "Only sellers can create staff accounts.";

      registerBtn.disabled = true;

      return;
    }

    currentSeller = user;

    sellerAccountInfo.textContent = user.email || "Verified seller";

    await loadSellerBranches(user.uid);
  } catch (error) {
    console.error("Seller verification error:", error);

    sellerAccountInfo.textContent = "Could not verify seller account.";

    registerBtn.disabled = true;
  }
});

// ==========================================
// LOAD SELLER BRANCHES
// ==========================================

async function loadSellerBranches(sellerId) {
  try {
    staffBranch.innerHTML = '<option value="">Select a branch</option>';

    const branchesRef = collection(db, "sellers", sellerId, "branches");

    const branchSnapshot = await getDocs(branchesRef);

    if (branchSnapshot.empty) {
      staffBranch.innerHTML = '<option value="">No branches available</option>';

      registerBtn.disabled = true;

      return false;
    }

    branchSnapshot.forEach(function (branchDoc) {
      const branch = branchDoc.data();

      const option = document.createElement("option");

      option.value = branchDoc.id;

      option.textContent = branch.branchName;

      staffBranch.appendChild(option);
    });

    registerBtn.disabled = false;

    return true;
  } catch (error) {
    console.error("Branch loading error:", error);

    staffBranch.innerHTML = '<option value="">Could not load branches</option>';

    registerBtn.disabled = true;

    return false;
  }
}

// ==========================================
// SEND STAFF VERIFICATION EMAIL
// ==========================================

async function sendVerificationEmail(user) {
  const signInUrl = new URL("staff-login.html", window.location.href);

  signInUrl.searchParams.set("accountCreated", "success");

  const actionCodeSettings = {
    url: signInUrl.toString(),
    handleCodeInApp: false,
  };

  await sendEmailVerification(user, actionCodeSettings);
}

// ==========================================
// REGISTER STAFF ACCOUNT
// ==========================================

staffRegisterForm.addEventListener("submit", async function (event) {
  event.preventDefault();

  if (!currentSeller) {
    showMessage("Please sign in as a seller first.");

    return;
  }

  const fullName = staffName.value.trim();

  const email = staffEmail.value.trim().toLowerCase();

  const password = staffPassword.value;

  const branchId = staffBranch.value;

  // ======================================
  // VALIDATE DETAILS
  // ======================================

  if (!fullName || !email || !password || !branchId) {
    showMessage("Please complete all fields.");

    return;
  }

  if (password.length < 6) {
    showMessage("Password must contain at least 6 characters.");

    return;
  }

  registerBtn.disabled = true;

  registerBtn.textContent = "Creating Account...";

  registerMessage.textContent = "Creating staff account...";

  try {
    // ======================================
    // VERIFY SELECTED BRANCH
    // ======================================

    const branchRef = doc(
      db,
      "sellers",
      currentSeller.uid,
      "branches",
      branchId,
    );

    const branchSnap = await getDoc(branchRef);

    if (!branchSnap.exists()) {
      throw new Error("Selected branch was not found.");
    }

    const branchName = branchSnap.data().branchName;

    // ======================================
    // CREATE STAFF FIREBASE ACCOUNT
    // ======================================

    const result = await createUserWithEmailAndPassword(
      staffAuth,
      email,
      password,
    );

    const staffCredential = result.user;

    // ======================================
    // SAVE STAFF PROFILE IN FIRESTORE
    // ======================================

    await setDoc(doc(db, "staffProfiles", staffCredential.uid), {
      staffId: staffCredential.uid,

      staffName: fullName,

      email: email,

      sellerId: currentSeller.uid,

      branchId: branchId,

      branchName: branchName,

      role: "staff",

      createdAt: serverTimestamp(),
    });

    // ======================================
    // SEND STAFF VERIFICATION EMAIL
    // ======================================

    registerBtn.textContent = "Sending Verification Email...";

    let verificationSent = false;

    try {
      await sendStaffVerificationEmail(staffCredential);

      verificationSent = true;
    } catch (emailError) {
      console.error("Staff verification email error:", emailError);
    }

    // ======================================
    // SIGN OUT SECONDARY AUTH ONLY
    // ======================================

    await signOut(staffAuth);

    // ======================================
    // RESET REGISTRATION FORM
    // ======================================

    staffRegisterForm.reset();

    await loadSellerBranches(currentSeller.uid);

    // ======================================
    // DISPLAY RESULT
    // ======================================

    if (verificationSent) {
      showMessage("Verification email sent. Check your inbox.", true);
    } else {
      showMessage("Failed to send verification email.");
    }
  } catch (error) {
    console.error("Staff registration error:", error);

    showMessage("Could not create staff account: " + error.message);

    // Clear secondary session if necessary

    if (staffAuth.currentUser) {
      try {
        await signOut(staffAuth);
      } catch (signOutError) {
        console.error("Staff sign-out error:", signOutError);
      }
    }
  } finally {
    registerBtn.textContent = "Create Staff Account";

    // Only enable if a seller and available branch exist

    if (currentSeller && staffBranch.options.length > 1) {
      registerBtn.disabled = false;
    }
  }
});
