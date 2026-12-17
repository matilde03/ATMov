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

#include "sys/node-id.h"

#include "simple-udp.h"
#include "servreg-hack.h"
#include "protocol.h"
#include "sensors_emulated.h"
#include "dev/leds.h"
#include "dev/serial-line.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

/* UDP and protocol settings for communication with the room sink. */
#define UDP_PORT 1234
#define SERVICE_ID 190

/* Send periodic PING messages once every configured interval. */
#define SEND_INTERVAL		(60 * CLOCK_SECOND)
#define SEND_TIME		(random_rand() % (SEND_INTERVAL))
#define INITIAL_PING_DELAY	((5 + (random_rand() % 10)) * CLOCK_SECOND)

/* Runtime communication state and the latest received configuration. */
static struct simple_udp_connection unicast_connection;
static int16_t temp_threshold = 25;
static uint8_t alarms_enabled = 1;
static uint32_t last_cfg_seq = 0;

/* Sequence number shared by PING and ALARM messages sent by this room. */
static uint32_t tx_seq = 0;

static process_event_t alarm_event;

/* Circular buffer for alarms that cannot be sent immediately. */
#define ALARM_QUEUE_SIZE 8
static struct wsn_msg pending_alarms[ALARM_QUEUE_SIZE];
static uint8_t alarm_head, alarm_count;

/* Previous reportable states are used to detect state transitions. */
static uint8_t previous_high, previous_presence;

/* Declare the three cooperating Contiki processes for this application. */
PROCESS(room_net_process, "Room network process");
PROCESS(room_led_process, "Room activity LED process");
PROCESS(room_sensor_process, "Room sensor and actuator process");

AUTOSTART_PROCESSES(&room_net_process, &room_led_process, &room_sensor_process);

/* Receive UDP packets and apply newer configuration messages. */
static void receiver(struct simple_udp_connection *c,
         const uip_ipaddr_t *sender_addr,
         uint16_t sender_port,
         const uip_ipaddr_t *receiver_addr,
         uint16_t receiver_port,
         const uint8_t *data,
         uint16_t datalen)
{
  struct wsn_msg msg;

  /* Ignore malformed packets; protocol_decode validates the message format. */
  if(protocol_decode(data, datalen, &msg) < 0) {
    printf("Invalid packet received on port %d (len %d)\n",
           receiver_port, datalen);
    return;
  }

  if(msg.type == MSG_CFG) {

    /* Verify that the configuration message comes from the sink. */
    const uip_ipaddr_t *sink_addr = servreg_hack_lookup(SERVICE_ID);
    if(sink_addr == NULL ||
      !uip_ipaddr_cmp(sender_addr, sink_addr)) {
      printf("CFG rejected: unknown or unauthorized sender\n");
      return;
    }

    /* Configuration numbers must increase; zero resets sequencing semantics. */
    if(msg.seq <= last_cfg_seq && last_cfg_seq != 0) {
      return;
    }

    last_cfg_seq = msg.seq;
    temp_threshold = msg.threshold;
    alarms_enabled = msg.alarms_enabled;
    printf("CFG received (seq %lu): threshold=%d, alarms_enabled=%u\n",
           (unsigned long)msg.seq, (int)temp_threshold,
           (unsigned int)alarms_enabled);
    process_poll(&room_sensor_process);
  }
}

/* Configure and print the global IPv6 address. */
static void set_global_address(void)
{
  uip_ipaddr_t ipaddr;
  int i;
  uint8_t state;

  /* Assign the fixed IPv6 prefix and derive the interface identifier. */
  uip_ip6addr(&ipaddr, 0xaaaa, 0, 0, 0, 0, 0, 0, 0);
  uip_ds6_set_addr_iid(&ipaddr, &uip_lladdr);
  uip_ds6_addr_add(&ipaddr, 0, ADDR_AUTOCONF);

  /* Print only addresses that are either tentative or preferred. */
  printf("IPv6 addresses: ");
  for(i = 0; i < UIP_DS6_ADDR_NB; i++) {
    state = uip_ds6_if.addr_list[i].state;
    if(uip_ds6_if.addr_list[i].isused &&
       (state == ADDR_TENTATIVE || state == ADDR_PREFERRED)) {
      uip_debug_ipaddr_print(&uip_ds6_if.addr_list[i].ipaddr);
      printf("\n");
    }
  }
}

