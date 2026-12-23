//language.c
#include "language.h"
#include <avr/pgmspace.h>
#include <avr/io.h>
#include <avr/eeprom.h>
#include "bootapp.h"
#include <string.h>
#include <stdbool.h>

#include "Configuration.h"
#include "pins.h"

#ifdef XFLASH
#include "xflash.h"
#include "xflash_layout.h"
#endif //XFLASH

// Currently active language selection.
uint8_t lang_selected = 0;


#if (LANG_MODE == 0) //primary language only

uint8_t lang_select(_UNUSED uint8_t lang) { return 0; }
uint8_t lang_get_count() { return 1; }
uint16_t lang_get_code(_UNUSED uint8_t lang) { return LANG_CODE_EN; }
const char* lang_get_name_by_code(_UNUSED uint16_t code) { return _n("English"); }
void lang_reset(void) { }
uint8_t lang_is_selected(void) { return 1; }

#else //(LANG_MODE == 0) //secondary languages in progmem or xflash

//reserved xx kbytes for secondary language table
#ifdef XFLASH
// The selected language, English included. The MULTILANG hex comes with English in here.
const char _SEC_LANG[LANG_SIZE_RESERVED_XFLASH] __attribute__((aligned(SPM_PAGESIZE))) PROGMEM_I2 = "_SEC_LANG";

// Catalogs in the external flash (lang-build.py --xflash) have after the offset table: a word with the
// size of the part that is copied to _SEC_LANG, and the index of the PROGMEM_I1 texts (lang_ext_index_t).
// Texts at offsets from the copied size on stay
// in the external flash and are read through lang_get_translation_x() and lang_xfl_rd().
static uint16_t lang_xfl_split;   // copied size of the selected catalog
static uint32_t lang_xfl_addr;    // external flash address of its long part, 0 = not found

const char MSG_LANG_MISMATCH[] PROGMEM_N1 = "No matching texts in external flash. Flash MULTILANG with PrusaSlicer, or the ENGLISH firmware.";
static const char MSG_TEXT_MISSING[] PROGMEM_N1 = "Text missing"; // short: callers may copy it to a buffer
#else
const char _SEC_LANG[LANG_SIZE_RESERVED] __attribute__((aligned(SPM_PAGESIZE))) PROGMEM_I2 = "_SEC_LANG";
#endif

//primary language signature
const uint32_t _PRI_LANG_SIGNATURE[1] __attribute__((section(".progmem0"))) = {0xffffffff};

//lang_table pointer
lang_table_t* lang_table = 0;

#ifdef XFLASH

// Finds the id of a PROGMEM_I1 text from its address: one entry for 64 addresses LANG_EXT_ALIGN bytes apart
typedef struct
{
	uint16_t id;     // id of the first text at or after the first address
	uint8_t bits[8]; // bit set = a text starts at this address
} lang_ext_index_t;

