#include "sbus.h"

static void invalidate(volatile SbusDecoder *decoder, SbusStatus status)
{
    decoder->sample.status = status;
    decoder->good_streak = 0u;
}

void Sbus_Push(volatile SbusDecoder *decoder, uint8_t byte)
{
    if (decoder->wait_for_idle) {
        return;
    }
    if ((decoder->used == 0u && byte != 0x0Fu) || decoder->used >= sizeof(decoder->packet)) {
        ++decoder->sample.invalid_frames;
        decoder->raw.available = false;
        invalidate(decoder, SBUS_INVALID);
        decoder->used = 0u;
        decoder->wait_for_idle = true;
        return;
    }
    decoder->packet[decoder->used++] = byte;
}

static void decode_packet(volatile SbusDecoder *decoder, uint64_t now_ms)
{
    const volatile uint8_t *packet = decoder->packet;
    const uint8_t flags = packet[23];
    if (packet[24] != 0x00u || (flags & 0xF0u) != 0u) {
        ++decoder->sample.invalid_frames;
        decoder->raw.available = false;
        invalidate(decoder, SBUS_INVALID);
        return;
    }
    // 即使帧带 Frame Lost/Failsafe 位，Virtual RC 也获得该帧的原始通道。
    for (unsigned channel = 0u; channel < SBUS_CHANNELS; ++channel) {
        const unsigned bit = 11u * channel;
        const unsigned offset = 1u + bit / 8u;
        const uint32_t window = (uint32_t)packet[offset]
                              | ((uint32_t)packet[offset + 1u] << 8u)
                              | ((uint32_t)packet[offset + 2u] << 16u);
        decoder->raw.channels[channel] = (uint16_t)((window >> (bit % 8u)) & 0x07FFu);
    }
    decoder->raw.flags = (flags >> 2u) & (SBUS_RAW_FRAME_LOST | SBUS_RAW_FAILSAFE);
    ++decoder->raw.sequence;
    decoder->raw.sample_time_us = now_ms * 1000u;
    decoder->raw.available = true;

    if ((decoder->raw.flags & SBUS_RAW_FRAME_LOST) != 0u) {
        ++decoder->sample.lost_frames;
    }
    if ((decoder->raw.flags & SBUS_RAW_FAILSAFE) != 0u) {
        ++decoder->sample.failsafe_frames;
        invalidate(decoder, SBUS_FAILSAFE);
        return;
    }
    if ((decoder->raw.flags & SBUS_RAW_FRAME_LOST) != 0u) {
        invalidate(decoder, SBUS_FRAME_LOST);
        return;
    }

    for (unsigned channel = 0u; channel < SBUS_CHANNELS; ++channel) {
        decoder->sample.channels[channel] = decoder->raw.channels[channel];
    }
#if SBUS_FAILSAFE_CH
    if (decoder->sample.channels[SBUS_FAILSAFE_CH - 1u] <= SBUS_FAILSAFE_MAX) {
        ++decoder->sample.failsafe_frames;
        invalidate(decoder, SBUS_FAILSAFE);
        return;
    }
#endif
    if ((uint32_t)now_ms - decoder->sample.last_good_ms >= SBUS_TIMEOUT_MS) {
        decoder->good_streak = 0u;
    }
    decoder->sample.last_good_ms = (uint32_t)now_ms;
    ++decoder->sample.good_frames;
    if (decoder->good_streak < SBUS_RECOVERY_FRAMES) {
        ++decoder->good_streak;
    }
    decoder->sample.status = decoder->good_streak >= SBUS_RECOVERY_FRAMES ? SBUS_OK : SBUS_WAITING;
}

void Sbus_Idle(volatile SbusDecoder *decoder, uint64_t now_ms)
{
    // 用空闲边界确认恰好 25 字节。帧内即使出现 0x0F 也不重新同步。
    if (decoder->used == sizeof(decoder->packet)) {
        decode_packet(decoder, now_ms);
    } else if (decoder->used != 0u) {
        ++decoder->sample.invalid_frames;
        decoder->raw.available = false;
        invalidate(decoder, SBUS_INVALID);
    }
    decoder->used = 0u;
    decoder->wait_for_idle = false;
}

void Sbus_UartError(volatile SbusDecoder *decoder)
{
    ++decoder->sample.uart_errors;
    decoder->raw.available = false;
    invalidate(decoder, SBUS_INVALID);
    decoder->used = 0u;
    decoder->wait_for_idle = true;
}

void Sbus_ApplyTimeout(SbusSample *sample, uint32_t now_ms)
{
    if (now_ms - sample->last_good_ms >= SBUS_TIMEOUT_MS) {
        sample->status = SBUS_TIMEOUT;
    }
}
