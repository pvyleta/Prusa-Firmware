// simavr runner with a simulated ADXL345 on PH1 (SCL) / PH0 (SDA): an open-drain I2C bus with
// pull-ups, an I2C slave at 0x53, and checks that the AVR never drives a line high.
// Usage: sim_adxl <avr_test.elf>. Exit status 0 = all checks passed.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/sim_io.h>
#include <simavr/avr_ioport.h>

#define A_PINH 0x100
#define A_DDRH 0x101
#define A_PORTH 0x102
#define A_GPIOR0 0x3E
#define A_GPIOR1 0x4A
#define A_GPIOR2 0x4B
#define SDA 0x01
#define SCL 0x02

static avr_t *avr;
static uint8_t ddr, port, slave_low, scl = 1, sda = 1, done;
static unsigned long drive_high;
static int mode = 1; // 0 absent, 1 ADXL345, 2 ADXL345 stuck mid-read, 3 other device
// slave state
enum { IDLE, RX, ACK_OUT, TX, ACK_IN, WAIT };
static int phase = IDLE, bits, is_addr, reading, tx_bit, ack_in;
static uint8_t sh, txb, ptr, regs[64], data_read;
static uint16_t sample;
static uint8_t wr_log[64]; // last value written to each register
// timing
static avr_cycle_count_t t_rise, t_fall, min_high = ~0ull, min_low = ~0ull;
static unsigned long scl_pulses;

static uint8_t rd(uint8_t r) {
    if (mode == 3 && r == 0) return 0x12;
    if (r == 0x39) return 5; // FIFO_STATUS: 5 entries
    if (r >= 0x32 && r <= 0x37) {
        int16_t v[3] = { (int16_t)sample, (int16_t)(-2 * (int16_t)sample), (int16_t)(256 + sample) };
        int16_t x = v[(r - 0x32) / 2];
        data_read = 1;
        return (r & 1) ? (uint8_t)((uint16_t)x >> 8) : (uint8_t)x;
    }
    return regs[r & 63];
}

static void update(void);

static void slave_edge(int old_scl, int old_sda) {
    if (mode == 0) return;
    if (scl && old_scl && old_sda && !sda) { // START
        phase = RX; bits = 0; is_addr = 1; sh = 0; return;
    }
    if (scl && old_scl && !old_sda && sda) { // STOP
        if (data_read) { sample++; data_read = 0; }
        phase = IDLE; return;
    }
    if (!old_scl && scl) { // rising
        if (phase == RX) { sh = (uint8_t)(sh << 1) | sda; bits++; }
        else if (phase == ACK_IN) ack_in = !sda;
        else if (phase == TX || phase == ACK_OUT || phase == IDLE || phase == WAIT) {}
    } else if (old_scl && !scl) { // falling
        if (phase == RX && bits == 8) {
            if (getenv("I2CDBG")) fprintf(stderr, "byte %02x addr=%d ptr=%02x cyc=%llu\n", sh, is_addr, ptr, (unsigned long long)avr->cycle);
            int ack = 1;
            if (is_addr) {
                if ((sh >> 1) != 0x53) { ack = 0; phase = IDLE; }
                else reading = sh & 1;
                is_addr = 0;
                if (ack && !reading) ptr = 0xFF; // next byte is the register pointer
            } else if (ptr == 0xFF) ptr = sh & 63;
            else { regs[ptr] = sh; wr_log[ptr] = sh; ptr = (ptr + 1) & 63; }
            if (ack) { slave_low = 1; phase = ACK_OUT; }
        } else if (phase == ACK_OUT) {
            slave_low = 0;
            if (reading && getenv("I2CDBG")) fprintf(stderr, "tx from %02x\n", ptr);
            if (reading) { txb = rd(ptr); ptr = (ptr + 1) & 63; tx_bit = 7; slave_low = !(txb & 0x80); phase = TX; }
            else { phase = RX; bits = 0; sh = 0; }
        } else if (phase == TX) {
            if (--tx_bit >= 0) slave_low = !((txb >> tx_bit) & 1);
            else { slave_low = 0; phase = ACK_IN; }
        } else if (phase == ACK_IN) {
            if (ack_in) { txb = rd(ptr); ptr = (ptr + 1) & 63; tx_bit = 7; slave_low = !(txb & 0x80); phase = TX; }
            else phase = WAIT;
        }
    }
}

static void update(void) {
    for (int guard = 0; guard < 4; ++guard) {
        const int n_scl = !((ddr & SCL) && !(port & SCL));
        const int n_sda = !(((ddr & SDA) && !(port & SDA)) || slave_low);
        if (n_scl == scl && n_sda == sda) break;
        const int o_scl = scl, o_sda = sda;
        if (n_scl != scl) {
            if (n_scl) { t_rise = avr->cycle; if (t_fall && avr->cycle - t_fall < min_low) min_low = avr->cycle - t_fall; }
            else { t_fall = avr->cycle; if (t_rise && avr->cycle - t_rise < min_high) min_high = avr->cycle - t_rise; scl_pulses++; }
        }
        scl = n_scl; sda = n_sda;
        slave_edge(o_scl, o_sda);
    }
    avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('H'), 0), sda);
    avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('H'), 1), scl);
}

