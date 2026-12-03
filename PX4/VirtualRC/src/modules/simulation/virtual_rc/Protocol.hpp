// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <cstdint>
#include <cstddef>
namespace vrc
{
constexpr size_t SIZE = 44;
inline uint32_t u32(const uint8_t *p)
{
	return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
inline uint64_t u64(const uint8_t *p) { return u32(p) | uint64_t(u32(p + 4)) << 32; }
inline uint32_t crc(const uint8_t *p, size_t n)
{
	uint32_t c = 0xffffffffu;

	for (size_t i = 0; i < n; ++i) {
		c ^= p[i];

		for (unsigned b = 0; b < 8; ++b) { c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); }
	}

	return ~c;
}
struct Frame { uint32_t seq{}; uint64_t sample_us{}; uint16_t ch[10] {}; uint8_t flags{}; };
inline bool decode(const uint8_t *p, size_t n, Frame &f)
{
	if (n != SIZE || p[0] != 'V' || p[1] != 'R' || p[2] != 'C' || p[3] != '1' ||
	    p[4] != 1 || (p[5] & ~3u) || p[6] != 10 || p[7] != 0 || crc(p, 40) != u32(p + 40)) { return false; }

	f.seq = u32(p + 8); f.sample_us = u64(p + 12); f.flags = p[5];

	if (!f.sample_us || f.sample_us > INT64_MAX / 2) { return false; }

	for (unsigned i = 0; i < 10; ++i) {
		f.ch[i] = uint16_t(p[20 + 2 * i]) | uint16_t(p[21 + 2 * i]) << 8;

		if (f.ch[i] > 2047) { return false; }
	}

	return true;
}
// Sequence wraps modulo 2^32; stream/source clock must not reset during a receiver session.
class Freshness
{
public:
	bool accept(const Frame &f, uint64_t now, uint64_t timeout)
	{
		if (_seen) {
			const uint32_t delta = f.seq - _seq;

			if (delta == 0 || delta >= 0x80000000u || f.sample_us <= _sample) { return false; }

			// Map source clock to receiver wall monotonic clock using lowest observed transport delay.
			const int64_t offset = int64_t(now) - int64_t(f.sample_us);

			if (offset > _offset + int64_t(timeout) || offset < _offset - int64_t(timeout)) { return false; }

			if (offset < _offset) { _offset = offset; }

			skipped = delta - 1;

		} else {
			_offset = int64_t(now) - int64_t(f.sample_us); skipped = 0;
		}

		_seq = f.seq; _sample = f.sample_us; _seen = true; return true;
	}
	uint32_t skipped{};
private:
	bool _seen{}; uint32_t _seq{}; uint64_t _sample{}; int64_t _offset{};
};
}
