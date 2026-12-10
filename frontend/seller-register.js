import { auth, db } from "./firebase.js";

import {
  createUserWithEmailAndPassword,
  updateProfile,
  sendEmailVerification,
  onAuthStateChanged,
  reload,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  doc,
  setDoc,
  serverTimestamp,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

// ==========================================
// HTML ELEMENTS
// ==========================================

const form = document.getElementById("sellerRegisterForm");

const message = document.getElementById("registerMessage");

const registerBtn = document.getElementById("registerBtn");

// ==========================================
// DISPLAY MESSAGE
// ==========================================

function showMessage(text, success = false) {
  message.textContent = text;
  message.style.color = success ? "green" : "red";
}

// ==========================================
// CHECK RETURN AFTER EMAIL VERIFICATION
// ==========================================

const urlParams = new URLSearchParams(window.location.search);

if (urlParams.get("verification") === "success") {
  const user = auth.currentUser;

  if (user) {
    reload(user)
      .then(function () {
        if (auth.currentUser && auth.currentUser.emailVerified) {
          showMessage("Email verified. Sign in.", true);
        } else {
          showMessage("Email not verified. Please check your inbox.");
        }
      })
      .catch(function (error) {
        console.error("Verification status error:", error);

        showMessage(
          "Could not check your verification status. Please try again.",
        );
      });
  } else {
    showMessage("Verification processed. Please sign in.", true);
  }
}

// ==========================================
// SEND EMAIL VERIFICATION
// ==========================================

async function sendVerificationEmail(user) {
  const signInUrl = new URL("seller-login.html", window.location.href);

  signInUrl.searchParams.set("accountCreated", "success");

  const actionCodeSettings = {
    url: signInUrl.toString(),
    handleCodeInApp: false,
  };
  await sendEmailVerification(user, actionCodeSettings);
}

// ==========================================
// SELLER REGISTRATION
// ==========================================

form.addEventListener("submit", async function (event) {
  event.preventDefault();

  const name = document.getElementById("sellerName").value.trim();

  const business = document.getElementById("businessName").value.trim();

  const email = document
    .getElementById("sellerEmail")
    .value.trim()
    .toLowerCase();

  const password = document.getElementById("sellerPassword").value;

  const confirmPassword = document.getElementById("confirmPassword").value;

  // ======================================
  // VALIDATION
  // ======================================

  if (!name || !business || !email) {
    showMessage("Please complete all required fields.");

    return;
  }

  if (password.length < 6) {
    showMessage("Your password must contain at least 6 characters.");

    return;
  }

  if (password !== confirmPassword) {
    showMessage("Passwords do not match.");

    return;
  }

  try {
    registerBtn.disabled = true;

    registerBtn.textContent = "Creating Account...";

    // ======================================
    // CREATE FIREBASE AUTH ACCOUNT
    // ======================================

    const result = await createUserWithEmailAndPassword(auth, email, password);

    // ======================================
    // UPDATE SELLER DISPLAY NAME
    // ======================================

    await updateProfile(result.user, {
      displayName: name,
    });

    // ======================================
    // SAVE SELLER PROFILE IN FIRESTORE
    // ======================================

    await setDoc(doc(db, "sellers", result.user.uid), {
      ownerId: result.user.uid,

      fullName: name,

      businessName: business,

      email: email,

      role: "seller",

      createdAt: serverTimestamp(),
    });

    // ======================================
    // SEND VERIFICATION EMAIL
    // ======================================

    registerBtn.textContent = "Sending Verification Email...";

    await sendVerificationEmail(result.user);

    showMessage("Verification email sent. Check your inbox.", true);

    console.log("Seller profile saved:", result.user.uid);

    // Lock form while waiting for verification

    form.querySelectorAll("input").forEach(function (input) {
      input.readOnly = true;
    });

    registerBtn.textContent = "Verification Email Sent";

    registerBtn.disabled = true;
  } catch (error) {
    console.error("Seller registration error:", error);

    let errorMessage = error.message;

    if (error.code === "auth/email-already-in-use") {
      errorMessage = "Email already in use.";
    } else if (error.code === "auth/weak-password") {
      errorMessage =
        "Your password is too weak. Please choose a stronger password.";
    } else if (error.code === "auth/invalid-email") {
      errorMessage = "Please enter a valid email address.";
    }

    showMessage("Registration error: " + errorMessage);

    registerBtn.disabled = false;

    registerBtn.textContent = "Create Account";
  }
});

// ==========================================
// CHECK AUTHENTICATION STATE
// ==========================================

onAuthStateChanged(auth, async function (user) {
  if (!user) {
    return;
  }

  try {
    await reload(user);

    if (auth.currentUser && auth.currentUser.emailVerified) {
      const verificationParam = new URLSearchParams(window.location.search).get(
        "verification",
      );

      if (verificationParam === "success") {
        showMessage("Email verified. Please sign in.", true);
      }
    }
  } catch (error) {
    console.error("Could not refresh seller verification status:", error);
  }
});
