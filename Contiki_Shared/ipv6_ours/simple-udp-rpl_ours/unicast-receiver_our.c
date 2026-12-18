/*
 * Copyright (c) 2011, Swedish Institute of Computer Science.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the Institute nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE INSTITUTE AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE INSTITUTE OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 * This file is part of the Contiki operating system.
 *
 */

#include "contiki.h"
#include "lib/random.h"
#include "sys/ctimer.h"
#include "sys/etimer.h"
#include "net/ip/uip.h"
#include "net/ipv6/uip-ds6.h"
#include "net/ip/uip-debug.h"

#include "simple-udp.h"
#include "servreg-hack.h"
#include "dev/leds.h"
#include "dev/serial-line.h"
#include "protocol.h"

#include "net/rpl/rpl.h"
#include "net/netstack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UDP_PORT 1234
#define SERVICE_ID 190

#define MAX_ROOMS 16
#define ALARM_BUF_SIZE 5
#define DEFAULT_THRESHOLD 25
#define DEFAULT_ALARMS_ENABLED 1

struct room_entry {
  uint8_t used;
  uint16_t room_id;
  uip_ipaddr_t addr;
  uint8_t has_seq;
  uint32_t last_seq;
  uint32_t lost_packets;
  int16_t threshold;
  uint8_t alarms_enabled;
};

struct alarm_entry {
  uint16_t room_id;
  uint32_t seq;
  unsigned long timestamp_sec;
  int16_t temp;
  uint8_t high_temp;
  uint8_t presence;
};

static const uint16_t allowed_room_ids[] = {2, 3, 4, 5};

static struct simple_udp_connection unicast_connection;
static struct room_entry rooms[MAX_ROOMS];
static uint32_t total_lost_packets = 0;
static uint32_t cfg_seq = 0;
static int16_t default_threshold = DEFAULT_THRESHOLD;
static uint8_t default_alarms_enabled = DEFAULT_ALARMS_ENABLED;

static struct alarm_entry alarm_buf[ALARM_BUF_SIZE];
static uint8_t alarm_head = 0;
static uint8_t alarm_count = 0;

/*---------------------------------------------------------------------------*/
PROCESS(sink_net_process, "Sink network process");
PROCESS(sink_led_process, "Sink activity LED process");
PROCESS(sink_console_process, "Sink serial console process");
AUTOSTART_PROCESSES(&sink_net_process, &sink_led_process, &sink_console_process);
/*---------------------------------------------------------------------------*/
static struct room_entry *find_or_add_room(uint16_t room_id, const uip_ipaddr_t *addr,
                                           uint8_t *is_new)
{
  int i;
  int free_idx = -1;

  if(is_new != NULL) {
    *is_new = 0;
  }

  for(i = 0; i < MAX_ROOMS; i++) {
    if(rooms[i].used && rooms[i].room_id == room_id) {
      return &rooms[i];
    }
    if(!rooms[i].used && free_idx < 0) {
      free_idx = i;
    }
  }

  if(free_idx >= 0) {
    memset(&rooms[free_idx], 0, sizeof(rooms[free_idx]));
    rooms[free_idx].used = 1;
    rooms[free_idx].room_id = room_id;
    rooms[free_idx].threshold = default_threshold;
    rooms[free_idx].alarms_enabled = default_alarms_enabled;
    uip_ipaddr_copy(&rooms[free_idx].addr, addr);
    if(is_new != NULL) {
      *is_new = 1;
    }
    return &rooms[free_idx];
  }

  return NULL;
}
/*---------------------------------------------------------------------------*/
static struct room_entry *find_room_by_id(uint16_t room_id)
{
  int i;

