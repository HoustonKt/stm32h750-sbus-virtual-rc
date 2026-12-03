#include "vrc.h"

static void write_u32(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0u; i < 4u; ++i) {
        bytes[i] = (uint8_t)(value >> (8u * i));
    }
}

void Vrc_Encode(uint8_t packet[VRC_PACKET_SIZE], const SbusRawFrame *frame)
{
    // 与 PX4 Virtual RC 的 Protocol.hpp 一致。USB 字节流和 UDP 使用同一帧。
    packet[0] = 'V';
    packet[1] = 'R';
    packet[2] = 'C';
    packet[3] = '1';
    packet[4] = 1u;
    packet[5] = frame->flags;
    packet[6] = SBUS_CHANNELS;
    packet[7] = 0u;
    write_u32(&packet[8], frame->sequence);
    write_u32(&packet[12], (uint32_t)frame->sample_time_us);
    write_u32(&packet[16], (uint32_t)(frame->sample_time_us >> 32u));
    for (unsigned i = 0u; i < SBUS_CHANNELS; ++i) {
        packet[20u + 2u * i] = (uint8_t)frame->channels[i];
        packet[21u + 2u * i] = (uint8_t)(frame->channels[i] >> 8u);
    }
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0u; i < 40u; ++i) {
        crc ^= packet[i];
        for (unsigned bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1u) ^ (UINT32_C(0xEDB88320) & (0u - (crc & 1u)));
        }
    }
    write_u32(&packet[40], ~crc);
}
