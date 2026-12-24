//language.c
#include "language.h"
#include <avr/pgmspace.h>
#include <avr/io.h>
#include <avr/eeprom.h>
#include <string.h>
#include <stdbool.h>

#include "Configuration.h"
#include "pins.h"

#ifdef XFLASH
#include "xflash.h"
#include "xflash_layout.h"
#endif //XFLASH
#include "bglend.h"

// Currently active language selection.
uint8_t lang_selected = 0;


#if (LANG_MODE == 0) //primary language only

uint8_t lang_init(void) { return 1; }
uint8_t lang_select(_UNUSED uint8_t lang) { return 0; }
uint8_t lang_get_count() { return 1; }
uint16_t lang_get_code(_UNUSED uint8_t lang) { return LANG_CODE_EN; }
const char* lang_get_name_by_code(_UNUSED uint16_t code) { return _n("English"); }
void lang_reset(void) { }
uint8_t lang_is_selected(void) { return 1; }

#else //(LANG_MODE == 0) //secondary languages in progmem or xflash

//primary language signature
const uint32_t _PRI_LANG_SIGNATURE[1] __attribute__((section(".progmem0"))) = {0xffffffff};

#ifdef XFLASH

// The external flash has one catalog (lang-build.py --xflash) after the other from LANG_OFFSET on, English
// first: header, offset of every text id, index of the PROGMEM_I1 texts (lang_ext_index_t), texts.
static uint32_t lang_addr;  // the catalog in use
static uint16_t lang_count; // its number of texts, 0 = none

const char MSG_LANG_MISMATCH[] PROGMEM_N1 = "No matching texts in external flash. Flash MULTILANG with PrusaSlicer, or the ENGLISH firmware.";
static const char MSG_TEXT_MISSING[] PROGMEM_N1 = "Text missing"; // short: one line
extern const char __loc_pri_start[], __loc_pri_end[]; // built in texts (PROGMEM_IB)

// Finds the id of a PROGMEM_I1 text from its address: one entry for 64 addresses LANG_EXT_ALIGN bytes apart
typedef struct
{
	uint16_t id;     // id of the first text at or after the first address
	uint8_t bits[8]; // bit set = a text starts at this address
} lang_ext_index_t;

// offset of the text in the catalog, 0 = no catalog
static uint16_t lang_get_offset(const char* s)
{
	if (!lang_count) return 0;
	XFLASH_SPI_ENTER();
	uint16_t id;
	if ((uint16_t)s < LANG_EXT_BASE)
		id = pgm_read_word((const uint16_t*)s); // PROGMEM_IB: the id is stored with the text
	else
	{
		// PROGMEM_I1: the id at the start of the index entry plus the number of texts before this one
		uint16_t slot = ((uint16_t)s - LANG_EXT_BASE) / LANG_EXT_ALIGN;
		lang_ext_index_t e;
		xflash_rd_data(lang_addr + sizeof(lang_table_header_t) + 2 * lang_count + (slot / 64) * sizeof(e), (uint8_t*)&e, sizeof(e));
		slot %= 64;
		id = e.id;
		const uint8_t* p = e.bits;
		uint8_t bits;
		for (; slot >= 8; slot -= 8)
			for (bits = *p++; bits; bits &= bits - 1) id++;
		for (bits = *p & ((1 << slot) - 1); bits; bits &= bits - 1) id++;
	}
	uint16_t offset;
	xflash_rd_data(lang_addr + sizeof(lang_table_header_t) + 2 * id, (uint8_t*)&offset, sizeof(offset));
	return offset;
}

char txt_rd(const char* p)
{
	if ((uint16_t)p < LANG_XVP_BASE) return pgm_read_byte(p);
	uint8_t c;
	XFLASH_SPI_ENTER();
	xflash_rd_data(lang_addr + ((uint16_t)p - LANG_XVP_BASE), &c, 1);
	return c;
}

const char* txt_open(const char* s)
{
	if ((uint16_t)s >= LANG_XVP_BASE) return s; // already open
	const bool builtin = (s >= __loc_pri_start) && (s < __loc_pri_end);
	if (!builtin && ((uint16_t)s < LANG_EXT_BASE)) return s; // not a translated text
	const uint16_t offset = lang_get_offset(s);
	const char* t = (const char*)(LANG_XVP_BASE + offset);
	if (builtin) return (offset && txt_rd(t)) ? t : s + 2; // empty in the catalog: as in English
	return offset ? t : MSG_TEXT_MISSING;
}

