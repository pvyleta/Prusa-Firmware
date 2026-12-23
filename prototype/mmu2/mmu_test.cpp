// The printer's side of the MMU protocol against a simulated MMU:
// - 60 random runs on a clean line: every request, state and log line as with the code of firmware
//   3.14 (sum over the trace, taken from that code)
// - 60 random runs on a disturbed line: no memory error (sanitizers), requests stay valid, and the
//   communication works again once the line is clean
// - a damaged reply is not taken as "accepted", the log shows the bytes which were received
#include "Marlin.h"
#include <util/crc16.h>
#include "mmu2_fsensor.h"
#include "mmu2_supported_version.h"
#define private public
#include "mmu2_protocol_logic.h"
#undef private

using namespace MMU2;

static constexpr uint32_t REFERENCE = 0x5b502f20; // clean runs with firmware 3.14

std::string serial;
Ser MYSERIAL;
uint32_t now;
static std::deque<uint8_t> rx; // MMU -> printer
static std::string received; // bytes the printer has read
static std::string tx; // printer -> MMU
static bool fsensor;
static int fails;
static std::mt19937 rng;
static unsigned R(unsigned n) { return rng() % n; }
static void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    fails += !ok;
}

namespace MMU2 {
FilamentState WhereIsFilament() { return fsensor ? FilamentState::AT_FSENSOR : FilamentState::NOT_PRESENT; }
void MMU2Serial::begin(uint32_t) {}
void MMU2Serial::close() {}
void MMU2Serial::flush() {}
int MMU2Serial::read() {
    if (rx.empty()) return -1;
    const uint8_t c = rx.front();
    rx.pop_front();
    received += (char)c;
    return c;
}
void MMU2Serial::write(const uint8_t *b, size_t n) { tx.append((const char *)b, n); }
MMU2Serial mmu2Serial;
}

static uint8_t crc(uint8_t c, std::initializer_list<int> bytes) {
    for (uint8_t b : bytes) c = _crc8_ccitt_update(c, b);
    return c;
}

struct Mmu {
    uint8_t cmd = 'X', value = 0;
    int left = 0; // progress reports until the command is finished
    bool noisy = false, badRequest = false;
    std::string line;

    void reply(uint8_t code, uint8_t v, uint16_t v2, char p, uint16_t pv) {
        const uint8_t c = crc(0, { code, v, v2 & 0xff, v2 >> 8, (uint8_t)p, pv & 0xff, pv >> 8 });
        char s[40];
        const int n = pv ? sprintf(s, "%c%x %c%x*%x\n", code, v, p, pv, c) : sprintf(s, "%c%x %c*%x\n", code, v, p, c);
        rx.insert(rx.end(), s, s + n);
        if (noisy && !R(15)) {
            const size_t i = rx.size() - 1 - R(n);
            if (R(2)) rx[i] = R(256);
            else rx.erase(rx.begin() + i);
        }
        if (noisy && !R(60)) for (char c : std::string("ok\n")) rx.push_back(c);
    }

    void request() {
        if (noisy && !R(25)) return; // lost
        int v = 0, v2 = 0, c = 256;
        const char q = line[0];
        if (q == 'W') sscanf(line.c_str() + 1, "%x %x*%x", (unsigned *)&v, (unsigned *)&v2, (unsigned *)&c);
        else sscanf(line.c_str() + 1, "%x*%x", (unsigned *)&v, (unsigned *)&c);
        if (c != crc(0, { (uint8_t)q, v, v2 & 0xff, v2 >> 8 })) badRequest = true;
        static const uint16_t version[4] = { mmuVersionMajor, mmuVersionMinor, mmuVersionPatch, 900 };
        switch (q) {
        case 'S': reply(q, v, 0, 'A', version[v & 3]); break;
        case 'f': reply(q, v, 0, 'A', 0); break;
        case 'W':
        case 'B': reply(q, v, 0, R(9) ? 'A' : 'R', v2); break;
        case 'R': { const uint16_t r = v == 8 ? R(2) : rng(); reply(q, v, 0, 'A', r); break; }
        case 'Q':
            if (left > 0) {
                left--;
                const char p = "PPPPPEB"[R(7)];
                const uint16_t r = p == 'P' ? R(29) : p == 'B' ? R(3) : 0x8000 | R(0x8000);
                reply(cmd, value, 0, p, r);
            } else {
                reply(cmd, value, 0, 'F', 0);
            }
            break;
        default: // commands
            if (R(15)) {
                cmd = q;
                value = v;
                left = R(8);
                reply(q, v, 0, 'A', 0);
            } else {
                reply(q, v, 0, 'R', 0);
            }
        }
    }

    void run() {
        for (char c : tx) {
            if (c != '\n') {
                line += c;
            } else {
                request();
                line.clear();
            }
        }
        tx.clear();
    }
};

static uint32_t sum = 2166136261u;
static void add(const std::string &s) {
    for (uint8_t c : s) sum = (sum ^ c) * 16777619u;
}