/* Encode and send a PING or ALARM message with a shared sequence number. */
static int send_message(struct wsn_msg *msg, const uip_ipaddr_t *addr)
{
  uint8_t buf[PROTOCOL_MAX_BUF];
  int len;

  /* Fill sender metadata before encoding the protocol message. */
  msg->room_id = node_id;
  msg->seq = tx_seq + 1;

  len = protocol_encode(msg, buf, sizeof(buf));
  if(len <= 0) {
    printf("Could not encode message\n");
    return 0;
  }

  tx_seq = msg->seq;
  if(msg->type == MSG_PING) {
    printf("DEBUG: ");
  }
  printf("Sending %s (seq %lu) to ",
         msg->type == MSG_ALARM ? "ALARM" : "PING",
         (unsigned long)msg->seq);
  uip_debug_ipaddr_print(addr);
  printf("\n");

  simple_udp_sendto(&unicast_connection, buf, len, addr);
  return 1;
}

/* Notify the network process that alarms are pending. */
static void notify_network(void)
{

  /* Post the alarm event first; polling is a fallback if the queue is busy. */
  if(process_post(&room_net_process, alarm_event, NULL) != PROCESS_ERR_OK) {

    process_poll(&room_net_process);
  }
}

/* Store a new alarm in the circular queue. */
static void queue_alarm(int16_t temperature, uint8_t high, uint8_t presence)
{
  uint8_t index;
  struct wsn_msg *msg;

  if(alarm_count == ALARM_QUEUE_SIZE) {
    printf("Alarm queue full: dropping new alarm\n");
    return;
  }

  /* Locate the next free circular-buffer slot. */
  index = (alarm_head + alarm_count) % ALARM_QUEUE_SIZE;

  msg = &pending_alarms[index];
  memset(msg, 0, sizeof(*msg));
  msg->type = MSG_ALARM;
  msg->temp = temperature;
  msg->high_temp = high;
  msg->presence = presence;
  alarm_count++;
}

/* Send the oldest pending alarm when the sink is known. */
static void send_pending_alarms(void)
{
  uip_ipaddr_t *addr;

  if(!alarms_enabled) {
    alarm_head = alarm_count = 0;
    return;
  }

  if(!alarm_count) {
    return;
  }

  /* Defer delivery until the RPL sink has registered with service ID 190. */
  addr = servreg_hack_lookup(SERVICE_ID);
  if(addr == NULL) {
    return;
  }

  if(send_message(&pending_alarms[alarm_head], addr)) {

    /* Advance the queue only after the oldest alarm is sent successfully. */
    alarm_head = (alarm_head + 1) % ALARM_QUEUE_SIZE;
    alarm_count--;
  }
}

