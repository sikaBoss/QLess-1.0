import { initializeApp } from "https://www.gstatic.com/firebasejs/12.6.0/firebase-app.js";

import { getAuth } from "https://www.gstatic.com/firebasejs/12.6.0/firebase-auth.js";

import { getFirestore } from "https://www.gstatic.com/firebasejs/12.6.0/firebase-firestore.js";

import { getStorage } from "https://www.gstatic.com/firebasejs/12.6.0/firebase-storage.js";

// Your QLess Firebase configuration
const firebaseConfig = {
  apiKey: "AIzaSyCYfDw-KItuNOmEUSHTEXrFAOK8K4VhlCA",
  authDomain: "qless-8905c.firebaseapp.com",
  projectId: "qless-8905c",
  storageBucket: "qless-8905c.firebasestorage.app",
  messagingSenderId: "1020344102383",
  appId: "1:1020344102383:web:929d40652a4099a8eeda1a",
};

// Initialize Firebase
const app = initializeApp(firebaseConfig);

// Initialize Authentication
const auth = getAuth(app);

// Initialize Firestore
const db = getFirestore(app);

// Initialize Firebase Storage
const storage = getStorage(app);

// Secondary Authentication for creating staff accounts
const staffAuthApp = initializeApp(firebaseConfig, "staffAuthApp");

const staffAuth = getAuth(staffAuthApp);

export { app, auth, db, storage, staffAuth };