#ifdef EXP_XT
static uint32_t xt_addr; static uint16_t xt_count;
static uint16_t xt_w(uint16_t off) { uint16_t w; XFLASH_SPI_ENTER(); xflash_rd_data(xt_addr + off, (uint8_t*)&w, 2); return w; }
static uint16_t lang_get_offset(const char* s)
{
	if (!xt_count) return 0;
	uint16_t id;
	if ((uint16_t)s < LANG_EXT_BASE) id = pgm_read_word((const uint16_t*)s);
	else {
		uint16_t addr = ((uint16_t)s - LANG_EXT_BASE) / LANG_EXT_ALIGN;
		lang_ext_index_t e;
		XFLASH_SPI_ENTER();
		xflash_rd_data(xt_addr + 18 + 2 * xt_count + (addr / 64) * sizeof(e), (uint8_t*)&e, sizeof(e));
		uint8_t slot = addr % 64; id = e.id;
		const uint8_t* p = e.bits; uint8_t bits;
		for (; slot >= 8; slot -= 8) for (bits = *p++; bits; bits &= bits - 1) id++;
		for (bits = *p & ((1 << slot) - 1); bits; bits &= bits - 1) id++;
	}
	return xt_w(16 + 2 * id);
}
extern const char __loc_pri_start[], __loc_pri_end[];
// where the text of s is: an address in the external flash (>= LANG_XVP_BASE) or in the internal flash
const char* lang_get_translation(const char* s)
{
	if ((uint16_t)s >= LANG_XVP_BASE) return s; // done before
	const bool ib = (s >= __loc_pri_start) && (s < __loc_pri_end);
	if (!ib && (uint16_t)s < LANG_EXT_BASE) return s; // not a translated text
	uint16_t ui = lang_get_offset(s);
	const char* t = (const char*)(LANG_XVP_BASE + ui);
	if (!ib) return ui ? t : MSG_TEXT_MISSING;
	return (ui && lang_xfl_rd(t)) ? t : s + 2; // built in: empty in the catalog when it is the same in English
}
const char* lang_get_translation_x(const char* s)
{
	const char* t = lang_get_translation(s);
	return (t == MSG_TEXT_MISSING) ? MSG_LANG_MISMATCH : t;
}
// The first n characters of text s to d, always terminated (d has n + 1 bytes). Returns their number.
uint8_t txt_get(char* d, const char* s, uint8_t n)
{
	s = lang_get_translation(s);
	d[n] = 0;
	if ((uint16_t)s >= LANG_XVP_BASE)
	{
		XFLASH_SPI_ENTER();
		xflash_rd_data(xt_addr + ((uint16_t)s - LANG_XVP_BASE), (uint8_t*)d, n);
	}
	else strncpy_P(d, s, n);
	return strlen(d);
}
uint8_t txt_len(const char* p) { char b[21]; return txt_get(b, p, 20); }
void txt_cpy(char* d, const char* s, uint8_t n) { char b[21]; txt_get(b, s, 20); strncpy(d, b, n); }
const char* txt_ram(const char* s)
{
	static char buf[4][21]; static uint8_t k;
	k = (k + 1) & 3;
	txt_get(buf[k], s, 20);
	return buf[k];
}
#else
// offset of the text in the selected catalog, 0 = no catalog
static uint16_t lang_get_offset(const char* s)
{
	if (lang_table == 0) return 0;
	uint16_t id;
	if ((uint16_t)s < LANG_EXT_BASE)
		id = pgm_read_word((const uint16_t*)s); // PROGMEM_IB: the id is stored with the text
	else
	{
		// PROGMEM_I1: the id at the start of the index entry plus the number of texts before this one
		uint16_t addr = ((uint16_t)s - LANG_EXT_BASE) / LANG_EXT_ALIGN;
		const lang_ext_index_t* index = (const lang_ext_index_t*)&lang_table->table[pgm_read_word(&lang_table->header.count) + 1];
		index += (uint8_t)(addr / 64);
		uint8_t slot = addr % 64;
		id = pgm_read_word(&index->id);
		const uint8_t* p = index->bits;
		uint8_t bits;
		for (; slot >= 8; slot -= 8)
			for (bits = pgm_read_byte(p++); bits; bits &= bits - 1) id++;
		for (bits = pgm_read_byte(p) & ((1 << slot) - 1); bits; bits &= bits - 1) id++;
	}
	return pgm_read_word(&lang_table->table[id]);
}

const char* lang_get_translation(const char* s)
{
	uint16_t ui = lang_get_offset(s);
	if (ui && (ui < lang_xfl_split)) // not one that is only in the external flash (_TX)
	{
		const char* t = (const char*)lang_table + ui;
		if (pgm_read_byte(t)) return t;
	}
	if ((uint16_t)s < LANG_EXT_BASE) return s + 2; // built in: not translated, return orig. str.
	return MSG_TEXT_MISSING;
}

const char* lang_get_translation_x(const char* s)
{
	uint16_t ui = lang_get_offset(s);
	if (lang_xfl_addr && (ui >= lang_xfl_split))
		return (const char*)(LANG_XVP_BASE + (ui - lang_xfl_split));
	const char* t = lang_get_translation(s);
	return (t == MSG_TEXT_MISSING) ? MSG_LANG_MISMATCH : t; // full screen: say what to do
}

