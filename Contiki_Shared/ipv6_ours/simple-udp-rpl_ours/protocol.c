#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if PROTOCOL_BINARY

/*---------------------------------------------------------------------------*/
/* Big-endian (network byte order) byte-by-byte helpers: alignment-safe on MSP430. */
static void put_u16(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t)(v >> 8);
  p[1] = (uint8_t)(v & 0xFF);
}

static uint16_t get_u16(const uint8_t *p)
{
  return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

static void put_u32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)((v >> 16) & 0xFF);
  p[2] = (uint8_t)((v >> 8) & 0xFF);
  p[3] = (uint8_t)(v & 0xFF);
}

static uint32_t get_u32(const uint8_t *p)
{
  return ((uint32_t)p[0] << 24) |
         ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) |
         (uint32_t)p[3];
}
/*---------------------------------------------------------------------------*/
int protocol_encode(const struct wsn_msg *msg, uint8_t *buf, size_t buf_size)
{
  if(msg == NULL || buf == NULL) {
    return -1;
  }

  switch(msg->type) {
  case MSG_PING:
    /* [0]:type(1) [1..2]:room_id(2) [3..6]:seq(4) -> 7 bytes */
    if(buf_size < 7) {
      return -1;
    }
    buf[0] = MSG_PING;
    put_u16(&buf[1], msg->room_id);
    put_u32(&buf[3], msg->seq);
    return 7;

  case MSG_ALARM:
    /* [0]:type(1) [1..2]:room_id(2) [3..6]:seq(4) [7..8]:temp(2) [9]:flags(1) -> 10 bytes */
    if(buf_size < 10) {
      return -1;
    }
    buf[0] = MSG_ALARM;
    put_u16(&buf[1], msg->room_id);
    put_u32(&buf[3], msg->seq);
    put_u16(&buf[7], (uint16_t)msg->temp);
    buf[9] = (uint8_t)((msg->high_temp ? 0x01 : 0x00) |
                       (msg->presence ? 0x02 : 0x00));
    return 10;

  case MSG_CFG:
    /* [0]:type(1) [1..4]:seq(4) [5..6]:threshold(2) [7]:alarms_enabled(1) -> 8 bytes */
    if(buf_size < 8) {
      return -1;
    }
    buf[0] = MSG_CFG;
    put_u32(&buf[1], msg->seq);
    put_u16(&buf[5], (uint16_t)msg->threshold);
    buf[7] = msg->alarms_enabled ? 1 : 0;
    return 8;

  default:
    return -1;
  }
}
/*---------------------------------------------------------------------------*/
int protocol_decode(const uint8_t *buf, size_t len, struct wsn_msg *msg)
{
  if(buf == NULL || len == 0 || msg == NULL) {
    return -1;
  }

  memset(msg, 0, sizeof(*msg));

  switch(buf[0]) {
  case MSG_PING:
    if(len != 7) {
      return -1;
    }
    msg->type = MSG_PING;
    msg->room_id = get_u16(&buf[1]);
    msg->seq = get_u32(&buf[3]);
    return 0;

  case MSG_ALARM:
    if(len != 10) {
      return -1;
    }
    msg->type = MSG_ALARM;
    msg->room_id = get_u16(&buf[1]);
    msg->seq = get_u32(&buf[3]);
    msg->temp = (int16_t)get_u16(&buf[7]);
    msg->high_temp = (buf[9] & 0x01) ? 1 : 0;
    msg->presence = (buf[9] & 0x02) ? 1 : 0;
    return 0;

  case MSG_CFG:
    if(len != 8) {
      return -1;
    }
    msg->type = MSG_CFG;
    msg->seq = get_u32(&buf[1]);
    msg->threshold = (int16_t)get_u16(&buf[5]);
    msg->alarms_enabled = buf[7] ? 1 : 0;
    return 0;

  default:
    return -1;
  }
}

#else /* Option A: human-readable ASCII text */

