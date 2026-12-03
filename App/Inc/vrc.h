#ifndef VRC_H
#define VRC_H

#include "sbus.h"

#define VRC_PACKET_SIZE 44u

void Vrc_Encode(uint8_t packet[VRC_PACKET_SIZE], const SbusRawFrame *frame);

#endif
