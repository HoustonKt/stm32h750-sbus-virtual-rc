// SPDX-License-Identifier: BSD-3-Clause
#include "../../src/modules/simulation/virtual_rc/Protocol.hpp"
#include <cassert>
#include <cstdio>
int main()
{
	vrc::Freshness f; vrc::Frame a{}; a.seq = 0xfffffffe; a.sample_us = 1000000;
	assert(f.accept(a, 2000000, 250000));
	assert(!f.accept(a, 2100000, 250000)); // duplicate
	--a.seq; assert(!f.accept(a, 2110000, 250000)); // backwards
	a.seq = 0xffffffff; a.sample_us += 20000; assert(f.accept(a, 2020000, 250000));
	a.seq = 0; a.sample_us += 20000; assert(f.accept(a, 2040000, 250000)); // wrap
	a.seq = 1; assert(!f.accept(a, 2060000, 250000)); // new sequence, stale sample
	a.sample_us += 20000; assert(!f.accept(a, 2500000, 250000)); // queued delayed data
	a.sample_us = 1500000; assert(f.accept(a, 2500000, 250000)); // genuine recovery
	a.seq = 2; a.sample_us = 9000000; assert(!f.accept(a, 2520000, 250000)); // clock leap
	uint8_t b[44] {}; vrc::Frame d{};
	assert(!vrc::decode(b, 44, d)); assert(!vrc::decode(b, 43, d)); assert(!vrc::decode(b, 45, d));
	// Known CRC vector, valid packet, and strict field/range validation.
	const uint8_t vector[] = "123456789";
	assert(vrc::crc(vector, 9) == 0xcbf43926u);
	b[0] = 'V'; b[1] = 'R'; b[2] = 'C'; b[3] = '1'; b[4] = 1; b[6] = 10; b[12] = 1;
	auto seal = [&b]() { auto c = vrc::crc(b, 40); for (unsigned i = 0; i < 4; ++i) { b[40 + i] = c >> (8 * i); } };
	seal(); assert(vrc::decode(b, 44, d));
	b[20] = 255; b[21] = 7; seal(); assert(vrc::decode(b, 44, d) && d.ch[0] == 2047);
	b[20] = 0; b[21] = 8; seal(); assert(!vrc::decode(b, 44, d)); b[21] = 0;
	b[4] = 2; seal(); assert(!vrc::decode(b, 44, d)); b[4] = 1;
	b[5] = 4; seal(); assert(!vrc::decode(b, 44, d)); b[5] = 0;
	b[6] = 9; seal(); assert(!vrc::decode(b, 44, d)); b[6] = 10;
	b[7] = 1; seal(); assert(!vrc::decode(b, 44, d)); b[7] = 0;
	b[12] = 0; seal(); assert(!vrc::decode(b, 44, d)); b[12] = 1;
	seal(); b[40] ^= 1; assert(!vrc::decode(b, 44, d));
	std::puts("protocol ordering/wrap/stale-time/recovery/size checks PASS");
}
