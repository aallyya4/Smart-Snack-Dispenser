# Smart Snack Dispenser (front end)

## Cara menjalankan di VS Code
1. Buka folder `snack-dispenser` di VS Code (File > Open Folder).
2. Pasang ekstensi **Live Server** (Ritwick Dey), klik kanan `index.html` > **Open with Live Server**.
   Atau cukup klik dua kali `index.html` di browser, tidak butuh server maupun internet.

## Struktur
```
snack-dispenser/
  index.html          kerangka halaman
  css/style.css       font Poppins + gaya dasar stage 1440x900
  js/data.js          markup tiap layar + SVG snack
  js/app.js           state, navigasi, harga, timer, proses otomatis
  assets/fonts/       Poppins 400 / 600 / 700 (woff2)
```

## Pintasan layar khusus (tambahkan di alamat)
`#batal`  Pembayaran Dibatalkan, `#timeout`  Waktu Habis, `#error`  Kesalahan Sistem

Harga dan batas ada di `js/app.js` (`PR`, serta pengecekan 10/200/400 gram di objek `A`).
