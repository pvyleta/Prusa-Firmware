#include <avr/pgmspace.h>
#include "eeprom.h"
#include "mmu2.h"
#include "mmu2_log.h"
#include "mmu2_reporting.h"
#include "mmu2_error_converter.h"
#include "mmu2_progress_converter.h"
#include "mmu2/error_codes.h"
#include "mmu2/buttons.h"
#include "menu.h"
#include "ultralcd.h"
#include "Filament_sensor.h"
#include "language.h"
#include "lcd.h"
#include "temperature.h"
#include "sound.h"

namespace MMU2 {

void BeginReport(CommandInProgress /*cip*/, ProgressCode ec) {
    custom_message_type = CustomMsg::MMUProgress;
    lcd_setstatuspgm( _T(ProgressCodeToText(ec)) );
}

void EndReport(CommandInProgress /*cip*/, ProgressCode /*ec*/) {
    // clear the status msg line - let the printed filename get visible again
    if (!printJobOngoing()) {
        lcd_setstatuspgm(MSG_WELCOME);
    }
    custom_message_type = CustomMsg::Status;
}

/**
 * @brief Renders any characters that will be updated live on the MMU error screen.
 *Currently, this is FINDA and Filament Sensor status and Extruder temperature.
 */
extern void ReportErrorHookDynamicRender(void){
    // beware - this optimization abuses the fact, that FindaDetectsFilament returns 0 or 1 and '0' is followed by '1' in the ASCII table
    lcd_putc_at(3, 2, mmu2.FindaDetectsFilament() + '0');
    lcd_putc_at(8, 2, fsensor.getFilamentPresent() + '0');

    // print active/changing filament slot
    lcd_set_cursor(10, 2);
    lcdui_print_extruder();

    // Print active extruder temperature
    lcd_set_cursor(16, 2);
    lcd_printf_P(PSTR("%3d"), (int)(degHotend(0) + 0.5));
}

/// Selected button on the error screen, 0 is the left one
static uint8_t errorScreenSelection;

struct ErrorScreenButtons {
    uint8_t op[2]; ///< operations of the left and the middle button
    uint8_t more; ///< index of the last button - "More": 1 on a screen with two buttons, 2 on a screen with three

