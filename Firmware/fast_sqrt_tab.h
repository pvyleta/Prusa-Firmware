// Table of fast_sqrt.c, also read by prototype/input_shaping/host/fast_sqrt_model.c.
// Pairs (S, Y) at the nodes t = 1 + j/16 for j < 16 and t = 2 * (1 + (j-16)/16) for 16 <= j <= 32 (interval h =
// 1/16 or 2/16): S = round((sqrt(t) + 0.5 * e_s) * 2^15), Y = round((1/sqrt(t) - 0.9 * e_y) * 2^15), with e_s and
// e_y = h^2/8 * |f''(t)| the error of linear interpolation of f = sqrt and 1/sqrt between nodes. The shifts centre
// that error, which keeps the Newton estimate within -1.16 .. +1.13 of the exact result (host model).
// S at t = 4 (65537) is stored mod 2^16: only S[32] - S[31] is used, mod 2^16.
    32770, 32757, 33778, 31780, 34757, 30886, 35710, 30063,
    36637, 29302, 37542, 28597, 38425, 27940, 39289, 27326,
    40134, 26751, 40961, 26211, 41772, 25702, 42568, 25222,
    43349, 24768, 44116, 24337, 44870, 23928, 45612, 23539,
    46344, 23163, 47770, 22472, 49154, 21840, 50501, 21258,
    51813, 20720, 53092, 20221, 54341, 19756, 55562, 19322,
    56757, 18916, 57928, 18534, 59075, 18174, 60200, 17835,
    61305, 17513, 62390, 17209, 63456, 16920, 64505, 16645,
        1, 16383,