#endif //EXP_XT
#else //XFLASH

const char* lang_get_translation(const char* s)
{
	if (lang_selected == 0) return s + 2; //primary language selected, return orig. str.
	if (lang_table == 0) return s + 2; //sec. lang table not found, return orig. str.
	uint16_t ui = pgm_read_word(((uint16_t*)s)); //read string id
	if (ui == 0xffff) return s + 2; //id not assigned, return orig. str.
	ui = pgm_read_word(((uint16_t*)(((char*)lang_table + 16 + ui*2)))); //read relative offset
	if (pgm_read_byte(((uint8_t*)((char*)lang_table + ui))) == 0) //read first character
		return s + 2;//zero length string == not translated, return orig. str.
	return (const char*)((char*)lang_table + ui); //return calculated pointer
}

const char* lang_get_translation_x(const char* s)
{
	return lang_get_translation(s);
}

#endif //XFLASH

#ifdef XFLASH
char lang_xfl_rd(const char* p)
{
	uint8_t c;
	XFLASH_SPI_ENTER();
	#ifdef EXP_XT
	if ((uint16_t)p < LANG_XVP_BASE) return pgm_read_byte(p);
	xflash_rd_data(xt_addr + ((uint16_t)p - LANG_XVP_BASE), &c, 1);
#else
	xflash_rd_data(lang_xfl_addr + ((uint16_t)p - LANG_XVP_BASE), &c, 1);
#endif
	return c;
}

uint16_t lang_xfl_copy_size(uint32_t addr, const lang_table_header_t* header)
{
	uint16_t size;
	XFLASH_SPI_ENTER();
	xflash_rd_data(addr + 16 + 2 * header->count, (uint8_t*)&size, 2);
	return size;
}

#ifdef EXP_XT
// checksum of a whole catalog (it covers the copied part, here all of it)
static bool lang_sum_ok(uint32_t addr, uint16_t size)
{
	uint16_t sum = 0, lt_sum = 0;
	uint8_t b[16];
	for (uint16_t i = 0; i < size; i++)
	{
		if (!(i & 15)) xflash_rd_data(addr + i, b, sizeof(b));
		const uint8_t c = b[i & 15];
		if ((i & ~1) == 8) lt_sum |= (i & 1) ? (uint16_t)c << 8 : c; // the checksum itself, summed as 0
		else sum += (i & 1) ? c : (uint16_t)c << 8;
	}
	return sum == lt_sum;
}
// uses the catalog of a language, if there is a good one for this firmware; keeps the current one if not
static bool lang_find(uint16_t code)
{
	lang_table_header_t h; uint32_t addr;
	for (uint8_t lang = 2; lang_get_header(lang, &h, &addr); lang++)
		if ((h.code == code) && lang_sum_ok(addr, h.size)) { xt_addr = addr; xt_count = h.count; return true; }
	return false;
}
uint8_t lang_is_loaded(void) { return xt_count != 0; }
uint8_t lang_xfl_check(uint8_t lang) { (void)lang; return 0; } // asked after lang_select() refused it
uint8_t lang_xfl_match(void) { return xt_count != 0; }
uint8_t lang_select(uint8_t lang)
{
	const uint16_t code = (lang == LANG_ID_PRI) ? LANG_CODE_EN : (lang == LANG_ID_SEC) ? eeprom_read_word((uint16_t*)EEPROM_LANG_CODE) : lang_get_code(lang);
	if (!lang_find(code)) { if (!xt_count) lang_find(LANG_CODE_EN); return 0; }
	lang_selected = (code == LANG_CODE_EN) ? LANG_ID_PRI : LANG_ID_SEC;
	eeprom_update_byte((unsigned char*)EEPROM_LANG, lang_selected);
	eeprom_update_word((uint16_t*)EEPROM_LANG_CODE, code);
	return 1;
}
void lang_restore(void) {}
#else
// Checksum test of the copied part of a catalog in the internal or (xfl) external flash
static uint8_t lang_sum_ok(uint32_t addr, uint16_t size, uint8_t xfl)
{
	uint16_t sum = 0;
	uint16_t lt_sum = 0;
	for (uint16_t i = 0; i < size; i++)
	{
		uint8_t b;
		if (xfl) xflash_rd_data(addr + i, &b, 1);
		else b = pgm_read_byte((uint16_t)addr + i);
		if ((i & ~1) == 8) lt_sum |= (i & 1) ? (uint16_t)b << 8 : b; // the checksum itself, summed as 0
		else sum += (i & 1) ? b : (uint16_t)b << 8;
	}
	return sum == lt_sum;
}

