#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "controller.h"
#include "mode_control.h"
#include "vrc.h"

static void pack(uint8_t packet[25], const uint16_t channels[SBUS_CHANNELS], uint8_t flags)
{
    memset(packet, 0, 25u);
    packet[0] = 0x0Fu;
    packet[23] = flags;
    for (unsigned channel = 0u; channel < SBUS_CHANNELS; ++channel) {
        for (unsigned bit = 0u; bit < 11u; ++bit) {
            const unsigned offset = 11u * channel + bit;
            if ((channels[channel] & (1u << bit)) != 0u) {
                packet[1u + offset / 8u] |= (uint8_t)(1u << (offset % 8u));
            }
        }
    }
}

static void receive(SbusDecoder *decoder, const uint8_t *packet, unsigned length, uint32_t time)
{
    for (unsigned i = 0u; i < length; ++i) {
        Sbus_Push(decoder, packet[i]);
    }
    Sbus_Idle(decoder, time);
}

static void check_sbus(void)
{
    const uint16_t channels[SBUS_CHANNELS] = {15, 0, 2047, 992, 1001, 400, 1300, 1599, 1910, 1811};
    uint8_t packet[26] = {0};
    pack(packet, channels, 0u);
    assert(packet[1] == 0x0Fu);
    SbusDecoder decoder = {0};
    receive(&decoder, packet, 25, 100);
    assert(decoder.sample.status == SBUS_WAITING);
    receive(&decoder, packet, 25, 110);
    assert(decoder.sample.status == SBUS_OK && decoder.sample.good_frames == 2u);
    assert(memcmp(decoder.sample.channels, channels, sizeof(channels)) == 0);

    packet[23] = 0x04u;
    receive(&decoder, packet, 25, 120);
    assert(decoder.sample.status == SBUS_FRAME_LOST && decoder.sample.lost_frames == 1u);
    uint16_t flagged_channels[SBUS_CHANNELS];
    memcpy(flagged_channels, channels, sizeof(flagged_channels));
    flagged_channels[2] = 200u;
    pack(packet, flagged_channels, 0x0Cu);
    receive(&decoder, packet, 25, 130);
    assert(decoder.sample.status == SBUS_FAILSAFE && decoder.sample.failsafe_frames == 1u);
    assert(decoder.sample.last_good_ms == 110u);
    assert(decoder.raw.available && decoder.raw.flags == 3u);
    assert(decoder.raw.sequence == 4u && decoder.raw.sample_time_us == 130000u);
    assert(memcmp(decoder.raw.channels, flagged_channels, sizeof(flagged_channels)) == 0);
    assert(memcmp(decoder.sample.channels, channels, sizeof(channels)) == 0);

    pack(packet, channels, 0u);
    packet[24] = 0x55u;
    receive(&decoder, packet, 25, 140);
    assert(decoder.sample.status == SBUS_INVALID);
    packet[24] = 0u;
    receive(&decoder, packet, 8, 150);
    receive(&decoder, packet, 26, 160);
    packet[23] = 0x80u;
    receive(&decoder, packet, 25, 170);
    assert(decoder.sample.invalid_frames == 4u);
    assert(decoder.sample.good_frames == 2u);
    assert(!decoder.raw.available && decoder.raw.sequence == 4u);

    packet[23] = 0u;
    receive(&decoder, packet, 25, 180);
    assert(decoder.sample.status == SBUS_WAITING);
    Sbus_UartError(&decoder);
    receive(&decoder, packet, 25, 190);
    assert(decoder.sample.status == SBUS_INVALID && decoder.sample.uart_errors == 1u);
    receive(&decoder, packet, 25, 200);
    receive(&decoder, packet, 25, 210);
    assert(decoder.sample.status == SBUS_OK);
    SbusSample copy = decoder.sample;
    Sbus_ApplyTimeout(&copy, 269);
    assert(copy.status == SBUS_OK);
    Sbus_ApplyTimeout(&copy, 270);
    assert(copy.status == SBUS_TIMEOUT);
    receive(&decoder, packet, 25, 270);
    assert(decoder.sample.status == SBUS_WAITING);
    receive(&decoder, packet, 25, 280);
    assert(decoder.sample.status == SBUS_OK);

#if SBUS_FAILSAFE_CH
    uint16_t preset[SBUS_CHANNELS];
    memcpy(preset, channels, sizeof(preset));
    preset[SBUS_FAILSAFE_CH - 1u] = SBUS_FAILSAFE_MAX;
    pack(packet, preset, 0u);
    receive(&decoder, packet, 25, 290);
    assert(decoder.sample.status == SBUS_FAILSAFE && decoder.sample.last_good_ms == 280u);
#endif

    copy.last_good_ms = UINT32_MAX - 10u;
    copy.status = SBUS_OK;
    Sbus_ApplyTimeout(&copy, 49u);
    assert(copy.status == SBUS_TIMEOUT);
}

