#ifndef FROST_EXPRESSION_WIRE_H
#define FROST_EXPRESSION_WIRE_H
/* Expression pedal position, controller -> DSP (WAH with EXP ON,
 * docs/Midi%20Command.md). A light command: the DSP only stores the value, so a
 * pedal sweep does not cost a slot write per step.
 * Request (12 bytes): [u16 cmd][u16 len] version 1, value 0..127 (MIDI CC 11).
 * Reply (8 bytes): [u16 cmd][u16 len] status (FROST_SLOT_APPLIED or an error). */
#define FROST_EXPRESSION_COMMAND 0x7f52u
#define FROST_EXPRESSION_REQUEST_BYTES 12u
#define FROST_EXPRESSION_REPLY_BYTES 8u
#endif