uint8_t lang_xfl_check(uint8_t lang)
{
	lang_table_header_t header;
	uint32_t addr;
	if ((lang < 2) || !lang_get_header(lang, &header, &addr)) return 0;
	uint16_t size = lang_xfl_copy_size(addr, &header);
	return (size <= sizeof(_SEC_LANG)) && lang_sum_ok(addr, size, 1);
}

// use the catalog in the internal flash, if it is valid
static void lang_load(void)
{
	lang_table_header_t sec;
	memcpy_P(&sec, _SEC_LANG, sizeof(sec));
	if ((sec.magic != LANG_MAGIC) || (sec.signature != pgm_read_dword(_PRI_LANG_SIGNATURE))) return;
	lang_table_t* table = (lang_table_t*)_SEC_LANG;
	lang_xfl_split = pgm_read_word(&table->table[sec.count]);
	if ((lang_xfl_split > sizeof(_SEC_LANG)) || !lang_sum_ok(_SEC_LANG_TABLE, lang_xfl_split, 0)) return;
	lang_table = table;

	// find its full-screen messages in the external flash
	lang_table_header_t header;
	uint32_t addr;
	for (uint8_t lang = 2; lang_get_header(lang, &header, &addr); lang++)
		if ((header.code == sec.code) && (header.count == sec.count) && (header.checksum == sec.checksum))
		{
			lang_xfl_addr = addr + lang_xfl_split;
			break;
		}
}

uint8_t lang_is_loaded(void) { return lang_table != 0; }

uint8_t lang_xfl_match(void)
{
	return lang_table ? (lang_xfl_addr != 0) : (lang_get_count() > 2);
}

// EEPROM_LANG and lang_selected are LANG_ID_PRI for English and LANG_ID_SEC for any other language
// (as with English in the internal flash), EEPROM_LANG_CODE says which one. After flashing a new firmware,
// which brings English in _SEC_LANG, lang_restore() copies that language again.
uint8_t lang_select(uint8_t lang)
{
	if (lang_table == 0) lang_load();
	if (lang_table == 0) return 0;
	uint16_t code = lang_get_code(LANG_ID_SEC);
	uint8_t id = (code == LANG_CODE_EN) ? LANG_ID_PRI : LANG_ID_SEC;
	if ((lang <= LANG_ID_SEC) ? (lang != id) : (lang_get_code(lang) != code)) return 0; // needs a copy
	lang_selected = id;
	eeprom_update_byte((unsigned char*)EEPROM_LANG, id);
	eeprom_update_word((uint16_t*)EEPROM_LANG_CODE, code);
	return 1;
}

void lang_restore(void)
{
	if (eeprom_read_byte((unsigned char*)EEPROM_LANG) != LANG_ID_SEC) return; // none set (M509)
	uint16_t code = eeprom_read_word((uint16_t*)EEPROM_LANG_CODE);
	uint8_t cnt = lang_get_count();
	for (uint8_t lang = 2; lang < cnt; lang++)
		if ((lang_get_code(lang) == code) && lang_xfl_check(lang))
		{
			// lang_select() stores it again after the copy: only one try, the menu asks if it fails
			eeprom_update_word((uint16_t*)EEPROM_LANG_CODE, EEPROM_EMPTY_VALUE16);
			lang_boot_update_start(lang);
		}
}

#endif //EXP_XT
#else //XFLASH

