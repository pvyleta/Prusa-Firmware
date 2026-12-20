// fast_sqrt: square root bit for bit equal to avr-libc's sqrt() (IEEE correctly rounded), about twice as fast.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

float fast_sqrt(float x);

#ifdef __cplusplus
}
#endif
