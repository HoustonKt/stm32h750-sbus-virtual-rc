#ifndef SBUS_H
#define SBUS_H

#include <stdbool.h>
#include <stdint.h>

#define SBUS_CHANNELS 10u
#define SBUS_TIMEOUT_MS 60u
#define SBUS_RECOVERY_FRAMES 2u
#define SBUS_RAW_FRAME_LOST 0x01u
#define SBUS_RAW_FAILSAFE 0x02u

// 可选：将一个通道的低值设为接收机失联标记，填 0 停用。
#ifndef SBUS_FAILSAFE_CH
#define SBUS_FAILSAFE_CH 0
#endif
#ifndef SBUS_FAILSAFE_MAX
#define SBUS_FAILSAFE_MAX 400
#endif
#if SBUS_FAILSAFE_CH < 0 || SBUS_FAILSAFE_CH > SBUS_CHANNELS || SBUS_FAILSAFE_MAX < 0 || SBUS_FAILSAFE_MAX >= 2047
#error Use an SBUS failsafe channel from 0 to 10 and a raw threshold from 0 to 2046
#endif

typedef enum {
    SBUS_WAITING, SBUS_OK, SBUS_FRAME_LOST, SBUS_FAILSAFE, SBUS_INVALID, SBUS_TIMEOUT
} SbusStatus;

typedef struct {
    uint16_t channels[SBUS_CHANNELS];
    uint32_t last_good_ms;
    SbusStatus status;
    uint32_t good_frames;
    uint32_t invalid_frames;
    uint32_t lost_frames;
    uint32_t failsafe_frames;
    uint32_t uart_errors;
} SbusSample;

typedef struct {
    uint64_t sample_time_us;
    uint32_t sequence;
    uint16_t channels[SBUS_CHANNELS];
    uint8_t flags;
    bool available;
} SbusRawFrame;

typedef struct {
    SbusSample sample;
    SbusRawFrame raw;
    uint8_t packet[25];
    uint8_t used;
    uint8_t good_streak;
    bool wait_for_idle;
} SbusDecoder;

void Sbus_Push(volatile SbusDecoder *decoder, uint8_t byte);
void Sbus_Idle(volatile SbusDecoder *decoder, uint64_t now_ms);
void Sbus_UartError(volatile SbusDecoder *decoder);
void Sbus_ApplyTimeout(SbusSample *sample, uint32_t now_ms);

#endif