static void w_port(avr_t *a, avr_io_addr_t addr, uint8_t v, void *p) {
    (void)a; (void)p;
    if (addr == A_DDRH) ddr = v; else port = v;
    if ((ddr & port & (SDA | SCL))) drive_high++;
    update();
}

static uint8_t res[16][2]; static int nres, half_byte; static uint8_t tag;
static void w_gpior(avr_t *a, avr_io_addr_t addr, uint8_t v, void *p) {
    (void)a; (void)p;
    if (addr == A_GPIOR0) {
        if (!half_byte) tag = v; else if (nres < 16) { res[nres][0] = tag; res[nres][1] = v; nres++; }
        half_byte ^= 1;
    } else if (addr == A_GPIOR1) {
        mode = v; phase = IDLE; slave_low = 0;
        if (mode == 2) { mode = 1; phase = TX; txb = 0; tx_bit = 5; slave_low = 1; } // stuck sending a 0
        sda = !(((ddr & SDA) && !(port & SDA)) || slave_low); // the sensor's own change: no START/STOP
        update();
    } else if (addr == A_GPIOR2 && v == 0xFF) done = 1;
}

static void dump(void) { for (int i = 0; i < nres; ++i) printf("%c=%02x ", res[i][0], res[i][1]); printf("\n"); }
static int val(char t) { for (int i = 0; i < nres; ++i) if (res[i][0] == t) return res[i][1]; return -1; }

int main(int argc, char **argv) {
    elf_firmware_t f; memset(&f, 0, sizeof f);
    if (argc < 2 || elf_read_firmware(argv[1], &f)) { fprintf(stderr, "usage: sim_adxl test.elf\n"); return 2; }
    avr = avr_make_mcu_by_name("atmega2560");
    avr_init(avr); f.frequency = 16000000; avr_load_firmware(avr, &f);
    regs[0] = 0xE5;
    avr_register_io_write(avr, A_DDRH, w_port, NULL);
    avr_register_io_write(avr, A_PORTH, w_port, NULL);
    avr_register_io_write(avr, A_GPIOR0, w_gpior, NULL);
    avr_register_io_write(avr, A_GPIOR1, w_gpior, NULL);
    avr_register_io_write(avr, A_GPIOR2, w_gpior, NULL);
    update();
    while (!done && avr->cycle < 200000000ull) {
        int st = avr_run(avr);
        if (st == cpu_Done || st == cpu_Crashed) break;
    }
    dump(); int fail = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL " __VA_ARGS__); printf("\n"); fail = 1; } } while (0)
    CHECK(done, "run did not finish");
    CHECK(val('O') == 1, "start-up: UART2 left on or a line not released by adxl345_boot()");
    CHECK(val('I') == 0, "init after a stuck bus: %d", val('I'));
    CHECK(val('D') == 0xE5, "device ID %02x", val('D'));
    CHECK(val('S') == 0, "%d bad samples of 200", val('S'));
    CHECK(sample == 200, "sensor saw %u data reads, expected 200", sample);
    CHECK(wr_log[0x31] == 0x0B && wr_log[0x2C] == 0x0E && wr_log[0x38] == 0x80, "configuration DATA_FORMAT %02x BW_RATE %02x FIFO_CTL %02x", wr_log[0x31], wr_log[0x2C], wr_log[0x38]);
    CHECK(regs[0x2D] == 0x00, "POWER_CTL after stop %02x (standby expected)", regs[0x2D]);
    CHECK(val('N') == 2 && val('n') == 0, "no device: result %d, ID %d", val('N'), val('n'));
    CHECK(val('A') == 0xFF, "FIFO status with no device: %d (bus error 255 expected)", val('A'));
    CHECK(val('B') == 3 && val('b') == 0x12, "wrong device: result %d, ID %d", val('B'), val('b'));
    CHECK(val('U') == 1 && val('u') == 1, "MMU UART on: result %d, DDRH unchanged %d", val('U'), val('u'));
    CHECK(drive_high == 0, "AVR drove a line high %lu times", drive_high);
    CHECK(!(ddr & (SDA | SCL)), "lines not released at the end");
    const double hi = min_high / 16.0, lo = min_low / 16.0; // us
    printf("SCL: %lu clocks, min high %.2f us, min low %.2f us (needed: 3.0 us for the 3.3 V pull-ups to reach the input high level)\n", scl_pulses, hi, lo);
    CHECK(hi >= 3.0 && lo >= 3.0, "SCL high or low shorter than 3.0 us");
    printf("%s\n", fail ? "ADXL345 driver: FAILED" : "ADXL345 driver: all checks passed");
    return fail;
}
