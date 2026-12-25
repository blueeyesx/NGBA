# NGBA native — mGBA 0.10.5 untuk Symbian S60 3rd Edition FP1/FP2 (tanpa Qt)

Aplikasi Avkon murni (EXE C++ Symbian). Tidak memakai Qt, hanya Open C (libc/libm) untuk core mGBA.

## Build
`bldmake bldfiles && abld build gcce urel` lalu `makesis group\NGBA.pkg` dan tanda tangan. Sumber di `src/`, core di `mgba/`.
Open C harus terpasang di SDK (header stdapis) dan di ponsel.

## Struktur
- `src/ngba_app.*` — lapisan Symbian: app/AppUi, kontrol layar penuh, teks (CFbsBitGc), orientasi, timer, pemindai ROM + sampul (CImageDecoder), penyimpanan pengaturan.
- `src/ui_engine.*`, `src/canvas.*` — desain UI Anda (coverflow, menu, overlay) digambar ulang secara portabel ke buffer RGB565 dengan bentuk beranti-alias.
- `src/emu.*`, `src/ngba_glue.*` — core mGBA, frameskip, audio ring, state. `src/audio_symbian.cpp` — CMdaAudioOutputStream.
- `src/filters.*` — None, Bilinear, Scanlines, Scanlines Vivid, Vivid, GBA Color, Grayscale, Scale2x, Scale3x.

## Folder & tombol
ROM: `E:\GBA\` (juga `roms`, `F:\GBA\`, `C:\Data\GBA\`). Save/state: `<folder GBA>\saves`, BIOS opsional `gba_bios.bin` di `<folder GBA>\bios`.
Pengaturan: `C:\Data\NGBA\settings.ini`. Tombol bawaan: D-pad/2468, Tengah/5/Enter=A, 7/0/Z=B, 1=L, 3=R, * / Spasi=Start, # / Shift=Select; menu = C/Backspace atau soft key.

## Orientasi layar (Video >)
Auto, Landscape, Potret, Landscape Terbalik, Potret Terbalik. Auto/Landscape/Potret memakai orientasi sistem; "Terbalik" memutar gambar 180 derajat di aplikasi dan menukar arah D-pad.

## Status
Diuji di komputer: core+glue (jalan, audio, state), filter, dan penggambaran UI (coverflow/menu) ke gambar. BELUM dikompilasi dengan SDK Symbian dan belum dicoba di ponsel.
