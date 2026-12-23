#ifndef _CONFIG_H
#define _CONFIG_H


#include "Configuration_var.h"
#include "pins.h"


//ADC configuration
#if defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_IR_ANALOG)
#define ADC_CHAN_MSK      0b0000001101011111 //used AD channels bit mask (0,1,2,3,4,6,8,9)
#define ADC_DIDR_MSK      0b0000001001011111 //AD channels DIDR mask (1 ~ disabled digital input)
#define ADC_CHAN_CNT      8         //number of used channels)
#else
#define ADC_CHAN_MSK      0b0000001001011111 //used AD channels bit mask (0,1,2,3,4,6,9)
#define ADC_DIDR_MSK      0b0000001001011111 //AD channels DIDR mask (1 ~ disabled digital input)
#define ADC_CHAN_CNT      7         //number of used channels)
#endif
#define ADC_OVRSAMPL      16        //oversampling multiplier
#define ADC_CALLBACK      adc_callback //callback function ()

//SWI2C configuration
//#define SWI2C_SDA         20 //SDA on P3
//#define SWI2C_SCL         21 //SCL on P3
#define SWI2C_A8
#define SWI2C_DEL         20 //2us clock delay
#define SWI2C_TMO         2048 //2048 cycles timeout

//PAT9125 configuration
#ifdef SWI2C_SCL
#define PAT9125_SWI2C   // software I2C mode
#else
#define PAT9125_I2C     // hardware I2C mode
#endif

#define PAT9125_I2C_ADDR  0x75  //ID=LO
//#define PAT9125_I2C_ADDR  0x79  //ID=HI
//#define PAT9125_I2C_ADDR  0x73  //ID=NC
#define PAT9125_XRES      0
#define PAT9125_YRES      240                   // maximum resolution (5*X cpi)
#define PAT9125_YRES_MM   (5*PAT9125_YRES/25.4) // counts per mm
#define PAT9125_INVERT_X  0 //1 means flipped
#define PAT9125_INVERT_Y  1 //1 means flipped
#define PAT9125_SWAP_XY   0 //X is Y and Y is X
#define PAT9125_12B_RES   1 //8bit or 12bit signed motion data
#define PAT9125_NEW_INIT  1 //set to 1 to use the magic sequence provided by pixart.

//SM4 configuration
#define SM4_DEFDELAY      500       //default step delay [us]

//TMC2130 - Trinamic stepper driver
//pinout - hardcoded
//spi:
#define TMC2130_SPI_RATE       0 // fosc/4 = 4MHz
#define TMC2130_SPCR           SPI_SPCR(TMC2130_SPI_RATE, 1, 1, 1, 0)
#define TMC2130_SPSR           SPI_SPSR(TMC2130_SPI_RATE)

// This is set by the cmake build to be able to take control of
// the language flag, without breaking existing build mechanisms.
#ifndef CMAKE_CONTROL
//LANG - Multi-language support
//#define LANG_MODE              0 // primary language only
#define LANG_MODE              1 // sec. language support
#endif

#define LANG_SIZE_RESERVED     0x3500 // reserved space for secondary language (13568 bytes).
                                      // 0x3D00 Maximum 15616 bytes as it depends on xflash_layout.h
                                      // 16 Languages max. per group including stock

// Printers with external flash (Einsy): the selected language is copied from the external flash into
// this area, English too, except the full-screen messages, which are read from the external flash (_TX
// in language.h). Sized to the largest copied part of all languages (2026-12: 7.9 KB with the MMU,
// 4,013 B without); the build fails when a language does not fit (lang-build.py --max-copy) and says
// how much it needs. CMake sets it (LANG_MAX_SIZE_XFLASH in CMakeLists.txt); the values here are the fallback.
#ifndef LANG_SIZE_RESERVED_XFLASH
#ifdef MMU_SUPPORT_DISABLED
#define LANG_SIZE_RESERVED_XFLASH 0x1000
#else
#define LANG_SIZE_RESERVED_XFLASH 0x2000
#endif
#endif

#if (LANG_SIZE_RESERVED % 256) || (LANG_SIZE_RESERVED_XFLASH % 256)
  #error "LANG_SIZE_RESERVED should be a multiple of a page size"
#endif

//Community language support
#define COMMUNITY_LANG_GROUP 1

#if (COMMUNITY_LANG_GROUP == 1)
#define COMMUNITY_LANG_GROUP1_NL // Community Dutch language
#define COMMUNITY_LANG_GROUP1_RO // Community Romanian language
#define COMMUNITY_LANG_GROUP1_HU // Community Hungarian language
#define COMMUNITY_LANG_GROUP1_HR // Community Croatian language
#define COMMUNITY_LANG_GROUP1_SK // Community Slovak language
#define COMMUNITY_LANG_GROUP1_SV // Community Swedish language
#define COMMUNITY_LANG_GROUP1_NO // Community Norwegian language
//#define COMMUNITY_LANG_GROUP1_DA // Community Danish language
//#define COMMUNITY_LANG_GROUP1_SL // Community Slovanian language
//#define COMMUNITY_LANG_GROUP1_LB // Community Luxembourgish language
#endif //COMMUNITY_LANG_GROUP 1

#if (COMMUNITY_LANG_GROUP == 2)
#define COMMUNITY_LANG_GROUP2_LT // Community Lithuanian language
//#define COMMUNITY_LANG_GROUP1_QR // Community new language //..use this as a template and replace 'QR'
#endif //COMMUNITY_LANG_GROUP 2

#if (COMMUNITY_LANG_GROUP >=1 )
#define COMMUNITY_LANGUAGE_SUPPORT
#endif

// Sanity checks for correct configuration of XFLASH_DUMP options
#if defined(XFLASH_DUMP) && !defined(XFLASH)
#error "XFLASH_DUMP requires XFLASH support"
#endif
#if (defined(MENU_DUMP) || defined(EMERGENCY_DUMP)) && !defined(XFLASH_DUMP)
#error "MENU_DUMP and EMERGENCY_DUMP require XFLASH_DUMP"
#endif

// Support for serial dumps is mutually exclusive with XFLASH_DUMP features
#if defined(EMERGENCY_DUMP) && defined(EMERGENCY_SERIAL_DUMP)
#error "EMERGENCY_DUMP and EMERGENCY_SERIAL_DUMP are mutually exclusive"
#endif
#if defined(MENU_DUMP) && defined(MENU_SERIAL_DUMP)
#error "MENU_DUMP and MENU_SERIAL_DUMP are mutually exclusive"
#endif

// Reduce internal duplication
// CRASH_DUMP=OFF keeps the handlers: the watchdog and bad-interrupt ISRs still record the
// crash reason and reset the board through crash_and_burn() -> softReset(), as in stock.
#if defined(EMERGENCY_DUMP) || defined(EMERGENCY_SERIAL_DUMP) || defined(CRASH_DUMP_DISABLED)
#define EMERGENCY_HANDLERS
#endif

//FARM_MODE (CMake option FARM_MODE=OFF compiles it out)
#ifndef PRUSA_FARM_DISABLED
#if ( LANG_MODE == 0 ) && defined(XFLASH) //Save resources on EINSY and disable FARM_MODE on multi-language version
#define PRUSA_FARM
#endif //PRUSA_FARM only in english on EINSYs
#ifndef XFLASH //enable FARM_MODE on miniRAMBo boards
#define PRUSA_FARM
#endif
#endif //PRUSA_FARM_DISABLED
#endif //_CONFIG_H
