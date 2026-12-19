// Drives the bed PWM interrupt (TIMER0_OVF in heatbed_pwm.cpp) in simavr: timer 0 set up as in
// timer02.c, a new bed duty every second from a fixed list (0, 1, small, middle, 126, 127, and
// "disabled" as during bed levelling). The runner records the heater pin (OC0B, PG5).
#include <avr/io.h>
#include <avr/interrupt.h>
unsigned char soft_pwm_bed;
extern bool bedPWMDisabled;
static const uint8_t duty[] = {0, 1, 5, 20, 64, 100, 126, 127, 64, 255, 33, 0, 90, 255, 127, 3};
static volatile uint8_t step;
static uint8_t tick;
ISR(TIMER1_COMPA_vect) // every 25 ms
{
    if (++tick < 40) return;
    tick = 0;
    if (++step >= sizeof(duty)) { PORTB |= 1; return; } // done
    uint8_t d = duty[step];
    bedPWMDisabled = (d == 255); // 255: as during probing, the automaton holds its state
    if (d != 255) soft_pwm_bed = d;
    PORTB = (PORTB & ~0x0E) | (step & 7) << 1; // stretch number for the runner
}
int main()
{
    DDRB = 0x0F;
    DDRG |= 1 << 5;
    soft_pwm_bed = duty[0];
    TCNT0 = 0; OCR0B = 255;
    TCCR0A = (1 << WGM01) | (1 << WGM00) | (1 << COM0B1) | (1 << COM0B0);
    TCCR0B = (1 << CS01);
    TIMSK0 |= (1 << TOIE0);
    TCCR1A = 0; TCCR1B = (1 << WGM12) | (1 << CS11) | (1 << CS10); OCR1A = 6249; TIMSK1 = 1 << OCIE1A;
    sei();
    for (;;) {}
}
