// SPDX-License-Identifier: BSD-3-Clause
// SITL-only receiver; UDP transport terminates here, all RC mapping remains native PX4.
#include <px4_platform_common/module.h>
#include <px4_platform_common/getopt.h>
#include <px4_platform_common/tasks.h>
#include <drivers/drv_hrt.h>
#include <uORB/Publication.hpp>
#include <uORB/topics/input_rc.h>
#include <lib/rc/sbus.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <poll.h>
#include <unistd.h>
#include <ctime>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <cmath>
#include "Protocol.hpp"

class VirtualRC : public ModuleBase
{
public:
	static Descriptor desc;
	static int spawn(int argc, char *argv[])
	{
		desc.task_id = px4_task_spawn_cmd("virtual_rc", SCHED_DEFAULT, SCHED_PRIORITY_DEFAULT, 4096, trampoline, argv);

		if (desc.task_id < 0) { desc.task_id = -1; return -errno; } return 0;
	}
	static int trampoline(int argc, char *argv[])
	{
		return ModuleBase::run_trampoline_impl(desc, [](int ac, char *av[])->ModuleBase* { return create(ac, av); }, argc, argv);
	}
	static VirtualRC *create(int argc, char *argv[])
	{
		int index = 1, ch, port = 14600, timeout = 250; const char *arg = nullptr; const char *bind_ip = "127.0.0.1";

		while ((ch = px4_getopt(argc, argv, "p:t:b:", &index, &arg)) != EOF) {
			if (ch == 'b') { bind_ip = arg; continue; }

			char *end = nullptr; long v = arg ? strtol(arg, &end, 10) : -1;

			if (!arg || end == arg || *end || v < 1 || v > 65535) { PX4_ERR("invalid argument"); return nullptr; }

			if (ch == 'p') { port = int(v); } else if (ch == 't' && v >= 50 && v <= 2000) { timeout = int(v); }

			else { PX4_ERR("usage: start -p PORT -t 50..2000 -b IPV4"); return nullptr; }
		}

		auto *obj = new VirtualRC(port, timeout);

		if (!obj) { return nullptr; }

		sockaddr_in address{}; address.sin_family = AF_INET; address.sin_port = htons(port);

		if (inet_pton(AF_INET, bind_ip, &address.sin_addr) != 1) { delete obj; return nullptr; }

		obj->_fd = socket(AF_INET, SOCK_DGRAM, 0);

		if (obj->_fd < 0 || bind(obj->_fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0) {
			PX4_ERR("UDP bind failed (%d)", errno); delete obj; return nullptr;
		}

		PX4_INFO("UDP %s:%d, timeout %d ms; native SBUS -> input_rc", bind_ip, port, timeout); return obj;
	}
	VirtualRC(int port, int timeout): _port(port), _timeout(uint64_t(timeout) * 1000) {}
	~VirtualRC() override { if (_fd >= 0) { ::close(_fd); } }
	static int custom(int, char *[]) { return usage("unknown command"); }
	static int usage(const char *reason = nullptr)
	{
		if (reason) { PX4_WARN("%s", reason); }

		PRINT_MODULE_USAGE_NAME("virtual_rc", "simulation");
		PRINT_MODULE_USAGE_COMMAND("start");
		PRINT_MODULE_USAGE_PARAM_INT('p', 14600, 1, 65535, "UDP port", true);
		PRINT_MODULE_USAGE_PARAM_INT('t', 250, 50, 2000, "Wall-clock timeout in ms", true);
		PRINT_MODULE_USAGE_PARAM_STRING('b', "127.0.0.1", "IPV4", "Bind IPv4; use WSL eth0 IP for Windows bridge", true);
		PRINT_MODULE_USAGE_DEFAULT_COMMANDS(); return 0;
	}
	int print_status() override
	{
		PX4_INFO("port=%d accepted=%u invalid=%u stale=%u foreign=%u lost=%s", _port,
			 _accepted.load(), _invalid.load(), _stale.load(), _foreign.load(), _lost.load() ? "yes" : "no"); return 0;
	}
	void run() override
	{
		input_rc_s msg{};
		msg.input_source = input_rc_s::RC_INPUT_SOURCE_PX4FMU_SBUS; // Deliberately reuse native SBUS semantics.
		msg.rssi = -1; msg.link_quality = -1; msg.rssi_dbm = NAN; msg.rc_lost = true; msg.rc_failsafe = true;

		for (auto &v : msg.values) { v = UINT16_MAX; }

		uint64_t valid_wall = 0, last_publish = 0;
		vrc::Freshness freshness; sockaddr_in peer{}; bool have_peer = false;

		while (!should_exit()) {
			pollfd pfd{_fd, POLLIN, 0}; const int ready =::poll(&pfd, 1, 10);

			if (ready < 0 && errno != EINTR) { PX4_ERR("poll failed"); break; }

			if (ready > 0 && (pfd.revents & POLLIN)) {
				// Bounded work per loop prevents packet floods from starving timeout checks.
				for (unsigned i = 0; i < 32; ++i) {
					uint8_t bytes[256]; sockaddr_in from{}; socklen_t len = sizeof(from);
					ssize_t n = recvfrom(_fd, bytes, sizeof(bytes), MSG_DONTWAIT | MSG_TRUNC, reinterpret_cast<sockaddr *>(&from), &len);

					if (n < 0) { break; }

					vrc::Frame frame{};

					if (!vrc::decode(bytes, size_t(n), frame)) { ++_invalid; continue; }

					if (have_peer && (peer.sin_addr.s_addr != from.sin_addr.s_addr || peer.sin_port != from.sin_port)) {
						++_foreign; continue;
					}

					const uint64_t wall = wall_us();

					if (!freshness.accept(frame, wall, _timeout)) { ++_stale; continue; }

					peer = from; have_peer = true; ++_accepted;
					// Pack ten raw 11-bit values and invoke the unchanged PX4 native decoder.
					uint8_t sbus[25] {}; sbus[0] = 0x0f;

					for (unsigned c = 0; c < 10; ++c) {
						for (unsigned bit = 0; bit < 11; ++bit) {
							if (frame.ch[c] & (1u << bit)) { unsigned k = c * 11 + bit; sbus[1 + k / 8] |= uint8_t(1u << (k % 8)); }
						}
					}

					sbus[23] = uint8_t((frame.flags & 1u ? 4u : 0u) | (frame.flags & 2u ? 8u : 0u));
					uint16_t count = 0; bool fail = false, drop = false; unsigned decoder_drops = 0;

					if (!sbus_parse(wall, sbus, 25, msg.values, &count, &fail, &drop, &decoder_drops, 10) || count != 10) {
						++_invalid; continue;
					}

					msg.channel_count = 10; ++msg.rc_total_frame_count;
					uint32_t lost = freshness.skipped + (drop ? 1u : 0u);
					msg.rc_lost_frame_count = uint16_t(msg.rc_lost_frame_count + (lost > 65535 ? 65535 : lost));
					msg.rc_lost = fail || (drop && (!valid_wall || wall - valid_wall >= _timeout));
					msg.rc_failsafe = msg.rc_lost;

					if (!fail && !drop) { valid_wall = wall; msg.timestamp_last_signal = hrt_absolute_time(); }

					msg.timestamp = hrt_absolute_time(); _pub.publish(msg); last_publish = wall; _lost = msg.rc_lost;
				}
			}

			const uint64_t wall = wall_us();

			if (!valid_wall || wall - valid_wall >= _timeout) {
				msg.rc_lost = true; msg.rc_failsafe = true; _lost = true;

				if (wall - last_publish >= 50000) { msg.timestamp = hrt_absolute_time(); _pub.publish(msg); last_publish = wall; }
			}
		}

		msg.rc_lost = true; msg.rc_failsafe = true; msg.timestamp = hrt_absolute_time(); _pub.publish(msg);
	}
private:
	static uint64_t wall_us()
	{
		// Use elapsed host time without WSL clock-rate corrections. VRC1
		// compares this time with the independent MCU sampling clock.
		timespec t{};
		clock_gettime(CLOCK_MONOTONIC_RAW, &t);
		return uint64_t(t.tv_sec) * 1000000 + uint64_t(t.tv_nsec) / 1000;
	}
	int _fd{-1}; int _port; uint64_t _timeout;
	std::atomic<unsigned> _accepted{0}, _invalid{0}, _stale{0}, _foreign{0};
	std::atomic<bool> _lost{true};
	uORB::Publication<input_rc_s> _pub{ORB_ID(input_rc)};
};
ModuleBase::Descriptor VirtualRC::desc{spawn, custom, usage};
extern "C" __EXPORT int virtual_rc_main(int argc, char *argv[]) { return ModuleBase::main(VirtualRC::desc, argc, argv); }
