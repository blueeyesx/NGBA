# NGBA — Emulator GBA untuk Nokia S60v3

NGBA adalah emulator Game Boy Advance native (tanpa Qt) untuk Symbian S60 3rd Edition FP1 dan FP2, dengan core **gpSP** dan tampilan cover-flow.

Dipakai di Nokia N95 8GB (FP1) dan Nokia E72 (FP2).

## Fitur

- Daftar game bergaya cover-flow dengan gambar sampul
- Simpan/muat state dengan beberapa slot
- Filter: Nearest-neighbor, Bilinear, Scanlines, Scanlines Vivid, Vivid, GBA Color, Grayscale, Scale2x, Scale3x (biasa dan Cepat), FSR1 Ringan, FSR1 Cepat, Tajam Halus
- Orientasi layar: Auto, Landscape, Potret, Landscape Terbalik, Potret Terbalik
- Frameskip (manual dan Auto), Kunci FPS, pengatur kecepatan emulasi
- Audio dengan pilihan laju suara dan WSOLA
- Atur ulang tombol, 3 tombol Turbo, dan 3 tombol Hold
- Tombol media N95 8GB (lewat paket tambahan TombolMusik)
- Dynarec (uji coba, bawaan OFF)

## Pemasangan

1. Pastikan Open C (libc) sudah terpasang di ponsel.
2. Pasang SIS sesuai versi ponsel:
   - `NGBA-S60v3-FP1.sis`, misalnya untuk N95 8GB
   - `NGBA-S60v3-FP2.sis`, misalnya untuk E72
3. Opsional, untuk tombol media: pasang `NGBA-TombolMusik-FP1.sis` atau `-FP2.sis`. **Butuh ponsel yang sudah di-hack** karena plugin meminta capability sistem.

## Menambah game

| Isi | Lokasi |
|---|---|
| ROM (`.gba`, `.agb`) | `E:\GBA\` atau `E:\GBA\roms\` (juga `F:\GBA\`, `C:\Data\GBA\`) |
| Sampul | Nama sama dengan ROM (`.png`, `.jpg`, `.jpeg`, `.bmp`, `.gif`), di folder ROM, `covers\`, atau `cover\` |
| Save dan state | `saves\` di folder GBA |
| BIOS (opsional) | `bios\gba_bios.bin` di folder GBA |

BIOS pengganti sudah tertanam, jadi `gba_bios.bin` tidak wajib. ROM game tidak disertakan.

## Tombol bawaan

| GBA | Tombol ponsel |
|---|---|
| Arah | D-pad atau 2/4/6/8 |
| A | Tengah, 5, Enter |
| B | 7, 0 |
| L / R | 1 / 3 |
| Start | * atau Spasi |
| Select | # atau Shift |
| Menu emulator | C/Backspace atau soft key |

Semua aksi bisa diubah di **Menu > Atur tombol**. Jika **Tombol Filter #/J** aktif, `#` atau `J` mengganti filter saat bermain.

## Tips performa

- Pilih filter Nearest-neighbor atau Frameskip Auto jika game tersendat.
- Biarkan **Penulisan Log** OFF, karena ON bisa menurunkan FPS.

## Jika ada masalah

Aktifkan **Penulisan Log**, ulangi masalahnya, lalu ambil `E:\GBA\log\ngba.log` (cadangan: `C:\Data\NGBA\log\`).

Untuk tombol media, cari baris `DLL tombol musik: status`: `0` berhasil, `-1` DLL tidak ditemukan, `-46` ditolak karena izin.

## Build

Build berjalan otomatis lewat GitHub Actions (`.github/workflows/build-sis.yml`), atau jalankan manual dari tab **Actions**. Hasilnya ada di artifact `NGBA-S60v3-FP1-FP2`.

| Folder | Isi |
|---|---|
| `src/` | Aplikasi Symbian, UI, filter, audio |
| `gpsp/` | Core emulator |
| `group/`, `data/` | File proyek dan resource Symbian |
| `slide/` | Source plugin tombol media |
| `prebuilt/` | `ngbaslide.dll` siap pakai (toolchain CI gagal membuildnya) |

## Lisensi dan kredit

- **gpSP**: GPLv2, lihat `gpsp/COPYING`.
- **Plugin tombol media**: `slide/` dan `prebuilt/ngbaslide.dll` berasal dari PS1Emulator 1.4.1 (GPL-2.0).
- **FSR1**: berdasarkan AMD FidelityFX Super Resolution 1.0 (MIT).
- Kode asli NGBA: MIT, lihat `LICENSE`. Karena digabung dengan gpSP, binari NGBA didistribusikan menurut ketentuan GPLv2.