const char* txt_open_full(const char* s)
{
	s = txt_open(s);
	return (s == MSG_TEXT_MISSING) ? MSG_LANG_MISMATCH : s;
}

uint8_t txt_read(char* d, const char* p, uint8_t n)
{
	d[n] = 0;
	if ((uint16_t)p >= LANG_XVP_BASE)
	{
		XFLASH_SPI_ENTER();
		xflash_rd_data(lang_addr + ((uint16_t)p - LANG_XVP_BASE), (uint8_t*)d, n);
	}
	else
		strncpy_P(d, p, n);
	return strlen(d);
}

static bool lang_sum_ok(uint32_t addr, uint16_t size)
{
	uint16_t sum = 0;
	uint16_t lt_sum = 0;
	uint8_t b[16];
	XFLASH_SPI_ENTER();
	for (uint16_t i = 0; i < size; i++)
	{
		if (!(i & 15)) xflash_rd_data(addr + i, b, sizeof(b));
		const uint8_t c = b[i & 15];
		if ((i & ~1) == 8) lt_sum |= (i & 1) ? (uint16_t)c << 8 : c; // the checksum itself, summed as 0
		else sum += (i & 1) ? c : (uint16_t)c << 8;
	}
	return sum == lt_sum;
}

// uses the catalog of a language, if there is a good one; keeps the current one if not
static bool lang_find(uint16_t code)
{
	lang_table_header_t header;
	uint32_t addr;
	for (uint8_t lang = 0; lang_get_header(lang, &header, &addr); lang++)
		if ((header.code == code) && lang_sum_ok(addr, header.size))
		{
			lang_addr = addr;
			lang_count = header.count;
			lang_selected = (code == LANG_CODE_EN) ? LANG_ID_PRI : LANG_ID_SEC;
			return true;
		}
	return false;
}

uint8_t lang_is_loaded(void) { return lang_count != 0; }

#ifdef XFLASH_DATA
// Serial texts and tables (XSTR(), XD_ATTR in language.h): the .xdata section of exactly this firmware behind
// the last catalog, with a header like theirs (lang-map.py).
static uint32_t xd_addr; // where XD_BASE lies in the external flash, 0 = no data

static void xd_find(void)
{
	lang_table_header_t header;
	uint32_t addr;
	if (pgm_read_dword(_PRI_LANG_SIGNATURE) == 0xffffffff) return; // built without catalogs
	lang_get_header(255, &header, &addr); // stops behind the last catalog of this firmware
	if ((header.magic == XD_MAGIC) && (header.signature == pgm_read_dword(_PRI_LANG_SIGNATURE)) && lang_sum_ok(addr, header.size))
		xd_addr = addr + sizeof(header) - XD_BASE;
}

uint8_t xd_read(void* d, const void* p, uint8_t n)
{
	if (!xd_addr) return 0;
	XFLASH_SPI_ENTER();
	xflash_rd_data(xd_addr + (uint16_t)p, (uint8_t*)d, n);
	return 1;
}

char xd_rd(const char* p)
{
	char c = 0;
	xd_read(&c, p, 1);
	return c;
}
#endif //XFLASH_DATA

uint8_t lang_init(void)
{
#ifdef XFLASH_DATA
	xd_find();
#endif
	const uint8_t lang = eeprom_read_byte((unsigned char*)EEPROM_LANG);
	if (lang == LANG_ID_PRI) return lang_find(LANG_CODE_EN);
	if ((lang == LANG_ID_SEC) && lang_find(eeprom_read_word((uint16_t*)EEPROM_LANG_CODE))) return 1;
	lang_find(LANG_CODE_EN); // for the question
	return 0;
}

uint8_t lang_select(uint8_t lang)
{
	const uint16_t code = lang_get_code(lang);
	if (!lang_find(code)) return 0;
	eeprom_update_byte((unsigned char*)EEPROM_LANG, lang_selected);
	eeprom_update_word((uint16_t*)EEPROM_LANG_CODE, code);
	return 1;
}