  for(i = 0; i < MAX_ROOMS; i++) {
    if(rooms[i].used && rooms[i].room_id == room_id) {
      return &rooms[i];
    }
  }
  return NULL;
}
/*---------------------------------------------------------------------------*/
static void record_alarm(const struct wsn_msg *msg)
{
  struct alarm_entry *entry = &alarm_buf[alarm_head];

  entry->room_id = msg->room_id;
  entry->seq = msg->seq;
  entry->timestamp_sec = clock_seconds();
  entry->temp = msg->temp;
  entry->high_temp = msg->high_temp;
  entry->presence = msg->presence;

  alarm_head = (alarm_head + 1) % ALARM_BUF_SIZE;
  if(alarm_count < ALARM_BUF_SIZE) {
    alarm_count++;
  }
}
/*---------------------------------------------------------------------------*/
static int send_cfg_to_room(struct room_entry *room)
{
  struct wsn_msg msg;
  uint8_t buf[PROTOCOL_MAX_BUF];
  int len;

  if(room == NULL || !room->used) {
    return -1;
  }

  cfg_seq++;
  memset(&msg, 0, sizeof(msg));
  msg.type = MSG_CFG;
  msg.seq = cfg_seq;
  msg.threshold = room->threshold;
  msg.alarms_enabled = room->alarms_enabled;

  len = protocol_encode(&msg, buf, sizeof(buf));
  if(len <= 0) {
    printf("Failed to encode CFG for room %u\n", (unsigned int)room->room_id);
    return -1;
  }

  simple_udp_sendto(&unicast_connection, buf, len, &room->addr);
  printf("Sending CFG (seq %lu) to room %u: thresh=%d C, alarms=%s\n",
         (unsigned long)msg.seq, (unsigned int)room->room_id,
         (int)room->threshold, room->alarms_enabled ? "ON" : "OFF");
  return 0;
}
/*---------------------------------------------------------------------------*/
static void track_packet_loss(struct room_entry *room, uint32_t seq)
{
  if(room == NULL) {
    return;
  }

  if(!room->has_seq) {
    room->has_seq = 1;
    room->last_seq = seq;
    if(seq > 1) {
      uint32_t lost = seq - 1;
      room->lost_packets += lost;
      total_lost_packets += lost;
      leds_on(LEDS_RED);
      printf("Packet loss detected from room %u: missed %lu packet(s) before seq %lu\n",
             (unsigned int)room->room_id, (unsigned long)lost, (unsigned long)seq);
    }
    return;
  }

  {
    /* 32-bit difference for overflow safe. */
    int32_t diff = (int32_t)(seq - room->last_seq);
    uint32_t expected = room->last_seq + 1;

    if(diff <= 0) {
      return;
    }

    if(diff > 1) {
      uint32_t lost = (uint32_t)(diff - 1);
      room->lost_packets += lost;
      total_lost_packets += lost;
      leds_on(LEDS_RED);
      printf("Packet loss detected from room %u: expected seq %lu, got %lu (lost %lu)\n",
             (unsigned int)room->room_id,
             (unsigned long)expected,
             (unsigned long)seq,
             (unsigned long)lost);
    }

    room->last_seq = seq;
  }
}
/*---------------------------------------------------------------------------*/
/* Check whether the room ID belongs to the predefined allowlist. */
static int is_room_allowed(uint16_t room_id)
{
  unsigned int i;

  for(i = 0; i < sizeof(allowed_room_ids) / sizeof(allowed_room_ids[0]); i++) {
    if(allowed_room_ids[i] == room_id) {
      return 1;
    }
  }
  return 0;
}