/* Handle UDP communication, periodic PINGs and pending alarms. */
PROCESS_THREAD(room_net_process, ev, data)
{

  static struct etimer periodic_timer;
  static struct etimer send_timer;
  static uint8_t ping_pending;
  static uint8_t registered;

  uip_ipaddr_t *addr;

  PROCESS_BEGIN();

  alarm_event = process_alloc_event();

  servreg_hack_init();

  set_global_address();

  simple_udp_register(&unicast_connection, UDP_PORT,
                      NULL, UDP_PORT, receiver);

  ping_pending = 1;
  registered = 0;
  etimer_set(&send_timer, INITIAL_PING_DELAY);

  while(1) {

    PROCESS_WAIT_EVENT();

    if(ev == PROCESS_EVENT_TIMER && data == &periodic_timer) {
      etimer_reset(&periodic_timer);
      /* Add jitter to the PING timer to spread transmissions across rooms. */
      etimer_set(&send_timer, SEND_TIME);
      ping_pending = 1;
    }

    if(ev == PROCESS_EVENT_TIMER && data == &send_timer && ping_pending) {
      struct wsn_msg msg;
      ping_pending = 0;
      addr = servreg_hack_lookup(SERVICE_ID);
      if(addr != NULL) {
        /* PINGs are stateless; only the sequence number and room ID are needed. */
        memset(&msg, 0, sizeof(msg));
        msg.type = MSG_PING;
        send_message(&msg, addr);
        if(!registered) {
          registered = 1;
          etimer_set(&periodic_timer, SEND_INTERVAL);
        }
      } else {
        printf("DEBUG: Service %d not found\n", SERVICE_ID);
        if(!registered) {
          ping_pending = 1;
          etimer_set(&send_timer, INITIAL_PING_DELAY);
        }
      }
    }

    if(ev == alarm_event || ev == PROCESS_EVENT_POLL) {
      send_pending_alarms();
    }
  }
  PROCESS_END();
}

/* Toggle the green activity LED every second. */
PROCESS_THREAD(room_led_process, ev, data)
{

  static struct etimer led_timer;

  PROCESS_BEGIN();

  etimer_set(&led_timer, CLOCK_SECOND);
  while(1) {

    PROCESS_WAIT_EVENT_UNTIL(ev == PROCESS_EVENT_TIMER && data == &led_timer);

    leds_toggle(LEDS_GREEN);
    etimer_reset(&led_timer);
  }

  PROCESS_END();
}

/* Return the name of the current temperature mode. */
static const char *mode_name(void)
{
  switch(sensors_get_mode()) {
  case TEMP_MANUAL: return "manual";
  case TEMP_SINE: return "sine";
  default: return "constant";
  }
}

/* Display the current sensor readings and configuration. */
static void print_status(uint8_t is_debug)
{
  int16_t temp = sensors_get_temperature(clock_seconds());

  if(is_debug) {
    printf("DEBUG: ");
  }
  printf("Room %u: temp=%d C, mode=%s, threshold=%d C, presence=%u, alarms=%s\n",
         (unsigned int)node_id, (int)temp, mode_name(),
         (int)temp_threshold, (unsigned int)sensors_get_presence(),
         alarms_enabled ? "ON" : "OFF");
}

/* Display the available serial commands. */
static void print_help(void)
{
  printf("Room commands:\n");
  printf("  <value> or temp <value>    Manual temperature (-100..100 C)\n");
  printf("  constant <value>          Constant temperature (-100..100 C)\n");
  printf("  sin <mean> <amp> <period>  Mean (-100..100 C), amp (0..100 C), period (4..3600 s)\n");
  printf("  presence <0|1>            Simulate people presence\n");
  printf("  status                    Show sensor/config state\n");
  printf("  help                      Show commands\n");
}

/* Convert a string to an integer and validate its range. */
static int parse_int(const char *str, long min, long max, long *value)
{
  char *end;
  long result;

  errno = 0;
  result = strtol(str, &end, 10);

  if(end == str || *end != '\0' || errno == ERANGE || result < min || result > max) {
    return 0;
  }
  *value = result;
  return 1;
}

/* Extract the next whitespace-delimited token from *cursor into out. */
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