static uint8_t lang_check(uint16_t addr)
{
	uint16_t sum = 0;
	uint16_t size = pgm_read_word((uint16_t*)(addr + 4));
	uint16_t lt_sum = pgm_read_word((uint16_t*)(addr + 8));
	uint16_t i; for (i = 0; i < size; i++)
		sum += (uint16_t)pgm_read_byte((uint8_t*)(addr + i)) << ((i & 1)?0:8);
	sum -= lt_sum; //subtract checksum
	sum = (sum >> 8) | ((sum & 0xff) << 8); //swap bytes
	return (sum == lt_sum);
}

uint8_t lang_select(uint8_t lang)
{
	if (lang == LANG_ID_PRI) //primary language
	{
		lang_table = 0;
		lang_selected = lang;
	}
	if (lang == LANG_ID_SEC)
	{
		uint16_t table = _SEC_LANG_TABLE;
		if (pgm_read_dword(((uint32_t*)table)) == LANG_MAGIC) //magic valid
		{
			if (lang_check(table))
				if (pgm_read_dword(((uint32_t*)(table + 12))) == pgm_read_dword(((uint32_t*)(_PRI_LANG_SIGNATURE)))) //signature valid
				{
					lang_table = (lang_table_t*)table; // set table pointer
					lang_selected = lang; // set language id
				}
		}
	}
	if (lang_selected == lang)
	{
		eeprom_update_byte((unsigned char*)EEPROM_LANG, lang_selected);
		return 1;
	}
	return 0;
}
#endif //XFLASH

uint8_t lang_get_count()
{
	if (pgm_read_dword(((uint32_t*)(_PRI_LANG_SIGNATURE))) == 0xffffffff)
		return 1; //signature not set - only primary language will be available
#ifdef XFLASH
	XFLASH_SPI_ENTER();
	uint8_t count = 2; //count = 1+n (primary + secondary + all in xflash)
	uint32_t addr = LANG_OFFSET;
	lang_table_header_t header; //table header structure
	while (1)
	{
		xflash_rd_data(addr, (uint8_t*)&header, sizeof(lang_table_header_t)); //read table header from xflash
		if ((header.magic != LANG_MAGIC) || (header.signature != pgm_read_dword(_PRI_LANG_SIGNATURE))) break; //end, or of another firmware
		addr += header.size; //calc address of next table
		count++; //inc counter
	}
#else //XFLASH
	uint16_t table = _SEC_LANG_TABLE;
	uint8_t count = 1; //count = 1 (primary)
	while (pgm_read_dword(((uint32_t*)table)) == LANG_MAGIC) //magic valid
	{
		table += pgm_read_word((uint16_t*)(table + 4));
		count++;
	}
#endif //XFLASH
	return count;
}

uint8_t lang_get_header(uint8_t lang, lang_table_header_t* header, uint32_t* offset)
{
	if (lang == LANG_ID_PRI) return 0; //primary lang not supported for this function
#ifdef XFLASH
	if (lang == LANG_ID_SEC)
	{
		uint16_t ui = _SEC_LANG_TABLE; //table pointer
		memcpy_P(header, (lang_table_t*)(_SEC_LANG_TABLE), sizeof(lang_table_header_t)); //read table header from progmem
		if (offset) *offset = ui;
		return (header->magic == LANG_MAGIC)?1:0; //return 1 if magic valid
	}
	XFLASH_SPI_ENTER();
	uint32_t addr = LANG_OFFSET;
	lang--;
	while (1)
	{
		xflash_rd_data(addr, (uint8_t*)(header), sizeof(lang_table_header_t)); //read table header from xflash
		if ((header->magic != LANG_MAGIC) || (header->signature != pgm_read_dword(_PRI_LANG_SIGNATURE))) break; //end, or of another firmware
		if (offset) *offset = addr;
		if (--lang == 0) return 1;
		addr += header->size; //calc address of next table
	}
#else //XFLASH
	if (lang == LANG_ID_SEC)
	{
		uint16_t ui = _SEC_LANG_TABLE; //table pointer
		memcpy_P(header, (lang_table_header_t*)ui, sizeof(lang_table_header_t)); //read table header from progmem
		if (offset) *offset = ui;
		return (header->magic == LANG_MAGIC)?1:0; //return 1 if magic valid
	}
#endif //XFLASH
	return 0;
}

