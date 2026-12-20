// license:BSD-3-Clause
// MAME stores a complete suspended Simon in its normal .sta format. The
// optional footer records when the emulated RTC stopped ticking on this host.
#pragma once

#include <cerrno>
#include <cstdio>
#include <ctime>
#include <unistd.h>

namespace simon_session {

constexpr char slot[] = "android-sleep";
constexpr char staging[] = "android-sleep-pending";

struct timestamp {
	int64_t magic, wall_ms, boot_ms, boot_id;
};

inline int64_t clock_ms(clockid_t clock)
{
	timespec value{};
	clock_gettime(clock, &value);
	return int64_t(value.tv_sec) * 1000 + value.tv_nsec / 1000000;
}

inline timestamp now(int boot_id)
{
	return { 0x53494d4f4e525443LL, clock_ms(CLOCK_REALTIME), clock_ms(CLOCK_BOOTTIME), boot_id };
}

inline bool commit(const std::string &pending, const std::string &final, const timestamp &started)
{
	// r+b deliberately fails if MAME rejected or removed the staged state.
	FILE *file = std::fopen(pending.c_str(), "r+b");
	if (!file)
		return false;
	bool ok = !std::fseek(file, 0, SEEK_END) && std::ftell(file) > 32 &&
		std::fwrite(&started, sizeof(started), 1, file) == 1 &&
		!std::fflush(file) && !fsync(fileno(file));
	if (std::fclose(file))
		ok = false;
	return ok && !std::rename(pending.c_str(), final.c_str());
}

inline int64_t elapsed_ms(const std::string &path, const timestamp &current)
{
	FILE *file = std::fopen(path.c_str(), "rb");
	if (!file)
		return -1;
	timestamp saved{};
	bool ok = !std::fseek(file, -long(sizeof(saved)), SEEK_END) &&
		std::fread(&saved, sizeof(saved), 1, file) == 1 && saved.magic == current.magic;
	std::fclose(file);
	if (!ok)
		return -1;
	// CLOCK_BOOTTIME includes Android deep sleep and ignores wall clock changes.
	// Across a host reboot only the difference of real-time stamps survives.
	const int64_t elapsed = saved.boot_id >= 0 && saved.boot_id == current.boot_id
		? current.boot_ms - saved.boot_ms : current.wall_ms - saved.wall_ms;
	return std::max<int64_t>(0, elapsed);
}

} // namespace simon_session
