/******************************************************************************
 * @file     hid_tool_api.c
 * @brief    Extracted HID tool logic for quick porting.
 *****************************************************************************/

#include <stdio.h>
#include <string.h>

#include "NuMicro.h"
#include "hid_transfer.h"
#include "hid_tool_api.h"
#include "misc_config.h"

#define HID_PAYLOAD_SIZE                (64)
#define HID_HANDSHAKE_ENABLE_DEFAULT    (0)     /* 1: Learn first command as handshake key, then echo it every cycle */
#define HID_ECHO_MODE_DEFAULT           (0)     /* 1: Always echo payload (echo mode) */
#define HID_COUNTER_INDEX               (HID_PAYLOAD_SIZE - 3)
#define HID_TRAILER_A5_0                (HID_PAYLOAD_SIZE - 2)
#define HID_TRAILER_A5_1                (HID_PAYLOAD_SIZE - 1)

#define HID_PACKET_HEADER               (0x5A)
#define HID_PACKET_TRAIL                (0xA5)
#define HID_CMD_ECHO_MODE               (0xEE)  /* 0x5A 0x5A 0xEE [0x00/0x01] */

static uint8_t g_u8HandshakeEnabled = HID_HANDSHAKE_ENABLE_DEFAULT;
static uint8_t g_u8EchoMode = HID_ECHO_MODE_DEFAULT;
static uint8_t g_u8HandshakeKeyValid = 0;
static uint32_t g_u32HandshakeKeyLen = 0;
static uint8_t g_au8HandshakeKey[EP3_MAX_PKT_SIZE] = {0};
static uint8_t g_u8CmdCounter = 0;
static uint16_t g_u16AdcMock[3] = { 0x1010, 0x2020, 0x3030 };
#define HID_FIXED_VALUE0                (0x1357)

/* Shared between ISR context and main loop. */
static volatile uint8_t g_u8CmdProcessReady = 0;
static volatile uint8_t g_u8EP3Ready = 0;

static uint8_t hid_buffer_to_pc[EP2_MAX_PKT_SIZE] = {0};
static uint8_t hid_buffer_from_pc[EP3_MAX_PKT_SIZE] = {0};

static uint8_t hid_next_counter(void)
{
    g_u8CmdCounter++;
    return g_u8CmdCounter;
}

static void hid_set_u16_le(uint8_t *buf, uint32_t offset, uint16_t value)
{
    buf[offset] = (uint8_t)(value & 0xFF);
    buf[offset + 1] = (uint8_t)((value >> 8) & 0xFF);
}

static void hid_apply_trailer(uint8_t *buf, uint8_t counter)
{
    buf[HID_COUNTER_INDEX] = counter;
    buf[HID_TRAILER_A5_0] = HID_PACKET_TRAIL;
    buf[HID_TRAILER_A5_1] = HID_PACKET_TRAIL;
}

static void hid_build_response(const uint8_t *rx, uint32_t rx_len, uint8_t *tx, uint8_t counter)
{
    uint32_t copy_len = 0;
    reset_buffer(tx, 0xFF, EP2_MAX_PKT_SIZE);

    if (rx_len >= 3 && rx[0] == HID_PACKET_HEADER && rx[1] == HID_PACKET_HEADER)
    {
        if (rx[2] == 0x1A)
        {
            tx[0] = HID_PACKET_HEADER;   // HEADER
            tx[1] = HID_PACKET_HEADER;   // HEADER
            tx[2] = 0x1A;   // emulate :ADC

            g_u16AdcMock[0] += 0x0001;
            g_u16AdcMock[1] += 0x0001;
            g_u16AdcMock[2] += 0x0001;

            hid_set_u16_le(tx, 3, g_u16AdcMock[0]);
            hid_set_u16_le(tx, 5, g_u16AdcMock[1]);
            hid_set_u16_le(tx, 7, g_u16AdcMock[2]);
        }
        else if (rx[2] == 0x1B)
        {
            tx[0] = HID_PACKET_HEADER;   // HEADER
            tx[1] = HID_PACKET_HEADER;   // HEADER
            tx[2] = 0x1B;   // emulate :fix value
            hid_set_u16_le(tx, 3, HID_FIXED_VALUE0);
        }
        else if (rx[2] == 0x1C)
        {
            tx[0] = HID_PACKET_HEADER;   // HEADER
            tx[1] = HID_PACKET_HEADER;   // HEADER
            tx[2] = 0x1C;   // emulate :set MCU behavior
            tx[3] = 0xB0;
        }
        else
        {
            tx[0] = HID_PACKET_HEADER;   // HEADER
            tx[1] = HID_PACKET_HEADER;   // HEADER
            tx[2] = rx[2];
        }
    }
    else if (rx_len > 0)
    {
        copy_len = (rx_len > 3) ? 3 : rx_len;
        copy_buffer(tx, (void *)rx, copy_len);
    }

    hid_apply_trailer(tx, counter);
}

static uint8_t hid_check_echo_mode_cmd(const uint8_t *rx, uint32_t rx_len)
{
    if (rx_len < 4) {
        return 0;
    }
    if (rx[0] == HID_PACKET_HEADER && rx[1] == HID_PACKET_HEADER && rx[2] == HID_CMD_ECHO_MODE) {
        g_u8EchoMode = (rx[3] != 0) ? 1 : 0;
        return 1;
    }
    return 0;
}