/*---------------------------------------------------------------------------*/
static void receiver(struct simple_udp_connection *c,
         const uip_ipaddr_t *sender_addr,
         uint16_t sender_port,
         const uip_ipaddr_t *receiver_addr,
         uint16_t receiver_port,
         const uint8_t *data,
         uint16_t datalen)
{
  struct wsn_msg msg;
  struct room_entry *room;
  uint8_t is_new = 0;

  if(protocol_decode(data, datalen, &msg) < 0) {
    printf("Invalid packet from ");
    uip_debug_ipaddr_print(sender_addr);
    printf(" (len %d)\n", datalen);
    return;
  }

  if(msg.type == MSG_PING || msg.type == MSG_ALARM) {
    if(!is_room_allowed(msg.room_id)) {
      printf("%s rejected: unauthorized room %u [",
             msg.type == MSG_ALARM ? "ALARM" : "PING",
             (unsigned int)msg.room_id);
      uip_debug_ipaddr_print(sender_addr);
      printf("]\n");
      return;
    }

    room = find_room_by_id(msg.room_id);
    if(room != NULL && !uip_ipaddr_cmp(&room->addr, sender_addr)) {
      printf("SECURITY WARNING: %s claiming room %u rejected from unexpected address [",
             msg.type == MSG_ALARM ? "ALARM" : "PING",
             (unsigned int)msg.room_id);
      uip_debug_ipaddr_print(sender_addr);
      printf("], expected [");
      uip_debug_ipaddr_print(&room->addr);
      printf("]\n");
      return;
    }
  }

  if(msg.type == MSG_PING) {
    room = find_or_add_room(msg.room_id, sender_addr, &is_new);
    track_packet_loss(room, msg.seq);
    printf("DEBUG: PING from room %u (seq %lu) [",
           (unsigned int)msg.room_id, (unsigned long)msg.seq);
    uip_debug_ipaddr_print(sender_addr);
    printf("]\n");
    if(is_new) {
      send_cfg_to_room(room);
    }
  } else if(msg.type == MSG_ALARM) {
    room = find_or_add_room(msg.room_id, sender_addr, &is_new);
    track_packet_loss(room, msg.seq);
    record_alarm(&msg);
    leds_on(LEDS_YELLOW);
    printf("ALARM from room %u (seq %lu): temp=%d C, high_temp=%u, presence=%u\n",
           (unsigned int)msg.room_id, (unsigned long)msg.seq,
           (int)msg.temp, (unsigned int)msg.high_temp,
           (unsigned int)msg.presence);
    if(is_new) {
      send_cfg_to_room(room);
    }
  }
}
/*---------------------------------------------------------------------------*/
static uip_ipaddr_t * set_global_address(void)
{
  static uip_ipaddr_t ipaddr;
  int i;
  uint8_t state;

  uip_ip6addr(&ipaddr, 0xaaaa, 0, 0, 0, 0, 0, 0, 0);
  uip_ds6_set_addr_iid(&ipaddr, &uip_lladdr);
  uip_ds6_addr_add(&ipaddr, 0, ADDR_AUTOCONF);

  printf("IPv6 addresses: ");
  for(i = 0; i < UIP_DS6_ADDR_NB; i++) {
    state = uip_ds6_if.addr_list[i].state;
    if(uip_ds6_if.addr_list[i].isused &&
       (state == ADDR_TENTATIVE || state == ADDR_PREFERRED)) {
      uip_debug_ipaddr_print(&uip_ds6_if.addr_list[i].ipaddr);
      printf("\n");
    }
  }

  return &ipaddr;
}
/*---------------------------------------------------------------------------*/
static void create_rpl_dag(uip_ipaddr_t *ipaddr)
{
  struct uip_ds6_addr *root_if;

  root_if = uip_ds6_addr_lookup(ipaddr);
  if(root_if != NULL) {
    rpl_dag_t *dag;
    uip_ipaddr_t prefix;
    
    rpl_set_root(RPL_DEFAULT_INSTANCE, ipaddr);
    dag = rpl_get_any_dag();
    uip_ip6addr(&prefix, 0xaaaa, 0, 0, 0, 0, 0, 0, 0);
    rpl_set_prefix(dag, &prefix, 64);
    PRINTF("created a new RPL dag\n");
  } else {
    PRINTF("failed to create a new RPL DAG\n");
  }
}
/*---------------------------------------------------------------------------*/
static int parse_room_target(const char *arg, uint8_t *all_rooms, uint16_t *room_id)
{
  char *end;
  unsigned long id;

  if(arg == NULL || all_rooms == NULL || room_id == NULL) {
    return -1;
  }

  if(strcmp(arg, "*") == 0) {
    *all_rooms = 1;
    *room_id = 0;
    return 0;
  }

  if(*arg == '\0' || *arg == '-') {
    return -1;
  }

  id = strtoul(arg, &end, 10);
  if(end != arg && *end == '\0') {
    *all_rooms = 0;
    *room_id = (uint16_t)id;
    return 0;
  }

  return -1;
}
/*---------------------------------------------------------------------------*/
static void cmd_help(void)
{
  printf("Available commands:\n");
  printf("  help                      - Show this help message\n");
  printf("  alarms                    - Show last 5 alarm notifications (clears Yellow LED)\n");
  printf("  rooms                     - List registered rooms and packet-loss stats\n");
  printf("  thresh <room|*> <val>     - Set temperature threshold (C) for room or all (*)\n");
  printf("  alarm <room|*> <on|off>   - Enable/disable alarm notifications for room or all (*)\n");
  printf("  status <room|*>           - Show config & stats for room or all (*)\n");
  printf("  clear                     - Reset packet-loss counters (clears Red LED)\n");
}
/*---------------------------------------------------------------------------*/
static void cmd_alarms(void)
{
  uint8_t i;
  uint8_t start;

  leds_off(LEDS_YELLOW);

  if(alarm_count == 0) {
    printf("No alarm notifications recorded.\n");
    return;
  }

  start = (alarm_head + ALARM_BUF_SIZE - alarm_count) % ALARM_BUF_SIZE;
  printf("Last %u alarm notification(s) (oldest -> newest):\n",
         (unsigned int)alarm_count);
  for(i = 0; i < alarm_count; i++) {
    struct alarm_entry *e = &alarm_buf[(start + i) % ALARM_BUF_SIZE];
    printf("  #%u [t=%lus] Room %u (seq %lu): temp=%d C, high_temp=%u, presence=%u\n",
           (unsigned int)(i + 1), e->timestamp_sec,
           (unsigned int)e->room_id, (unsigned long)e->seq,
           (int)e->temp, (unsigned int)e->high_temp,
           (unsigned int)e->presence);
  }
}
/*---------------------------------------------------------------------------*/
static void cmd_rooms(void)
{
  int i;
  int count = 0;

  printf("Registered rooms:\n");
  for(i = 0; i < MAX_ROOMS; i++) {
    if(rooms[i].used) {
      count++;
      printf("  Room %u [", (unsigned int)rooms[i].room_id);
      uip_debug_ipaddr_print(&rooms[i].addr);
      printf("] last_seq=%lu lost=%lu\n",
             (unsigned long)rooms[i].last_seq,
             (unsigned long)rooms[i].lost_packets);
    }
  }

  if(count == 0) {
    printf("  (none yet)\n");
  }
  printf("Total lost packets: %lu\n", (unsigned long)total_lost_packets);
}
/*---------------------------------------------------------------------------*/
static void cmd_thresh(const char *target_arg, const char *val_arg)
{
  uint8_t all_rooms;
  uint16_t room_id;
  char *end;
  long parsed;
  int val;
  int i;
  int updated = 0;

  if(parse_room_target(target_arg, &all_rooms, &room_id) < 0 ||
     val_arg == NULL || *val_arg == '\0') {
    printf("Usage: thresh <room|*> <val> (-100..100)\n");
    return;
  }

  parsed = strtol(val_arg, &end, 10);
  if(end == val_arg || *end != '\0' || parsed < -100 || parsed > 100) {
    printf("Usage: thresh <room|*> <val> (-100..100)\n");
    return;
  }
  val = (int)parsed;

  if(all_rooms) {
    default_threshold = (int16_t)val;
    for(i = 0; i < MAX_ROOMS; i++) {
      if(rooms[i].used) {
        rooms[i].threshold = (int16_t)val;
        send_cfg_to_room(&rooms[i]);
        updated++;
      }
    }
    if(updated == 0) {
      printf("Default threshold set to %d C (no rooms registered yet).\n", val);
    } else {
      printf("Updated threshold to %d C for %d room(s).\n", val, updated);
    }
  } else {
    struct room_entry *room = find_room_by_id(room_id);
    if(room == NULL) {
      printf("Room %u not registered.\n", (unsigned int)room_id);
      return;
    }
    room->threshold = (int16_t)val;
    send_cfg_to_room(room);
    printf("Updated room %u threshold to %d C.\n", (unsigned int)room_id, val);
  }
}
/*---------------------------------------------------------------------------*/
static void cmd_alarm(const char *target_arg, const char *state_arg)
{
  uint8_t all_rooms;
  uint16_t room_id;
  uint8_t enabled;
  int i;
  int updated = 0;

  if(parse_room_target(target_arg, &all_rooms, &room_id) < 0) {
    printf("Usage: alarm <room|*> <on|off>\n");
    return;
  }

  if(strcmp(state_arg, "on") == 0 || strcmp(state_arg, "1") == 0) {
    enabled = 1;
  } else if(strcmp(state_arg, "off") == 0 || strcmp(state_arg, "0") == 0) {
    enabled = 0;
  } else {
    printf("Usage: alarm <room|*> <on|off>\n");
    return;
  }

  if(all_rooms) {
    default_alarms_enabled = enabled;
    for(i = 0; i < MAX_ROOMS; i++) {
      if(rooms[i].used) {
        rooms[i].alarms_enabled = enabled;
        send_cfg_to_room(&rooms[i]);
        updated++;
      }
    }
    if(updated == 0) {
      printf("Default alarms set %s (no rooms registered yet).\n",
             enabled ? "ON" : "OFF");
    } else {
      printf("Set alarms %s for %d room(s).\n",
             enabled ? "ON" : "OFF", updated);
    }
  } else {
    struct room_entry *room = find_room_by_id(room_id);
    if(room == NULL) {
      printf("Room %u not registered.\n", (unsigned int)room_id);
      return;
    }
    room->alarms_enabled = enabled;
    send_cfg_to_room(room);
    printf("Set room %u alarms %s.\n",
           (unsigned int)room_id, enabled ? "ON" : "OFF");
  }
}
/*---------------------------------------------------------------------------*/
static void cmd_status(const char *target_arg)
{
  uint8_t all_rooms;
  uint16_t room_id;
  int i;
  int count = 0;

  if(parse_room_target(target_arg, &all_rooms, &room_id) < 0) {
    printf("Usage: status <room|*>\n");
    return;
  }

  if(all_rooms) {
    printf("Sink status: stored_alarms=%u/%u, total_lost=%lu\n",
           (unsigned int)alarm_count, (unsigned int)ALARM_BUF_SIZE,
           (unsigned long)total_lost_packets);
    for(i = 0; i < MAX_ROOMS; i++) {
      if(rooms[i].used) {
        count++;
        printf("  Room %u: thresh=%d C, alarms=%s, last_seq=%lu, lost=%lu\n",
               (unsigned int)rooms[i].room_id, (int)rooms[i].threshold,
               rooms[i].alarms_enabled ? "ON" : "OFF",
               (unsigned long)rooms[i].last_seq,
               (unsigned long)rooms[i].lost_packets);
      }
    }
    if(count == 0) {
      printf("  (no rooms registered yet)\n");
    }
  } else {
    struct room_entry *room = find_room_by_id(room_id);
    if(room == NULL) {
      printf("Room %u not registered.\n", (unsigned int)room_id);
      return;
    }
    printf("Room %u: thresh=%d C, alarms=%s, last_seq=%lu, lost=%lu\n",
           (unsigned int)room->room_id, (int)room->threshold,
           room->alarms_enabled ? "ON" : "OFF",
           (unsigned long)room->last_seq,
           (unsigned long)room->lost_packets);
  }
}
/*---------------------------------------------------------------------------*/
static void cmd_clear(void)
{
  int i;
  total_lost_packets = 0;
  for(i = 0; i < MAX_ROOMS; i++) {
    rooms[i].lost_packets = 0;
  }
  leds_off(LEDS_RED);
  printf("Cleared packet loss counters and Red LED\n");
}
/*---------------------------------------------------------------------------*/
static int next_token(const char **cursor, char *out, size_t out_size)
{
  size_t i = 0;

  while(**cursor == ' ' || **cursor == '\t' || **cursor == '\r' || **cursor == '\n') {
    (*cursor)++;
  }
  if(**cursor == '\0') {
    return 0;
  }
  while(**cursor != '\0' && **cursor != ' ' && **cursor != '\t' &&
        **cursor != '\r' && **cursor != '\n') {
    if(i + 1 < out_size) {
      out[i++] = **cursor;
    }
    (*cursor)++;
  }
  out[i] = '\0';
  return 1;
}
/*---------------------------------------------------------------------------*/
static void handle_serial_command(const char *line)
{
  char verb[16];
  char arg1[16];
  char arg2[16];
  const char *cursor = line;
  int argc = 0;

  if(next_token(&cursor, verb, sizeof(verb))) {
    argc++;
    if(next_token(&cursor, arg1, sizeof(arg1))) {
      argc++;
      if(next_token(&cursor, arg2, sizeof(arg2))) {
        argc++;
      }
    }
  }
  if(argc <= 0) {
    return;
  }

  if(strcmp(verb, "help") == 0) {
    cmd_help();
  } else if(strcmp(verb, "alarms") == 0) {
    cmd_alarms();
  } else if(strcmp(verb, "rooms") == 0) {
    cmd_rooms();
  } else if(strcmp(verb, "thresh") == 0) {
    if(argc != 3) {
      printf("Usage: thresh <room|*> <val>\n");
    } else {
      cmd_thresh(arg1, arg2);
    }
  } else if(strcmp(verb, "alarm") == 0) {
    if(argc != 3) {
      printf("Usage: alarm <room|*> <on|off>\n");
    } else {
      cmd_alarm(arg1, arg2);
    }
  } else if(strcmp(verb, "status") == 0) {
    if(argc != 2) {
      printf("Usage: status <room|*>\n");
    } else {
      cmd_status(arg1);
    }
  } else if(strcmp(verb, "clear") == 0) {
    cmd_clear();
  } else {
    printf("Unknown command '%s'. Type 'help' for commands.\n", verb);
  }
}
/*---------------------------------------------------------------------------*/
PROCESS_THREAD(sink_net_process, ev, data)
{
  uip_ipaddr_t *ipaddr;

  PROCESS_BEGIN();

  /* Keep sink radio always ON (mains-powered gateway; saves TX energy on sleeping rooms). */
  NETSTACK_RDC.off(1);

  servreg_hack_init();

  ipaddr = set_global_address();

  create_rpl_dag(ipaddr);

  servreg_hack_register(SERVICE_ID, ipaddr);

  simple_udp_register(&unicast_connection, UDP_PORT,
                      NULL, UDP_PORT, receiver);

  while(1) {
    PROCESS_WAIT_EVENT();
  }

  PROCESS_END();
}
/*---------------------------------------------------------------------------*/
PROCESS_THREAD(sink_led_process, ev, data)
{
  static struct etimer led_timer;

  PROCESS_BEGIN();

  etimer_set(&led_timer, CLOCK_SECOND);

  while(1) {
    PROCESS_WAIT_EVENT_UNTIL(etimer_expired(&led_timer));
    leds_toggle(LEDS_GREEN);
    etimer_reset(&led_timer);
  }

  PROCESS_END();
}
/*---------------------------------------------------------------------------*/
PROCESS_THREAD(sink_console_process, ev, data)
{
  PROCESS_BEGIN();

  printf("Sink console ready. Type 'help' for commands.\n");

  while(1) {
    PROCESS_WAIT_EVENT_UNTIL(ev == serial_line_event_message && data != NULL);
    handle_serial_command((const char *)data);
  }

  PROCESS_END();
}
/*---------------------------------------------------------------------------*/
