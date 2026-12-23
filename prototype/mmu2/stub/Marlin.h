#pragma once
#include <stdint.h>
#include <string>
#include <avr/pgmspace.h>
extern std::string serial; // what the printer sends to the PC
struct Ser {
    void write(uint8_t c) { serial += (char)c; }
    void print(const char *s) { serial += s; }
    void println(const char *s = "") { serial += s; serial += '\n'; }
};
extern Ser MYSERIAL;
inline void serialprintPGM(const char *s) { serial += s; }
#define SERIAL_ECHO_START serialprintPGM("echo:")
#define SERIAL_ECHOLN(x) MYSERIAL.println(x)
#define SERIAL_ECHO(x) MYSERIAL.print(x)
#define SERIAL_ECHORPGM(x) serialprintPGM(x)
#define SERIAL_ECHOPGM(x) serialprintPGM(x)
#define SERIAL_ECHOLNPGM(x) MYSERIAL.println(x)
