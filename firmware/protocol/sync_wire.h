#ifndef FROST_SYNC_WIRE_H
#define FROST_SYNC_WIRE_H
#include "slot_wire.h"
#include "engine/metadata.h"
/* Read-only route status, request [cmd,len,version,token]. Reply:
 * [cmd,len,version,token,status,revision,phase,fade_position,pre_count,
 * N u8 types indexed by slot ID, N u8 ordered slot IDs, zero pad to a word]
 * (N = FROST_SLOT_COUNT; 44 bytes for six slots). */
#define FROST_ROUTE_SLOT_BYTES ((2u*FROST_SLOT_COUNT+3u)&~3u)
#define FROST_ROUTE_STATUS_COMMAND 0x7f41u
#define FROST_ROUTE_STATUS_REQUEST_BYTES 12u
#define FROST_ROUTE_STATUS_REPLY_BYTES (32u+FROST_ROUTE_SLOT_BYTES)
/* Route write [cmd,len,version,token,expected_revision,pre_count,
 * N u8 types by slot ID, N u8 ordered slot IDs, zero pad] (32 bytes for six).
 * Reply is the same route snapshot layout as status, with command 0x7f42. */
#define FROST_ROUTE_WRITE_COMMAND 0x7f42u
#define FROST_ROUTE_WRITE_REQUEST_BYTES (20u+FROST_ROUTE_SLOT_BYTES)
#define FROST_ROUTE_WRITE_WORDS ((FROST_ROUTE_WRITE_REQUEST_BYTES-4u)/4u)
#define FROST_ROUTE_WRITE_REPLY_BYTES FROST_ROUTE_STATUS_REPLY_BYTES
/* Explicit diagnostic setting result, preserving the eleven legacy IDs.
 * Request [cmd,len,version,token,expected_revision,id,value]. Reply
 * [cmd,len,version,token,status,revision,id,sent_value,actual_value]. */
#define FROST_SETTING_COMMAND 0x7f11u
#define FROST_SETTING_REQUEST_BYTES 24u
#define FROST_SETTING_REPLY_BYTES 32u
enum { FROST_SYNC_UNKNOWN, FROST_SYNC_READY, FROST_SYNC_BUSY, FROST_SYNC_LAYOUT, FROST_SYNC_ERROR };
#endif
