#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    const uint8_t* buf;
    uint16_t len;
    uint16_t pos;
} buffer_reader_t;

typedef struct {
    uint8_t* buf;
    uint16_t len;
    uint16_t pos;
} buffer_writer_t;

static inline void buffer_reader_init(buffer_reader_t* r, const uint8_t* buf, uint16_t len)
{
    r->buf = buf;
    r->len = len;
    r->pos = 0u;
}

static inline void buffer_reader_skip(buffer_reader_t* r, uint16_t count)
{
    uint16_t next = (uint16_t)(r->pos + count);
    r->pos = (next <= r->len) ? next : r->len;
}

static inline bool buffer_reader_can_read(const buffer_reader_t* r, uint16_t count)
{
    return r && (r->pos <= r->len) && (count <= (uint16_t)(r->len - r->pos));
}

static inline uint16_t buffer_reader_get_remaining_len(const buffer_reader_t* r)
{
    return (r && r->pos <= r->len) ? (uint16_t)(r->len - r->pos) : 0u;
}

static inline uint8_t buffer_reader_get_u8(buffer_reader_t* r)
{
    if (!buffer_reader_can_read(r, 1u)) return 0u;
    return r->buf[r->pos++];
}

static inline uint16_t buffer_reader_get_u16le(buffer_reader_t* r)
{
    uint16_t lo = buffer_reader_get_u8(r);
    uint16_t hi = buffer_reader_get_u8(r);
    return (uint16_t)(lo | (uint16_t)(hi << 8));
}

static inline void buffer_reader_get_bytes(buffer_reader_t* r, uint8_t* dst, uint16_t count)
{
    if (!dst || !buffer_reader_can_read(r, count)) return;
    for (uint16_t i = 0u; i < count; ++i) dst[i] = r->buf[r->pos++];
}

static inline void buffer_writer_init(buffer_writer_t* w, uint8_t* buf, uint16_t len)
{
    w->buf = buf;
    w->len = len;
    w->pos = 0u;
}

static inline void buffer_writer_skip(buffer_writer_t* w, uint16_t count)
{
    uint16_t next = (uint16_t)(w->pos + count);
    w->pos = (next <= w->len) ? next : w->len;
}

static inline bool buffer_writer_can_write(const buffer_writer_t* w, uint16_t count)
{
    return w && (w->pos <= w->len) && (count <= (uint16_t)(w->len - w->pos));
}

static inline bool buffer_writer_put_u8(buffer_writer_t* w, uint8_t value)
{
    if (!buffer_writer_can_write(w, 1u)) return false;
    w->buf[w->pos++] = value;
    return true;
}

static inline bool buffer_writer_put_u16le(buffer_writer_t* w, uint16_t value)
{
    return buffer_writer_put_u8(w, (uint8_t)(value & 0xFFu)) && buffer_writer_put_u8(w, (uint8_t)(value >> 8));
}

static inline void buffer_writer_put_bytes(buffer_writer_t* w, const uint8_t* src, uint16_t count)
{
    if (!src || !buffer_writer_can_write(w, count)) return;
    for (uint16_t i = 0u; i < count; ++i) w->buf[w->pos++] = src[i];
}