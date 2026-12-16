import { auth, db } from "./firebase.js";

import {
  signInWithEmailAndPassword,
  signOut,
  reload,
} from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import {
  doc,
  getDoc,
  collection,
  getDocs,
  query,
  where,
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

  let signedIn = false;

  try {
    const result = await signInWithEmailAndPassword(auth, email, password);

    const user = result.user;
    signedIn = true;

    await reload(user);

    if (!user.emailVerified) {
      throw new Error(
        "Your email has not been verified. Please check your inbox and click the verification link before signing in.",
      );
    }

    const staffRef = doc(db, "staffProfiles", user.uid);
    const staffSnap = await getDoc(staffRef);

    if (!staffSnap.exists()) {
      throw new Error("This account is not registered as QLess staff.");
    }

    const staffData = staffSnap.data();

    if (staffData.role !== "staff") {
      throw new Error(
        "You do not have permission to access the staff dashboard.",
      );
    }

    // Reject deactivated staff accounts.
    // Older profiles without a status are temporarily treated as active.

    if (staffData.status && staffData.status !== "active") {
      throw new Error(
        "Your staff account is inactive. Please contact your seller.",
      );
    }

    // Check for at least one active assignment.

    const assignmentsRef = collection(
      db,
      "staffProfiles",
      user.uid,
      "assignments",
    );

    const activeAssignmentsQuery = query(
      assignmentsRef,
      where("active", "==", true),
    );

    const assignmentsSnap = await getDocs(activeAssignmentsQuery);

    const hasValidAssignment = assignmentsSnap.docs.some(
      function (assignmentDoc) {
        const assignment = assignmentDoc.data();

        return (
          assignment.sellerId === staffData.sellerId &&
          typeof assignment.promotionId === "string" &&
          typeof assignment.branchId === "string"
        );
      },
    );

    if (!hasValidAssignment) {
      throw new Error(
        "Your account has no active promotion and branch assignments. Please contact your seller.",
      );
    }

    loginMessage.style.color = "green";
    loginMessage.textContent = "Login successful!";

    window.location.href = "staff-dashboard.html";
  } catch (error) {
    console.error("Staff login error:", error);

    if (signedIn) {
      try {
        await signOut(auth);
      } catch (signOutError) {
        console.error("Sign out error:", signOutError);
      }
    }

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
