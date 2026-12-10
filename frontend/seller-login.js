import { auth } from "./firebase.js";

import {
  signInWithEmailAndPassword,
  signOut,
  reload,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

const form = document.getElementById("sellerLoginForm");
const message = document.getElementById("loginMessage");
const loginBtn = document.getElementById("loginBtn");

form.addEventListener("submit", async function (event) {
  event.preventDefault();

  const email = document.getElementById("sellerEmail").value.trim();
  const password = document.getElementById("sellerPassword").value;

  try {
    loginBtn.disabled = true;
    loginBtn.textContent = "Signing In...";

    message.textContent = "Checking your account...";
    message.style.color = "";

    // Sign in to Firebase.

    const result = await signInWithEmailAndPassword(auth, email, password);

    const user = result.user;

    // Refresh verification status.

    await reload(user);

    // Require email verification.

    if (!user.emailVerified) {
      await signOut(auth);

      throw new Error("Email not verified. Please check your inbox.");
    }

    message.textContent = "Login successful!";
    message.style.color = "green";

    window.location.href = "seller.html";
  } catch (error) {
    console.error(error);

    message.style.color = "red";

    if (error.code === "auth/invalid-credential") {
      message.textContent = "Invalid email or password.";
    } else if (error.code === "auth/too-many-requests") {
      message.textContent = "Too many login attempts. Please try again later.";
    } else if (error.code === "auth/network-request-failed") {
      message.textContent =
        "Network error. Please check your internet connection.";
    } else {
      message.textContent = error.message;
    }
  } finally {
    loginBtn.disabled = false;
    loginBtn.textContent = "Sign In";
  }
});