static void hid_capture_handshake_key(const uint8_t *rx, uint32_t rx_len)
{
    if (!g_u8HandshakeEnabled || g_u8HandshakeKeyValid || (rx_len == 0)) {
        return;
    }
    if (rx_len > EP3_MAX_PKT_SIZE) {
        rx_len = EP3_MAX_PKT_SIZE;
    }
    reset_buffer(g_au8HandshakeKey, 0x00, sizeof(g_au8HandshakeKey));
    copy_buffer(g_au8HandshakeKey, (void *)rx, rx_len);
    g_u32HandshakeKeyLen = rx_len;
    g_u8HandshakeKeyValid = 1;

    printf("[HID][HS] key learned (len=%lu)\r\n", (unsigned long)g_u32HandshakeKeyLen);
}

static uint8_t hid_check_handshake_cmd(const uint8_t *rx, uint32_t rx_len)
{
    if (!g_u8HandshakeEnabled || !g_u8HandshakeKeyValid) {
        return 0;
    }
    if (rx_len != g_u32HandshakeKeyLen) {
        return 0;
    }
    return (memcmp(g_au8HandshakeKey, rx, rx_len) == 0) ? 1 : 0;
}

void HidTool_ResetState(void)
{
    g_u8CmdCounter = 0;
    g_u8EchoMode = HID_ECHO_MODE_DEFAULT;
    g_u8HandshakeKeyValid = 0;
    g_u32HandshakeKeyLen = 0;
    reset_buffer(g_au8HandshakeKey, 0x00, sizeof(g_au8HandshakeKey));
    g_u8CmdProcessReady = 0;
    g_u8EP3Ready = 0;
}

void HidTool_OnOutReady(void)
{
    g_u8EP3Ready = 1;
}

void HidTool_GetOutReport(uint8_t *pu8EpBuf, uint32_t u32Size)
{
    uint32_t copy_len = u32Size;
    uint8_t counter = 0;
    uint8_t do_echo = 0;
    uint8_t is_mode_cmd = 0;
    uint8_t is_handshake_cmd = 0;

    if (copy_len > EP3_MAX_PKT_SIZE)
    {
        copy_len = EP3_MAX_PKT_SIZE;
    }

    reset_buffer(hid_buffer_from_pc, 0x00, sizeof(hid_buffer_from_pc));
    USBD_MemCopy((uint8_t *)&hid_buffer_from_pc, pu8EpBuf, copy_len);

    printf("[HID][RX] len=%lu\r\n", (unsigned long)copy_len);
    dump_buffer8_hex(hid_buffer_from_pc, EP3_MAX_PKT_SIZE);

    counter = hid_next_counter();
    is_mode_cmd = hid_check_echo_mode_cmd(hid_buffer_from_pc, copy_len);
    if (!is_mode_cmd) {
        hid_capture_handshake_key(hid_buffer_from_pc, copy_len);
    }
    is_handshake_cmd = hid_check_handshake_cmd(hid_buffer_from_pc, copy_len);
    do_echo = (g_u8EchoMode != 0) || is_mode_cmd || (g_u8HandshakeEnabled && is_handshake_cmd);

    reset_buffer(hid_buffer_to_pc, 0x00, sizeof(hid_buffer_to_pc));
    if (copy_len > 0)
    {
        if (do_echo)
        {
            copy_buffer(hid_buffer_to_pc, hid_buffer_from_pc, copy_len);
            if (is_mode_cmd) {
                printf("[HID][TX] echo (set echo mode = %u)\r\n", g_u8EchoMode);
            } else if (g_u8EchoMode) {
                printf("[HID][TX] echo (mode)\r\n");
            } else if (g_u8HandshakeEnabled && is_handshake_cmd) {
                printf("[HID][TX] echo (handshake cmd)\r\n");
            } else {
                printf("[HID][TX] echo\r\n");
            }
        }
        else
        {
            hid_build_response(hid_buffer_from_pc, copy_len, hid_buffer_to_pc, counter);
            printf("[HID][TX] transformed\r\n");
        }

        dump_buffer8_hex(hid_buffer_to_pc, EP2_MAX_PKT_SIZE);
        g_u8CmdProcessReady = 1;
    }
}

void HidTool_SetInReport(void)
{
    if (!g_u8CmdProcessReady)
    {
        return;
    }

    USBD_MemCopy((uint8_t *)(USBD_BUF_BASE + USBD_GET_EP_BUF_ADDR(EP2)),
                 (void *)&hid_buffer_to_pc,
                 EP2_MAX_PKT_SIZE);
    USBD_SET_PAYLOAD_LEN(EP2, EP2_MAX_PKT_SIZE);

    g_u8CmdProcessReady = 0;
    reset_buffer(hid_buffer_to_pc, 0x00, sizeof(hid_buffer_to_pc));
}

void HidTool_Process(void)
{
    uint8_t *ptr;

    if (g_u8EP3Ready)
    {
        g_u8EP3Ready = 0;
        g_u8CmdProcessReady = 0;

        /* Interrupt OUT */
        ptr = (uint8_t *)(USBD_BUF_BASE + USBD_GET_EP_BUF_ADDR(EP3));
        HidTool_GetOutReport(ptr, USBD_GET_PAYLOAD_LEN(EP3));
        USBD_SET_PAYLOAD_LEN(EP3, EP3_MAX_PKT_SIZE);
    }

    HidTool_SetInReport();
}
