#pragma once

#include <stdint.h>
#include <stddef.h>

#define W32DL1414_CAT3(a, b, c) a##b##c
#define W32DL1414_CAT4(a, b, c, d) a##b##c##d

#define W32DL1414_MAKEPTR(base, off, type) ((type *)((uint8_t *)(base) + (uintptr_t)(off)))
#define W32DL1414_MAKEPTR_U8(base, off) W32DL1414_MAKEPTR((base), (off), uint8_t)
#define W32DL1414_MAKEPTR_U16(base, off) W32DL1414_MAKEPTR((base), (off), uint16_t)

#define W32DL1414_SEG_START(SEG) W32DL1414_CAT3(W32DL1414_SEG_, SEG, _START_ADDR)
#define W32DL1414_SEG_END(SEG)   W32DL1414_CAT3(W32DL1414_SEG_, SEG, _END_ADDR)
#define W32DL1414_SEG_SIZE(SEG)  W32DL1414_CAT3(W32DL1414_SEG_, SEG, _SIZE)

#define W32DL1414_REG_OFF(SEG, REG)  W32DL1414_CAT4(W32DL1414_, SEG, _REG_, REG##_OFF)
#define W32DL1414_REG_ADDR(SEG, REG) W32DL1414_CAT4(W32DL1414_, SEG, _REG_, REG##_ADDR)
#define W32DL1414_REG_LEN(SEG, REG)  W32DL1414_CAT4(W32DL1414_, SEG, _REG_, REG##_LEN)

#define W32DL1414_SEG_PTR(base, SEG, type) W32DL1414_MAKEPTR((base), W32DL1414_SEG_START(SEG), type)
#define W32DL1414_REG_PTR(base, SEG, REG, type) W32DL1414_MAKEPTR((base), W32DL1414_REG_ADDR(SEG, REG), type)

#define W32DL1414_SEG_VIEW_PTR(base, SEG, type) W32DL1414_SEG_PTR((base), SEG, type)
#define W32DL1414_REG_VIEW_PTR(base, SEG, REG, type) W32DL1414_REG_PTR((base), SEG, REG, type)

#define W32DL1414_SEG_BASE(SEG) W32DL1414_SEG_START(SEG)
#define W32DL1414_SEG_LIMIT(SEG) W32DL1414_SEG_END(SEG)
#define W32DL1414_REG_OFFSET(SEG, REG) W32DL1414_REG_OFF(SEG, REG)
#define W32DL1414_REG_SIZE(SEG, REG) W32DL1414_REG_LEN(SEG, REG)

#define W32DL1414_SEG_VIEW(base, SEG, type) (*W32DL1414_SEG_VIEW_PTR((base), SEG, type))
#define W32DL1414_SEG_VIEW_PTR_OF(base, SEG, type) (W32DL1414_SEG_VIEW_PTR((base), SEG, type))

#define W32DL1414_REG_FIELD_PTR(base, SEG, REG, type) W32DL1414_REG_PTR((base), SEG, REG, type)
#define W32DL1414_REG_FIELD_U8(base, SEG, REG) W32DL1414_REG_PTR((base), SEG, REG, uint8_t)
#define W32DL1414_REG_FIELD_U16(base, SEG, REG) W32DL1414_REG_PTR((base), SEG, REG, uint16_t)

#define SEG_PTR(base, SEG, type) W32DL1414_SEG_PTR((base), SEG, type)
#define SEG_VIEW_PTR(base, SEG, type) W32DL1414_SEG_VIEW_PTR((base), SEG, type)
#define SEG_VIEW(base, SEG, type) W32DL1414_SEG_VIEW((base), SEG, type)
#define SEG_START(SEG) W32DL1414_SEG_START(SEG)
#define SEG_END(SEG) W32DL1414_SEG_END(SEG)
#define SEG_SIZE(SEG) W32DL1414_SEG_SIZE(SEG)

#define REG_OFF(SEG, REG) W32DL1414_REG_OFF(SEG, REG)
#define REG_ADDR(SEG, REG) W32DL1414_REG_ADDR(SEG, REG)
#define REG_LEN(SEG, REG) W32DL1414_REG_LEN(SEG, REG)
#define REG_PTR(base, SEG, REG, type) W32DL1414_REG_PTR((base), SEG, REG, type)
#define REG_U8(base, SEG, REG) W32DL1414_REG_FIELD_U8((base), SEG, REG)
#define REG_U16(base, SEG, REG) W32DL1414_REG_FIELD_U16((base), SEG, REG)

typedef enum {
  W32DL1414_MAP_ELEM_SEG,
  W32DL1414_MAP_ELEM_REG
} w32dl1414_map_elem_kind_t;

typedef struct {
  w32dl1414_map_elem_kind_t kind;
  const char *name;
  uint16_t start;
  uint16_t end;
  uint16_t size;
} w32dl1414_map_elem_t;