uint16_t lang_get_code(uint8_t lang)
{
	if (lang == LANG_ID_PRI) return LANG_CODE_EN; //primary lang = EN
#ifdef XFLASH
	if (lang == LANG_ID_SEC)
	{
		uint16_t ui = _SEC_LANG_TABLE; //table pointer
		if (pgm_read_dword(((uint32_t*)(ui + 0))) != LANG_MAGIC) return LANG_CODE_XX; //magic not valid
		return pgm_read_word(((uint32_t*)(ui + 10))); //return lang code from progmem
	}
	lang_table_header_t header; //table header structure
	if (lang_get_header(lang, &header, 0)) return header.code;
#else //XFLASH
	uint16_t table = _SEC_LANG_TABLE;
	uint8_t count = 1; //count = 1 (primary)
	while (pgm_read_dword((uint32_t*)table) == LANG_MAGIC) //magic valid
	{
		if (count == lang) return pgm_read_word(((uint16_t*)(table + 10))); //read language code
		table += pgm_read_word((uint16_t*)(table + 4));
		count++;
	}
#endif //XFLASH
	return LANG_CODE_XX;
}

const char* lang_get_name_by_code(uint16_t code)
{
	switch (code)
	{
	case LANG_CODE_EN: return _n("English");
	case LANG_CODE_CZ: return _n("Cestina");
	case LANG_CODE_DE: return _n("Deutsch");
	case LANG_CODE_ES: return _n("Espanol");
	case LANG_CODE_FR: return _n("Francais");
	case LANG_CODE_IT: return _n("Italiano");
	case LANG_CODE_PL: return _n("Polski");
#ifdef COMMUNITY_LANGUAGE_SUPPORT //Community language support
#ifdef COMMUNITY_LANG_GROUP1_NL
	case LANG_CODE_NL: return _n("Nederlands"); //community Dutch contribution
#endif // COMMUNITY_LANG_GROUP1_NL
#ifdef COMMUNITY_LANG_GROUP1_SV
	case LANG_CODE_SV: return _n("Svenska"); //community Swedish contribution
#endif // COMMUNITY_LANG_GROUP1_SV
#ifdef COMMUNITY_LANG_GROUP1_NO
	case LANG_CODE_NO: return _n("Norsk"); //community Swedish contribution
#endif // COMMUNITY_LANG_GROUP1_NO
#ifdef COMMUNITY_LANG_GROUP1_DA
	case LANG_CODE_DA: return _n("Dansk"); //community Danish contribution
#endif // COMMUNITY_LANG_GROUP1_DA
#ifdef COMMUNITY_LANG_GROUP1_SK
	case LANG_CODE_SK: return _n("Slovencina"); //community Slovak contribution
#endif // COMMUNITY_LANG_GROUP1_SK
#ifdef COMMUNITY_LANG_GROUP1_SL
	case LANG_CODE_SL: return _n("Slovenscina"); //community Slovanian contribution
#endif // COMMUNITY_LANG_GROUP1_SL
#ifdef COMMUNITY_LANG_GROUP1_HU
	case LANG_CODE_HU: return _n("Magyar"); //community Hungarian contribution
#endif // COMMUNITY_LANG_GROUP1_HU
#ifdef COMMUNITY_LANG_GROUP1_LB
	case LANG_CODE_LB: return _n("Letzebuergesch"); //community Luxembourgish contribution
#endif // COMMUNITY_LANG_GROUP1_LB
#ifdef COMMUNITY_LANG_GROUP1_HR
	case LANG_CODE_HR: return _n("Hrvatski"); //community Croatian contribution
#endif // COMMUNITY_LANG_GROUP1_HR
#ifdef COMMUNITY_LANG_GROUP2_LT
	case LANG_CODE_LT: return _n("Lietuviu"); //community Lithuanian contribution
#endif // COMMUNITY_LANG_GROUP2_LT
#ifdef COMMUNITY_LANG_GROUP1_RO
	case LANG_CODE_RO: return _n("Romana"); //community Romanian contribution
#endif // COMMUNITY_LANG_GROUP1_RO

//Use the 3 lines below as a template and replace 'QR' and 'New language'
//#ifdef COMMUNITY_LANG_GROUP1_QR
//	case LANG_CODE_QR: return _n("New language"); //community contribution
//#endif // COMMUNITY_LANG_GROUP1_QR
#endif // COMMUNITY_LANGUAGE_SUPPORT
	}
	return _n("??");
}

