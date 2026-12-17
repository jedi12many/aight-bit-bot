# Protocol

One message per sentence, server to C64. Integers are little-endian.

| Bytes | Field |
|---|---|
| 2 | `AF` |
| 2 | Ultimate Audio divider (6250000 / sample rate) |
| 4 | audio length in bytes |
| 1 | bits 0-2 mood: 0 neutral, 1 happy, 2 sad, 3 annoyed, 4 surprised, 5 thinking; bits 3-6 effect: 0 none, 1 fireworks, 2 hearts, 3 sparkle, 4 glitch; bit 7 set for a later sentence of the same reply |
| 2 | number of mouth frames (at most 1200) |
| n | mouth position per 50 ms, 0 (shut) to 3 |
| length | signed 8-bit mono PCM |

## C64 to server

Single bytes: `T` start listening, `S` stop and answer, `P` next character.
