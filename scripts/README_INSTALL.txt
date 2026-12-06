SelectiveHSL v1.0.0 — Clip Studio Paint EX Filter Plugin (Windows x64)
======================================================================

REQUIREMENTS
- Windows 10 / 11 (64-bit)
- Clip Studio Paint EX (Clip Studio Paint PRO, macOS, iPad, and Android do not
  support Windows .cpm filter plugins)
- Works on RGB and CMYK raster layers (destructive filter; not a correction layer)

OPTION A — AUTOMATIC INSTALL
1. Close Clip Studio Paint.
2. Extract this entire ZIP file to a folder.
3. Double-click Install_SelectiveHSL.cmd.
   (If Windows SmartScreen warns about an unsigned script, click "More info" ->
   "Run anyway", or use Option B below.)

OPTION B — MANUAL INSTALL (NO SCRIPTS)
1. Close Clip Studio Paint.
2. Press Win+R, paste the path below, and press Enter:
   %APPDATA%\CELSYSUserData\CELSYS\CLIPStudioModule\PlugIn\PAINT
   (If CELSYSUserData does not exist, use:
   %USERPROFILE%\Documents\CELSYS\CLIPStudioModule\PlugIn\PAINT)
3. Copy SelectiveHSL.cpm into that folder and start Clip Studio Paint EX.

WHERE TO FIND IT IN CLIP STUDIO PAINT EX
- English:  Filter > Tonal Correction > Selective HSL (by Color)
- Español:  Filtro > Corrección tonal > HSL selectivo (por color)
- 日本語:    フィルター > 色調補正 > 色域別 色相・彩度・明度

SHORTCUTS
- Hold Space:        Compare Before / After
- Double-click bar:  Reset slider to 0
- Mouse wheel:       Fine step +-1 (Shift + wheel: +-5)
- Click number box:  Type exact value (Enter confirms, Esc cancels)
- Enter / Esc:       Accept / Cancel filter
