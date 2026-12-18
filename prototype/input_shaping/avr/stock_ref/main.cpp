// Harness around the *stock* stepper interrupt (3.14.1, linear advance compiled in, endstop
// checks off as during a print), fed with the same blocks as the FTS harness.
#include "stock_stepper_gen.inc" // the stock interrupt; same translation unit as in the firmware
#include "fts_core.h"
#define TEST_PROGMEM PROGMEM
#include BLOCKS_H

MSerialStub MSerial;
volatile uint8_t tmc_stub_silent = 1;
volatile uint32_t spin;

// A small planner-like ring: the main loop converts blocks ahead of the interrupt, so the
// interrupt finds them ready in RAM exactly as it does in the firmware.
#define RING 4
static block_t ring[RING];
static volatile uint8_t ring_head, ring_tail;
static uint16_t next_blk;
static volatile uint8_t all_queued;

block_t *plan_get_current_block()
{
    if (ring_head == ring_tail) return 0;
    block_t *b = &ring[ring_tail];
    b->busy = true;
    return b;
}
void plan_discard_current_block()
{
    if (ring_head != ring_tail) ring_tail = (ring_tail + 1) & (RING - 1);
}

static void queue_block()
{
    uint8_t nh = (ring_head + 1) & (RING - 1);
    if (nh == ring_tail || next_blk >= TEST_NBLOCKS) return;
    fts_block_t f;
    memcpy_P(&f, &test_blocks[next_blk++], sizeof(f));
    block_t *b = &ring[ring_head];
    memset(b, 0, sizeof(*b));
    for (uint8_t a = 0; a < 4; ++a) b->steps[a].wide = f.steps[a];
    b->step_event_count.wide = f.step_event_count;
    b->direction_bits = f.direction_bits;
    b->accelerate_until = f.accelerate_until;
    b->decelerate_after = f.decelerate_after;
    b->nominal_rate = f.nominal_rate;
    b->initial_rate = f.initial_rate;
    b->final_rate = f.final_rate;
    b->acceleration_rate = f.acceleration_rate;
    if (f.step_event_count < 32768) b->flag |= BLOCK_FLAG_DDA_LOWRES;
    ring_head = nh;
    if (next_blk >= TEST_NBLOCKS) all_queued = 1;
}

int main()
{
    DDRB = 0xFF; DDRC = 0xFF; DDRL = 0xFF;
    while (!all_queued && ((ring_head + 1) & (RING - 1)) != ring_tail) queue_block();
    // timer set-up as in st_init()
    TCCR1A = 0;
    TCCR1B = _BV(WGM12) | _BV(CS11);
    OCR1A = 0x4000;
    TCNT1 = 0;
    nextMainISR = 0;
    nextAdvanceISR = ADV_NEVER;
    main_Rate = ADV_NEVER;
    current_adv_steps = 0;
    PORTB |= 1; // started
    ENABLE_STEPPER_DRIVER_INTERRUPT();
    sei();
    for (;;) {
        spin++;
        queue_block();
        if (all_queued && ring_head == ring_tail && current_block == 0) PORTB |= 2;
    }
}
