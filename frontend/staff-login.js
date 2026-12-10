import { auth, db } from "./firebase.js";

import {
  signInWithEmailAndPassword,
  signOut,
  reload,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  doc,
  getDoc,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

const staffLoginForm = document.getElementById("staffLoginForm");
const staffEmail = document.getElementById("staffEmail");
const staffPassword = document.getElementById("staffPassword");
const loginBtn = document.getElementById("loginBtn");
const loginMessage = document.getElementById("loginMessage");

staffLoginForm.addEventListener("submit", async function (event) {
  event.preventDefault();

  const email = staffEmail.value.trim();
  const password = staffPassword.value;

  loginBtn.disabled = true;
  loginMessage.style.color = "";
  loginMessage.textContent = "Signing in...";

  try {
    // Sign in using Firebase authentication.

    const result = await signInWithEmailAndPassword(auth, email, password);

    const user = result.user;

    // Refresh the user's verification status.

    await reload(user);

    // Check email verification.

    if (!user.emailVerified) {
      await signOut(auth);

      throw new Error(
        "Your email has not been verified. Please check your inbox and click the verification link before signing in.",
      );
    }

    // Check whether this account has a staff profile.

    const staffRef = doc(db, "staffProfiles", user.uid);

    const staffSnap = await getDoc(staffRef);

    if (!staffSnap.exists()) {
      await signOut(auth);

      throw new Error("This account is not registered as QLess staff.");
    }

    const staffData = staffSnap.data();

    // Check staff role.

    if (staffData.role !== "staff") {
      await signOut(auth);

      throw new Error(
        "You do not have permission to access the staff dashboard.",
      );
    }

    // Login successful.

    loginMessage.style.color = "green";
    loginMessage.textContent = "Login successful!";

    window.location.href = "staff-dashboard.html";
  } catch (error) {
    console.error("Staff login error:", error);

    loginMessage.style.color = "red";

    if (error.code === "auth/invalid-credential") {
      loginMessage.textContent = "Incorrect email or password.";
    } else if (error.code === "auth/too-many-requests") {
      loginMessage.textContent =
        "Too many login attempts. Please try again later.";
    } else if (error.code === "auth/network-request-failed") {
      loginMessage.textContent =
        "Network error. Please check your internet connection.";
    } else {
      loginMessage.textContent = error.message;
    }
  } finally {
    loginBtn.disabled = false;
  }
});