static void reset() {
    rx.clear();
    tx.clear();
    serial.clear();
    received.clear();
    fsensor = false;
}

static ProtocolLogic *connected() {
    reset();
    auto *l = new ProtocolLogic(&mmu2Serial, 30, 20);
    Mmu mmu;
    l->Start();
    for (int i = 0; i < 500 && !(l->Running() && l->currentScope == ProtocolLogic::Scope::Idle && l->scopeState == ProtocolLogic::ScopeState::Ready); ++i) {
        now += 10;
        mmu.run();
        l->Step();
    }
    return l;
}

/// @returns false when the communication didn't recover on the clean line at the end
static bool randomRun(unsigned seed, bool noisy) {
    rng.seed(seed);
    reset();
    now = R(100000);
    ProtocolLogic l(&mmu2Serial, 30, 20);
    Mmu mmu;
    mmu.noisy = noisy;
    l.Start();
    for (int i = 0; i < 6000; ++i) {
        now += R(20) ? R(60) : R(3000);
        if (!R(40)) fsensor = !fsensor;
        if (!R(60)) {
            const uint8_t slot = R(5);
            switch (R(7)) {
            case 0: l.ToolChange(slot); break;
            case 1: l.Statistics(); break;
            case 2: l.ResetMMU(R(2) ? 0 : 42); break;
            case 3: l.Button(R(4)); break;
            case 4: l.Home(0); break;
            case 5: l.ReadRegister(R(256)); break;
            case 6: { const uint8_t a = R(256); l.WriteRegister(a, R(3) ? rng() : 0); break; }
            }
        }
        if (!R(500)) l.ResetRetryAttempts();
        if (!R(100)) l.SetInAutoRetry(R(2));
        const int st = (int)l.Step();
        if (!noisy) {
            char s[120];
            sprintf(s, "%d %x %d %d %d %d %d %u %d\n", st, (unsigned)l.Error(), (int)l.Progress(), (int)l.Button(), l.CommandInProgress(),
                l.RetryAttempts(), l.FindaPressed(), l.FailStatistics(), (int)l.currentScope);
            // the bytes after "last bytes:" are checked below, 3.14 shows wrong ones
            for (size_t p; (p = serial.find("last bytes: ")) != std::string::npos;) serial.erase(p + 10, serial.find('\n', p) - p - 10);
            add(s + tx + serial);
        }
        serial.clear();
        received.clear();
        mmu.run();
    }
    mmu.noisy = false;
    bool idle = false;
    for (int i = 0; i < 3000 && !idle; ++i) {
        now += 20;
        l.Step();
        mmu.run();
        idle = i > 1500 && l.Running() && l.currentScope == ProtocolLogic::Scope::Idle;
    }
    return idle && !mmu.badRequest;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    int bad = 0;
    for (unsigned s = 1; s <= 60; ++s) bad += !randomRun(s, false);
    printf("     trace %08x, reference %08x\n", sum, REFERENCE);
    check(!bad, "60 random runs on a clean line: requests valid, idle at the end");
    check(sum == REFERENCE, "60 random runs on a clean line: same as firmware 3.14");

    // a reply cut down to "k": the reply before it was "accepted", this one says nothing
    ProtocolLogic *l = connected();
    check(l->Running(), "connected");
    l->ResetMMU(42);
    for (char c : std::string("X2a A*")) rx.push_back(c);
    char s[8];
    sprintf(s, "%x\n", crc(0, { 'X', 42, 0, 0, 'A', 0, 0 }));
    for (char c : std::string(s)) rx.push_back(c);
    l->Step();
    check(l->Error() == ErrorCode::RUNNING, "accepted reply starts the command");
    delete l;
    l = connected();
    l->Home(0);
    for (char c : std::string("ok\n")) rx.push_back(c);
    rx.erase(rx.begin() + 1);
    const StepStatus st1 = l->Step();
    (void)st1;
    check(l->Error() != ErrorCode::RUNNING, "damaged reply isn't taken as accepted");
    delete l;

    // the error log shows the last 16 bytes received; a complete message starts at the first byte of the
    // buffer, which is shown last
    l = connected();
    l->Home(0);
    received.clear();
    for (char c : std::string("H0 R*")) rx.push_back(c);
    sprintf(s, "%x\n", crc(0, { 'H', 0, 0, 0, 'R', 0, 0 }));
    for (char c : std::string(s)) rx.push_back(c);
    serial.clear();
    l->Step();
    std::string expect;
    for (size_t i = received.size(); i--;) {
        sprintf(s, " %02x", (uint8_t)received[i]);
        expect += s;
    }
    check(serial.find("last bytes:") != std::string::npos && serial.find(expect + "\n") != std::string::npos, "error log shows the bytes received");
    delete l;

    bad = 0;
    for (unsigned s = 1001; s <= 1060; ++s) bad += !randomRun(s, true);
    check(!bad, "60 random runs on a disturbed line: requests valid, works again afterwards");
    printf(fails ? "mmu protocol: FAILED\n" : "mmu protocol: all passed\n");
    return fails != 0;
}
