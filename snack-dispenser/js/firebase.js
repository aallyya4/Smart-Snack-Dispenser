import { initializeApp } from "https://www.gstatic.com/firebasejs/13.2.0/firebase-app.js";
import { getAuth, signInAnonymously } from "https://www.gstatic.com/firebasejs/13.2.0/firebase-auth.js";
import { getDatabase, ref, onValue, get, set, remove, runTransaction, serverTimestamp } from "https://www.gstatic.com/firebasejs/13.2.0/firebase-database.js";

const firebaseConfig = {
  apiKey: "AIzaSyBhoAYuwRrbKktYt63xqhV9DaQxu_yvaAw",
  authDomain: "smart-snack-dispenser-76b56.firebaseapp.com",
  databaseURL: "https://smart-snack-dispenser-76b56-default-rtdb.asia-southeast1.firebasedatabase.app",
  projectId: "smart-snack-dispenser-76b56",
  storageBucket: "smart-snack-dispenser-76b56.firebasestorage.app",
  messagingSenderId: "1089259157331",
  appId: "1:1089259157331:web:d473399eb8b99a7afed3a6"
};

const app = initializeApp(firebaseConfig);
const auth = getAuth(app);
const db = getDatabase(app);

// Login anonim otomatis. Hasilnya: objek user (punya .uid).
export const ready = signInAnonymously(auth).then((cred) => cred.user);

// Dengarkan perubahan data secara real-time.
export function dengar(path, cb, onError) {
  return onValue(ref(db, path), (snap) => cb(snap.val()), onError || console.error);
}

// Baca sekali, tulis, dan hapus data.
export const baca = async (path) => (await get(ref(db, path))).val();
export const tulis = (path, nilai) => set(ref(db, path), nilai);
export const hapus = (path) => remove(ref(db, path));

// Cap waktu dari server Firebase (dipakai aturan keamanan untuk waktuPesan).
export const cap = () => serverTimestamp();

// Naikkan penghitung nomor transaksi 1 angka dengan aman, lalu kembalikan angka barunya.
export async function tambahNomor() {
  const hasil = await runTransaction(ref(db, "penghitung/nomor"), (sekarang) => (sekarang || 0) + 1);
  if (!hasil.committed) throw new Error("Gagal mengambil nomor transaksi");
  return hasil.snapshot.val();
}

export { auth, db };