/*---------------------------------------------------------------------------*/
int protocol_encode(const struct wsn_msg *msg, uint8_t *buf, size_t buf_size)
{
  int n;

  if(msg == NULL || buf == NULL || buf_size == 0) {
    return -1;
  }

  switch(msg->type) {
  case MSG_PING:
    n = snprintf((char *)buf, buf_size, "PING:%u:%lu",
                 (unsigned int)msg->room_id,
                 (unsigned long)msg->seq);
    break;

  case MSG_ALARM:
    n = snprintf((char *)buf, buf_size, "ALARM:%u:%lu:%d:%u:%u",
                 (unsigned int)msg->room_id,
                 (unsigned long)msg->seq,
                 (int)msg->temp,
                 (unsigned int)(msg->high_temp ? 1 : 0),
                 (unsigned int)(msg->presence ? 1 : 0));
    break;

  case MSG_CFG:
    n = snprintf((char *)buf, buf_size, "CFG:%lu:%d:%u",
                 (unsigned long)msg->seq,
                 (int)msg->threshold,
                 (unsigned int)(msg->alarms_enabled ? 1 : 0));
    break;

  default:
    return -1;
  }

  if(n < 0 || (size_t)n >= buf_size) {
    return -1;
  }

  /* Include null terminator for Option A (ASCII text) */
  return n + 1;
}
/*---------------------------------------------------------------------------*/
/* Parse an unsigned decimal field followed by expected_sep ('\0' for end). */
static int parse_u32_field(const char **p, char expected_sep, uint32_t *out)
{
  char *end;
  unsigned long v;

  if(**p == '\0' || **p == '-') {
    return -1;
  }
  v = strtoul(*p, &end, 10);
  if(end == *p || *end != expected_sep) {
    return -1;
  }
  *out = (uint32_t)v;
  *p = (expected_sep == '\0') ? end : (end + 1);
  return 0;
}
/*---------------------------------------------------------------------------*/
/* Parse a signed decimal field followed by expected_sep ('\0' for end). */
static int parse_i16_field(const char **p, char expected_sep, int16_t *out)
{
  char *end;
  long v;

  if(**p == '\0') {
    return -1;
  }
  v = strtol(*p, &end, 10);
  if(end == *p || *end != expected_sep) {
    return -1;
  }
  *out = (int16_t)v;
  *p = (expected_sep == '\0') ? end : (end + 1);
  return 0;
}
/*---------------------------------------------------------------------------*/
int protocol_decode(const uint8_t *buf, size_t len, struct wsn_msg *msg)
{
  char tmp[PROTOCOL_MAX_BUF];
  const char *p;
  uint32_t room_id;
  uint32_t seq;
  int16_t temp;
  int16_t threshold;
  uint32_t high_temp;
  uint32_t presence;
  uint32_t alarms_enabled;

  if(buf == NULL || len == 0 || len >= sizeof(tmp) || msg == NULL) {
    return -1;
  }

  memcpy(tmp, buf, len);
  tmp[len] = '\0';
  memset(msg, 0, sizeof(*msg));

  if(strncmp(tmp, "PING:", 5) == 0) {
    p = tmp + 5;
    if(parse_u32_field(&p, ':', &room_id) == 0 &&
       parse_u32_field(&p, '\0', &seq) == 0) {
      msg->type = MSG_PING;
      msg->room_id = (uint16_t)room_id;
      msg->seq = seq;
      return 0;
    }
  } else if(strncmp(tmp, "ALARM:", 6) == 0) {
    p = tmp + 6;
    if(parse_u32_field(&p, ':', &room_id) == 0 &&
       parse_u32_field(&p, ':', &seq) == 0 &&
       parse_i16_field(&p, ':', &temp) == 0 &&
       parse_u32_field(&p, ':', &high_temp) == 0 &&
       parse_u32_field(&p, '\0', &presence) == 0) {
      msg->type = MSG_ALARM;
      msg->room_id = (uint16_t)room_id;
      msg->seq = seq;
      msg->temp = temp;
      msg->high_temp = (uint8_t)(high_temp ? 1 : 0);
      msg->presence = (uint8_t)(presence ? 1 : 0);
      return 0;
    }
  } else if(strncmp(tmp, "CFG:", 4) == 0) {
    p = tmp + 4;
    if(parse_u32_field(&p, ':', &seq) == 0 &&
       parse_i16_field(&p, ':', &threshold) == 0 &&
       parse_u32_field(&p, '\0', &alarms_enabled) == 0) {
      msg->type = MSG_CFG;
      msg->seq = seq;
      msg->threshold = threshold;
      msg->alarms_enabled = (uint8_t)(alarms_enabled ? 1 : 0);
      return 0;
    }
  }

  return -1;
}

#endif /* PROTOCOL_BINARY */
/*---------------------------------------------------------------------------*/