/* Interpret serial commands and update the emulated sensors. */
static void handle_room_command(const char *line)
{
  char verb[24], arg1[24], arg2[24], arg3[24], extra[2];
  const char *cursor = line;
  long a, b, c;
  int n = 0;

  /* Read up to four arguments and one extra field to detect trailing input. */
  if(next_token(&cursor, verb, sizeof(verb))) {
    n++;
    if(next_token(&cursor, arg1, sizeof(arg1))) {
      n++;
      if(next_token(&cursor, arg2, sizeof(arg2))) {
        n++;
        if(next_token(&cursor, arg3, sizeof(arg3))) {
          n++;
          if(next_token(&cursor, extra, sizeof(extra))) {
            n++;
          }
        }
      }
    }
  }

  if(n <= 0) {
    return;
  }

  if(n == 1 && parse_int(verb, -100, 100, &a)) {
    sensors_set_manual((int16_t)a);

  } else if(n == 2 && strcmp(verb, "temp") == 0 && parse_int(arg1, -100, 100, &a)) {
    sensors_set_manual((int16_t)a);

  } else if(n == 2 && strcmp(verb, "constant") == 0 && parse_int(arg1, -100, 100, &a)) {
    sensors_set_constant((int16_t)a);

  } else if(n == 4 && strcmp(verb, "sin") == 0 &&
            parse_int(arg1, -100, 100, &a) && parse_int(arg2, 0, 100, &b) &&
            parse_int(arg3, 4, 3600, &c)) {
    sensors_set_sine((int16_t)a, (uint16_t)b, (uint16_t)c, clock_seconds());

  } else if(n == 2 && strcmp(verb, "presence") == 0 && parse_int(arg1, 0, 1, &a)) {
    sensors_set_presence((uint8_t)a);

  } else if(n == 1 && strcmp(verb, "help") == 0) {
    print_help();
    return;

  } else if(n != 1 || strcmp(verb, "status") != 0) {
    printf("Invalid command. Type 'help'.\n");
    return;
  }

  print_status(0); /* 0 = normal output (not DEBUG) */
}

/* Read sensors, update LEDs and detect new alarm conditions. */
static void sample_sensors(void)
{

  int16_t temperature = sensors_get_temperature(clock_seconds());
  uint8_t presence = sensors_get_presence();

  /* Calculate whether each alarm condition is active and reportable. */
  uint8_t high = temperature > temp_threshold;
  uint8_t report_high = high && alarms_enabled;
  uint8_t report_presence = presence && alarms_enabled;

  /* Map physical conditions to visible red and yellow LED indicators. */
  if(high) { leds_on(LEDS_RED); } else { leds_off(LEDS_RED); }
  if(presence) { leds_on(LEDS_YELLOW); } else { leds_off(LEDS_YELLOW); }

  if(!alarms_enabled) {
    alarm_head = alarm_count = 0;
  } else if((report_high && !previous_high) ||
            (report_presence && !previous_presence)) {
    /* Queue only rising transitions so normal periodic samples do not repeat alarms. */
    queue_alarm(temperature, high, presence);
  }

  /* Preserve this sample for transition detection during the next interval. */
  previous_high = report_high;
  previous_presence = report_presence;

  if(alarm_count) {
    notify_network();
  }
}

/* Handle serial commands and periodic sensor sampling. */
PROCESS_THREAD(room_sensor_process, ev, data)
{

  static struct etimer sensor_timer;

  PROCESS_BEGIN();
  printf("Room console ready. Type 'help' for commands.\n");
  etimer_set(&sensor_timer, CLOCK_SECOND);

  sample_sensors();
  while(1) {
    PROCESS_WAIT_EVENT();

    if(ev == serial_line_event_message && data != NULL) {
      handle_room_command((const char *)data);
      sample_sensors();

    } else if(ev == PROCESS_EVENT_TIMER && data == &sensor_timer) {
      sample_sensors();

      if(sensors_get_mode() == TEMP_SINE) {
        print_status(1); /* 1 = DEBUG message (hidden by Cooja "Hide DEBUG:") */
      }
      etimer_reset(&sensor_timer);
    } else if(ev == PROCESS_EVENT_POLL) {
      sample_sensors();
    }
  }
  PROCESS_END();
}