uint8_t lang_get_header(uint8_t lang, lang_table_header_t* header, uint32_t* offset)
{
	const uint32_t signature = pgm_read_dword(_PRI_LANG_SIGNATURE);
	if (signature == 0xffffffff) return 0; // not set: built without catalogs
	uint32_t addr = LANG_OFFSET;
	XFLASH_SPI_ENTER();
	while (1)
	{
		xflash_rd_data(addr, (uint8_t*)header, sizeof(lang_table_header_t));
		if (offset) *offset = addr;
		if ((header->magic != LANG_MAGIC) || (header->signature != signature)) return 0; // end, or of another firmware
		if (lang-- == 0) return 1;
		addr += header->size;
	}
}

uint8_t lang_get_count()
{
	lang_table_header_t header;
	uint8_t count = 0;
	while (lang_get_header(count, &header, 0)) count++;
	return count;
}

uint16_t lang_get_code(uint8_t lang)
{
	lang_table_header_t header;
	return lang_get_header(lang, &header, 0) ? header.code : LANG_CODE_XX;
}

#else //XFLASH

//reserved xx kbytes for secondary language table
const char _SEC_LANG[LANG_SIZE_RESERVED] __attribute__((aligned(SPM_PAGESIZE))) PROGMEM_I2 = "_SEC_LANG";

//lang_table pointer
lang_table_t* lang_table = 0;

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

uint8_t lang_init(void) { return lang_select(eeprom_read_byte((unsigned char*)EEPROM_LANG)); }

uint8_t lang_get_count()
{
	if (pgm_read_dword(((uint32_t*)(_PRI_LANG_SIGNATURE))) == 0xffffffff)
		return 1; //signature not set - only primary language will be available
	uint16_t table = _SEC_LANG_TABLE;
	uint8_t count = 1; //count = 1 (primary)
	while (pgm_read_dword(((uint32_t*)table)) == LANG_MAGIC) //magic valid
	{
		table += pgm_read_word((uint16_t*)(table + 4));
		count++;
	}
	return count;
}

uint8_t lang_get_header(uint8_t lang, lang_table_header_t* header, uint32_t* offset)
{
	if (lang == LANG_ID_SEC)
	{
		uint16_t ui = _SEC_LANG_TABLE; //table pointer
		memcpy_P(header, (lang_table_header_t*)ui, sizeof(lang_table_header_t)); //read table header from progmem
		if (offset) *offset = ui;
		return (header->magic == LANG_MAGIC)?1:0; //return 1 if magic valid
	}
	return 0; //primary lang not supported for this function
}

uint16_t lang_get_code(uint8_t lang)
{
	if (lang == LANG_ID_PRI) return LANG_CODE_EN; //primary lang = EN
	uint16_t table = _SEC_LANG_TABLE;
	uint8_t count = 1; //count = 1 (primary)
	while (pgm_read_dword((uint32_t*)table) == LANG_MAGIC) //magic valid
	{
		if (count == lang) return pgm_read_word(((uint16_t*)(table + 10))); //read language code
		table += pgm_read_word((uint16_t*)(table + 4));
		count++;
	}
	return LANG_CODE_XX;
}

#endif //XFLASH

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

#if defined(DEBUG_SEC_LANG) && !defined(XFLASH)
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


#if (LANG_MODE == 0) || !defined(XFLASH)
// all texts are in the internal flash
const char* txt_open(const char* s) { return s; }
const char* txt_open_full(const char* s) { return s; }
char txt_rd(const char* p) { return pgm_read_byte(p); }
uint8_t txt_read(char* d, const char* p, uint8_t n)
{
	strncpy_P(d, p, n);
	d[n] = 0;
	return strlen(d);
}
#endif

uint8_t txt_get(char* d, const char* s, uint8_t n) { return txt_read(d, txt_open(s), n); }

uint8_t txt_len(const char* s)
{
	char b[TXT_LEN + 1];
	return txt_get(b, s, TXT_LEN);
}

void txt_cpy(char* d, const char* s, uint8_t n)
{
	char b[TXT_LEN + 1];
	txt_get(b, s, TXT_LEN);
	strncpy(d, b, n);
}

BG_LEND static char txt_ram_buf[4][TXT_LEN + 1];
#ifdef BGCODE
// filled anew by every txt_ram() call: idle while the converter runs
void lang_bg_lend(bg_lend_fn f) { f(txt_ram_buf, sizeof(txt_ram_buf), BG_IDLE); }
#endif

const char* txt_ram(const char* s)
{
	char (*const buf)[TXT_LEN + 1] = txt_ram_buf;
	static uint8_t k;
	k = (k + 1) & 3;
	txt_get(buf[k], s, TXT_LEN);
	return buf[k];
}