static void check_vrc(void)
{
    SbusRawFrame raw = {
        .sample_time_us = UINT64_C(4294967300000), .sequence = UINT32_C(0xFFFFFFFE), .flags = 3u,
        .channels = {0, 1, 1023, 1024, 2047, 200, 520, 840, 1480, 1800},
    };
    const uint8_t expected[VRC_PACKET_SIZE] = {
        0x56, 0x52, 0x43, 0x31, 0x01, 0x03, 0x0A, 0x00, 0xFE, 0xFF, 0xFF, 0xFF,
        0xA0, 0x0F, 0x00, 0x00, 0xE8, 0x03, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
        0xFF, 0x03, 0x00, 0x04, 0xFF, 0x07, 0xC8, 0x00, 0x08, 0x02, 0x48, 0x03,
        0xC8, 0x05, 0x08, 0x07, 0x9C, 0x0A, 0x23, 0xAB,
    };
    uint8_t packet[VRC_PACKET_SIZE];
    Vrc_Encode(packet, &raw);
    assert(memcmp(packet, expected, sizeof(packet)) == 0);
}

static void check_controls(void)
{
    ModeKey key;
    ModeKey_Init(&key, true, 0u);
    assert(!ModeKey_Update(&key, true, 100u));
    assert(!ModeKey_Update(&key, false, 110u));
    assert(!ModeKey_Update(&key, false, 135u));
    assert(!ModeKey_Update(&key, true, 140u));
    assert(!ModeKey_Update(&key, false, 145u));
    assert(!ModeKey_Update(&key, true, 150u));
    assert(!ModeKey_Update(&key, true, 174u));
    assert(ModeKey_Update(&key, true, 175u));
    assert(!ModeKey_Update(&key, true, 900u));

    ModeLed led = {0};
    assert(ModeLed_Update(&led, LED_JOYSTICK, 0u));
    assert(ModeLed_Update(&led, LED_VIRTUAL_RC, 10u));
    assert(!ModeLed_Update(&led, LED_VIRTUAL_RC, 510u));
    assert(ModeLed_Update(&led, LED_SIGNAL_LOST, 600u));
    assert(!ModeLed_Update(&led, LED_SIGNAL_LOST, 700u));
    assert(ModeLed_Update(&led, LED_SIGNAL_LOST, 800u));
    assert(ModeLed_Update(&led, LED_JOYSTICK, 810u));
}

static void check_mapping(void)
{
    SbusSample sample = {
        .channels = {172, 1811, 992, 2047, 172, 992, 172, 172, 0, 1811},
        .status = SBUS_OK,
    };
    JoystickState state;
    Controller_Map(&state, &sample);
    assert(state.axes[0] == INT16_MIN && state.axes[1] == INT16_MAX);
    assert(state.axes[2] == 0 && state.axes[3] == INT16_MAX);
    assert(state.axes[4] == INT16_MIN && state.axes[5] == INT16_MAX);
    assert(state.buttons == 0x29u); /* 按钮 1、4、6 */
    sample.channels[4] = 1000u;
    Controller_Map(&state, &sample);
    assert((state.buttons & 3u) == 1u);
    sample.channels[4] = 1020u;
    Controller_Map(&state, &sample);
    assert((state.buttons & 3u) == 2u);

    const uint16_t positions[] = {172, 992, 1811};
    for (unsigned a = 0u; a < 2u; ++a) {
        for (unsigned b = 0u; b < 3u; ++b) {
            sample.channels[6] = positions[2u * a];
            sample.channels[7] = positions[b];
            Controller_Map(&state, &sample);
            assert((state.buttons & 0x7E0u) == (UINT32_C(1) << (5u + 3u * a + b)));
        }
    }
    sample.status = SBUS_FAILSAFE;
    Controller_Map(&state, &sample);
    const int16_t safe[] = {0, 0, INT16_MIN, 0, 0, 0};
    assert(memcmp(state.axes, safe, sizeof(safe)) == 0 && state.buttons == 0u);
    uint8_t report[JOYSTICK_REPORT_SIZE];
    Controller_Encode(report, &state);
    const uint8_t safe_report[16] = {0, 0, 0, 0, 0, 0x80};
    assert(memcmp(report, safe_report, sizeof(report)) == 0);
}

static void check_demo(void)
{
    JoystickState state;
    uint8_t report[JOYSTICK_REPORT_SIZE];
    for (unsigned axis = 0u; axis < AXIS_COUNT; ++axis) {
        Controller_Demo(&state, 3000u + 3000u * axis);
        assert(state.axes[axis] == INT16_MIN);
        Controller_Demo(&state, 5500u + 3000u * axis);
        assert(state.axes[axis] == INT16_MAX);
    }
    for (unsigned button = 0u; button < BUTTON_COUNT; ++button) {
        const uint32_t now = 3000u + 3000u * AXIS_COUNT + 500u * button;
        Controller_Demo(&state, now);
        Controller_Encode(report, &state);
        assert(state.buttons == (UINT32_C(1) << button));
        assert(report[12u + button / 8u] == (1u << (button % 8u)));
        Controller_Demo(&state, now + 250u);
        assert(state.buttons == 0u);
    }
}

int main(void)
{
    check_sbus();
    check_vrc();
    check_controls();
    check_mapping();
    check_demo();
    puts("SBUS, VRC1 serialization, button debounce, LED periods and HID mapping passed");
    return 0;
}
