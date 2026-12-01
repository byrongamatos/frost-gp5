#ifndef FROST_QUICK_PRESET_WIRE_H
#define FROST_QUICK_PRESET_WIRE_H
#include "preset_wire.h"
#define FROST_QUICK_COMMAND 0x7f4du
/* Header layout for N = FROST_SLOT_COUNT slots (9-slot work; for six slots: order at 17..19
 * in 3-bit fields, IR mask at 20, reserved 21, {type,flags} pairs at 22, 34-byte header).
 * Order uses 3 bits per slot up to 8 slots, else 4. */
#define FROST_QUICK_ORDER_AT 17u
#define FROST_QUICK_ORDER_BITS (FROST_SLOT_COUNT<=8u?3u:4u)
#define FROST_QUICK_ORDER_BYTES ((FROST_QUICK_ORDER_BITS*FROST_SLOT_COUNT+7u)/8u)
#define FROST_QUICK_MASK_AT (FROST_QUICK_ORDER_AT+FROST_QUICK_ORDER_BYTES)
#define FROST_QUICK_MASK_BYTES ((FROST_SLOT_COUNT+7u)/8u)
#define FROST_QUICK_RESERVED_AT (FROST_QUICK_MASK_AT+FROST_QUICK_MASK_BYTES)
#define FROST_QUICK_SLOTS_AT (FROST_QUICK_RESERVED_AT+1u)
#define FROST_QUICK_HEADER (FROST_QUICK_SLOTS_AT+2u*FROST_SLOT_COUNT)
/* Header plus eight float parameters (5 bytes each) per slot: 274 bytes for six slots.
 * Capped at the controller's 400-byte link payload (DSP_RAW_MAX), so nine slots take
 * 400; a request that would not fit is never sent: the controller uses the compact
 * preset transfer instead. */
#define FROST_QUICK_WORST (FROST_QUICK_HEADER+40u*FROST_SLOT_COUNT)
#define FROST_QUICK_MAX_BYTES (FROST_QUICK_WORST<400u?FROST_QUICK_WORST:400u)
#define FROST_QUICK_REPLY_BYTES 32u
#define FROST_QUICK_CAP_RETAIN_IR 1u
#define FROST_QUICK_CAP_QUIET 2u
#define FROST_QUICK_CAPS (FROST_QUICK_CAP_RETAIN_IR|FROST_QUICK_CAP_QUIET)
/* Lossless recall, version1. u32 version/token/base_revision at 4/8/12;
 * pre_count at16, packed slot order at FROST_QUICK_ORDER_AT; retained-IR stable-slot mask at FROST_QUICK_MASK_AT,
 * a reserved zero byte; N {type,enabled|policy<<1} at FROST_QUICK_SLOTS_AT (six slots: 17..19, 20, 21, 22). Parameters follow in slot order:
 * byte0..249 = exact integer -100..149, byte250 + raw float32 otherwise.
 * Built-in IR is resolved before the same atomic route commit. The internal
 * resolver must initialize both IR entries (unused taps/coefficients zero);
 * mask0 never inherits assets. A negotiated retained slot copies its current
 * coefficients into the pending snapshot before the atomic commit. Status is a
 * 12-byte frame with the original mutation token, never a second mutation.
 * Negotiated QUIET: a 16-byte request with the mutation token and base
 * revision fades to silence before decoding the full request. Repeat until
 * APPLIED/phase4. The full request commits at silence and warms two blocks
 * (phase5) before fading in. A 1-second quiet timeout restores the old sound.
 * Reply words: version,token,status,revision,phase,token_floor,capabilities (FROST_QUICK_CAP_*). */
#endif