void lang_reset(void)
{
#ifndef XFLASH
	lang_selected = 0;
#endif //XFLASH (the texts stay in the current language until the restart)
	eeprom_update_byte((unsigned char*)EEPROM_LANG, LANG_ID_FORCE_SELECTION);
}

uint8_t lang_is_selected(void)
{
	uint8_t lang_eeprom = eeprom_read_byte((unsigned char*)EEPROM_LANG);
	return (lang_eeprom != LANG_ID_FORCE_SELECTION) && (lang_eeprom == lang_selected);
}

#ifdef DEBUG_SEC_LANG
#include <stdio.h>
const char* lang_get_sec_lang_str_by_id(uint16_t id)
{
	uint16_t ui = _SEC_LANG_TABLE; //table pointer
	return ui + pgm_read_word(((uint16_t*)(ui + 16 + id * 2))); //read relative offset and return calculated pointer
}

uint16_t lang_print_sec_lang()
{
	printf_P(_n("&_SEC_LANG        = 0x%04x\n"), &_SEC_LANG);
	printf_P(_n("sizeof(_SEC_LANG) = 0x%04x\n"), sizeof(_SEC_LANG));
	uint16_t ptr_lang_table0 = ((uint16_t)(&_SEC_LANG) + 0xff) & 0xff00;
	printf_P(_n("&_lang_table0     = 0x%04x\n"), ptr_lang_table0);
	uint32_t _lt_magic = pgm_read_dword(((uint32_t*)(ptr_lang_table0 + 0)));
	uint16_t _lt_size = pgm_read_word(((uint16_t*)(ptr_lang_table0 + 4)));
	uint16_t _lt_count = pgm_read_word(((uint16_t*)(ptr_lang_table0 + 6)));
	uint16_t _lt_chsum = pgm_read_word(((uint16_t*)(ptr_lang_table0 + 8)));
	uint16_t _lt_resv0 = pgm_read_word(((uint16_t*)(ptr_lang_table0 + 10)));
	uint32_t _lt_resv1 = pgm_read_dword(((uint32_t*)(ptr_lang_table0 + 12)));
	printf_P(_n(" _lt_magic        = 0x%08lx %S\n"), _lt_magic, (_lt_magic==LANG_MAGIC)?_n("OK"):_n("NA"));
	printf_P(_n(" _lt_size         = 0x%04x (%d)\n"), _lt_size, _lt_size);
	printf_P(_n(" _lt_count        = 0x%04x (%d)\n"), _lt_count, _lt_count);
	printf_P(_n(" _lt_chsum        = 0x%04x\n"), _lt_chsum);
	printf_P(_n(" _lt_resv0        = 0x%04x\n"), _lt_resv0);
	printf_P(_n(" _lt_resv1        = 0x%08lx\n"), _lt_resv1);
	if (_lt_magic != LANG_MAGIC) return 0;
	puts_P(_n(" strings:\n"));
	uint16_t ui = _SEC_LANG_TABLE; //table pointer
	for (ui = 0; ui < _lt_count; ui++)
		printf_P(_n("  %3d %S\n"), ui, lang_get_sec_lang_str_by_id(ui));
	return _lt_count;
}
#endif //DEBUG_SEC_LANG

#endif //(LANG_MODE == 0)


void lang_boot_update_start(uint8_t lang)
{
#ifdef EXP_XT
	(void)lang; return;
#endif
	uint8_t cnt = lang_get_count();
	if ((lang < 2) || (lang > cnt)) return; //only languages from xflash can be selected
	bootapp_reboot_user0(lang << 3);
}
