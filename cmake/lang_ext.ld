/* English texts of the multi-language builds for printers with external flash (PROGMEM_I1 in
   Firmware/language.h). The section only gives every text an address: it is not part of the firmware
   image. lang/lang-map.py reads the texts from the ELF file and lang/lang-build.py puts them into the
   language catalogs. CMakeLists.txt inserts this into the linker script. The address must match
   LANG_EXT_BASE in language.h and lang/lib/io.py.
   .xdata: serial texts and tables that the firmware reads from the external flash (XSTR() and XD_ATTR in
   language.h, build option XFLASH_DATA). lang/lang-map.py writes the section behind the catalogs. The
   address must match XD_BASE in language.h and lang/lib/io.py. */
  .xdata 0x6000 (INFO) :
  {
    *(.xdata)
  }
  .loc_ext 0x8000 (INFO) :
  {
    __loc_ext_start = . ;
    *(.loc_ext)
    __loc_ext_end = . ;
  }