    explicit ErrorScreenButtons(uint8_t ei) {
        const uint8_t button_operation = PrusaErrorButtons(ei);
        op[0] = BUTTON_OP_MIDDLE(button_operation);
        op[1] = BUTTON_OP_RIGHT(button_operation);
        more = op[1] == (uint8_t)ButtonOperations::NoOperation ? 1 : 2;
    }
};

/**
 * @brief Renders any characters that are static on the MMU error screen i.e. they don't change.
 * @param[in] ei Error code index
 */
static void ReportErrorHookStaticRender(uint8_t ei) {
    //! Show an error screen
    //! When an MMU error occurs, the LCD content will look like this:
    //! |01234567890123456789|
    //! |MMU FW update needed|     <- title/header of the error: max 20 characters
    //! |prusa.io/04504      |     <- URL max 20 characters
    //! |FI:1 FS:1  5>3 t201°|     <- status line, t is thermometer symbol
    //! |>Retry   >Done    >W|     <- buttons
    const ErrorScreenButtons buttons(ei);
    errorScreenSelection = buttons.more - 1; // default selection is the button next to "More"

    lcd_update_enable(false);
    lcd_clear();

    // Print title and header
    lcd_printf_P(PSTR("%.20s\nprusa.io/04%hu"), _TR(PrusaErrorTitle(ei)), PrusaErrorCode(ei) );

    ReportErrorHookSensorLineRender();

    // Render the choices
    const char *second = PrusaErrorButtonMore();
    const char *third = nullptr;
    uint8_t col = 18;
    if (buttons.more != 1) {
        third = second;
        second = _T(PrusaErrorButtonTitle(buttons.op[1]));
        col = 9;
    }
    lcd_show_choices_prompt_P(errorScreenSelection, _T(PrusaErrorButtonTitle(buttons.op[0])), second, col, third);
}

void ReportErrorHookSensorLineRender(){
    // Render static characters in third line
    lcd_puts_at_P(0, 2, PSTR("FI:  FS:    >  " LCD_STR_THERMOMETER "   " LCD_STR_DEGREE));
}


/**
 * @brief Monitors the LCD button selection without blocking MMU communication
 * @param[in] ei Error code index
 * @return 0 if there is no knob click --
 * 1 if user clicked 'More' and firmware should render
 * the error screen when ReportErrorHook is called next --
 * 2 if the user selects an operation and we would like
 * to exit the error screen. The MMU will raise the menu
 * again if the error is not solved.
 */
static uint8_t ReportErrorHookMonitor(uint8_t ei) {
    const ErrorScreenButtons buttons(ei);
    if (errorScreenSelection > buttons.more) {
        errorScreenSelection = buttons.more; // the error changed to one with fewer buttons
    }

    // Check if knob was rotated
    if (lcd_encoder) {
        if (lcd_encoder < 0) {
            if (errorScreenSelection != 0) {
                errorScreenSelection--;
            }
        } else if (errorScreenSelection != buttons.more) {
            errorScreenSelection++;
        }

        // Update '>' render only
        //! Three choices
        //! |>(left)>(mid)>(righ)|
        //! Two choices
        //! |>(left)          >M |
        for (uint8_t i = 0; i <= buttons.more; ++i) {
            lcd_putc_at(i == buttons.more ? 18 : i * 9, 3, errorScreenSelection == i ? '>' : ' ');
        }
        // Consume rotation event
        lcd_encoder = 0;
    }

    // Check if knob was clicked and consume the event
    if (!lcd_clicked()) {
        return 0; // continue monitoring
    }

    if (errorScreenSelection == buttons.more) {
        // 'More' show error description
        lcd_show_fullscreen_message_and_wait_P(_TX(PrusaErrorDesc(ei)));
        return 1;
    }
    SetButtonResponse((ButtonOperations)buttons.op[errorScreenSelection]);
    return 2;
}

static bool errorScreenRendered;

// Helper variable to monitor knob in MMU error screen in blocking functions e.g. manage_response
static bool is_mmu_error_monitor_active;

// Helper variable to stop rendering the error screen when the firmware is rendering complementary
// UI to resolve the error screen, for example tuning Idler Stallguard Threshold
// Set to false to allow the error screen to render again.
static bool putErrorScreenToSleep;

void CheckErrorScreenUserInput() {
    if (is_mmu_error_monitor_active) {
        // Call this every iteration to keep the knob rotation responsive
        // This includes when mmu_loop is called within manage_response
        ReportErrorHook((CommandInProgress)mmu2.GetCommandInProgress(), mmu2.GetLastErrorCode(), mmu2.MMULastErrorSource());
    }
}

bool TuneMenuEntered() {
    return putErrorScreenToSleep;
}

void ReportErrorHook(CommandInProgress /*cip*/, ErrorCode ec, uint8_t /*es*/) {
    if (putErrorScreenToSleep) return;

    // If the error code suddenly changes to OK, that means a button was pushed on the MMU
    // and the LCD should dismiss the error screen (action 2) until MMU raises a new error
    uint8_t action = 2;
    if (mmu2.MMUCurrentErrorCode() != ErrorCode::OK || mmu2.MMULastErrorSource() != MMU2::ErrorSourceMMU) {
        const uint8_t ei = PrusaErrorCodeIndex((ErrorCode)ec);
        if (!errorScreenRendered) {
            KEEPALIVE_STATE(PAUSED_FOR_USER);
            ReportErrorHookStaticRender(ei);
            errorScreenRendered = true;
        }
        is_mmu_error_monitor_active = true;
        ReportErrorHookDynamicRender(); // Render dynamic characters
        sound_wait_for_user();
        action = ReportErrorHookMonitor(ei);
    }

    if (action == 0) {
        return; // No choice selected, return to loop() to let MMU trigger a call to ReportErrorHook again
    }
    errorScreenRendered = false; // "More" was shown or a new error gets reported: render the screen next time
    if (action == 2) {
        // Exit error screen and enable lcd updates
        lcd_update_enable(true);
        lcd_return_to_status();
        sound_wait_for_user_reset();
        is_mmu_error_monitor_active = false;
        KEEPALIVE_STATE(IN_HANDLER);
    }
}

void ReportProgressHook(CommandInProgress cip, ProgressCode ec) {
    if (cip != CommandInProgress::NoCommand) {
        custom_message_type = CustomMsg::MMUProgress;
        lcd_setstatuspgm( _T(ProgressCodeToText(ec)) );
    }
}

TryLoadUnloadReporter::TryLoadUnloadReporter(float delta_mm)
: dpixel0(0)
, dpixel1(0)
, lcd_cursor_col(0)
, pixel_per_mm(0.5F * float(LCD_WIDTH) / (delta_mm))
{
    lcd_clearstatus();
}

TryLoadUnloadReporter::~TryLoadUnloadReporter() {
    // Delay the next status message just so
    // the user can see the results clearly
    lcd_reset_status_message_timeout();
}

void TryLoadUnloadReporter::Render(uint8_t col, bool sensorState) {
    // Set the cursor position each time in case some other
    // part of the firmware changes the cursor position
    lcd_insert_char_into_status(col, sensorState ? LCD_STR_SOLID_BLOCK[0] : '-');
    if (!lcd_update_enabled) lcdui_print_status_line();
}

void TryLoadUnloadReporter::Progress(bool sensorState){
    // Always round up, you can only have 'whole' pixels. (floor is also an option)
    dpixel1 = ceil((stepper_get_machine_position_E_mm() - planner_get_current_position_E()) * pixel_per_mm);
    if (dpixel1 - dpixel0) {
        dpixel0 = dpixel1;
        if (lcd_cursor_col > (LCD_WIDTH - 1)) lcd_cursor_col = LCD_WIDTH - 1;
        Render(lcd_cursor_col++, sensorState);
    }
}

void TryLoadUnloadReporter::DumpToSerial(){
    char buf[LCD_WIDTH + 1];
    lcd_getstatus(buf);
    for (uint8_t i = 0; i < sizeof(buf); i++) {
        // 0xFF is -1 when converting from unsigned to signed char
        // If the number is negative, that means filament is present
        buf[i] = (buf[i] < 0) ? '1' : '0';
    }
    buf[LCD_WIDTH] = 0;
    MMU2_ECHO_MSGLN(buf);
}

/// Disables MMU in EEPROM
void DisableMMUInSettings() {
    eeprom_update_byte_notify((uint8_t *)EEPROM_MMU_ENABLED, false);
    mmu2.Status();
}

void IncrementLoadFails(){
    eeprom_increment_byte((uint8_t *)EEPROM_MMU_LOAD_FAIL);
    eeprom_increment_word((uint16_t *)EEPROM_MMU_LOAD_FAIL_TOT);
}

void IncrementMMUFails(){
    eeprom_increment_byte((uint8_t *)EEPROM_MMU_FAIL);
    eeprom_increment_word((uint16_t *)EEPROM_MMU_FAIL_TOT);
}

bool cutter_enabled(){
    return eeprom_read_byte((uint8_t*)EEPROM_MMU_CUTTER_ENABLED) == EEPROM_MMU_CUTTER_ENABLED_enabled;
}

void MakeSound(SoundType s){
    Sound_MakeSound( (eSOUND_TYPE)s);
}

static void FullScreenMsg(const char *pgmS, uint8_t slot){
    lcd_update_enable(false);
    lcd_clear();
    lcd_puts_at_P(0, 1, pgmS);
    lcd_print(' ');
    lcd_print(slot + 1);
}

void FullScreenMsgCut(uint8_t slot){
    FullScreenMsg(_T(MSG_CUT_FILAMENT), slot);
}

void FullScreenMsgEject(uint8_t slot){
    FullScreenMsg(_T(MSG_EJECT_FROM_MMU), slot);
}

void FullScreenMsgTest(uint8_t slot){
    FullScreenMsg(_T(MSG_TESTING_FILAMENT), slot);
}

void FullScreenMsgLoad(uint8_t slot){
    FullScreenMsg(_T(MSG_LOADING_FILAMENT), slot);
}

void FullScreenMsgRestoringTemperature(){
    lcd_display_message_fullscreen_P(_TX(MSG_MMU_RESTORE_TEMP));
}

void ScreenUpdateEnable(){
    lcd_update_enable(true);
}

void ScreenClear(){
    lcd_clear();
}

struct TuneItem {
    uint8_t address;
    uint8_t minValue;
    uint8_t maxValue;
} __attribute__((packed));

static const TuneItem TuneItems[] PROGMEM = {
  { (uint8_t)Register::Selector_sg_thrs_R, 1, 4},
  { (uint8_t)Register::Idler_sg_thrs_R, 2, 10},
};

static_assert(sizeof(TuneItems)/sizeof(TuneItem) == 2);

struct _menu_tune_data_t
{
    menu_data_edit_t reserved; //13 bytes reserved for number editing functions
    int8_t status;             // 1 byte
    uint8_t currentValue;      // 1 byte
    TuneItem item;             // 3 bytes
};

static_assert(sizeof(_menu_tune_data_t) == 18);
static_assert(sizeof(menu_data)>= sizeof(_menu_tune_data_t),"_menu_tune_data_t doesn't fit into menu_data");

void tuneIdlerStallguardThresholdMenu() {
    static _menu_tune_data_t * const _md = (_menu_tune_data_t*)&(menu_data[0]);

    // Do not timeout the screen, otherwise there will be FW crash (menu recursion)
    lcd_timeoutToStatus.stop();
    if (_md->status == 0)
    {
        _md->status = 1; // Menu entered for the first time

        // Fetch the TuneItem from PROGMEM
        const uint8_t offset = (mmu2.MMUCurrentErrorCode() == ErrorCode::HOMING_IDLER_FAILED) ? 1 : 0;
        memcpy_P(&(_md->item), &TuneItems[offset], sizeof(TuneItem));

        // Fetch the value which is currently in MMU EEPROM
        mmu2.ReadRegister(_md->item.address);
        _md->currentValue = mmu2.GetLastReadRegisterValue();
    }

    MENU_BEGIN();
    ON_MENU_LEAVE(
        mmu2.WriteRegister(_md->item.address, (uint16_t)_md->currentValue);
        putErrorScreenToSleep = false;
        lcd_return_to_status();
        return;
    );
    MENU_ITEM_BACK_P(_T(MSG_DONE));
    MENU_ITEM_EDIT_int3_P(
        _T(MSG_MMU_SENSITIVITY),
        &_md->currentValue,
        _md->item.minValue,
        _md->item.maxValue
    );
    MENU_END();
}

void tuneIdlerStallguardThreshold() {
    if ((CommandInProgress)mmu2.GetCommandInProgress() != NoCommand)
    {
        // Workaround to mitigate an issue where the Tune menu doesn't
        // work if the MMU is running a command. For example the Idler
        // homing fails during toolchange.
        // To save the print, make the Tune button unresponsive for now.
        return;
    }

    putErrorScreenToSleep = true;
    menu_submenu(tuneIdlerStallguardThresholdMenu);
}

} // namespace MMU2
