// license:BSD-3-Clause
// Android case controls. JNI publishes input and requests for the emulation thread.
#pragma once

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <jni.h>
#include <mutex>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

namespace simon_case {

enum class Action { idle, attach, eject, connector, dock };
inline constexpr int dock_connector = 3;
inline constexpr int docked_light = 1 << 28;
inline constexpr int contrast_reset_light = 1 << 29;

// The wired path reaches this socket through adb forward. The wireless path
// accepts only the bridge running in the app itself.
class link_pc_dock
{
public:
	bool attach(bool wireless)
	{
		if (attached())
		{
			if (m_wireless != wireless)
				disconnect_peer();
			m_wireless = wireless;
			return true;
		}
		constexpr char name[] = "org.interinit.simonulator.linkpc";
		sockaddr_un address{};
		address.sun_family = AF_UNIX;
		std::memcpy(address.sun_path + 1, name, sizeof(name) - 1);
		m_listener = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
		if (m_listener < 0)
			return false;
		if (bind(m_listener, reinterpret_cast<const sockaddr *>(&address), offsetof(sockaddr_un, sun_path) + sizeof(name)) < 0
			|| listen(m_listener, 1) < 0)
		{
			detach();
			return false;
		}
		m_wireless = wireless;
		return true;
	}

	bool attached() const { return m_listener >= 0; }
	bool peer_connected() const { return m_peer >= 0; }

	void detach()
	{
		disconnect_peer();
		if (m_listener >= 0)
			close(m_listener);
		m_listener = -1;
	}

	void transmit(u8 data)
	{
		if (!peer_connected())
			return;
		// A stalled peer must not block the emulator or silently skip bytes.
		if (m_tx.size() == 4096)
			disconnect_peer();
		else
			m_tx.push_back(data);
	}

	unsigned poll(u8 *input, unsigned capacity)
	{
		if (!attached())
			return 0;
		if (!peer_connected())
		{
			const int peer = accept4(m_listener, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
			if (peer < 0)
				return 0;
			ucred credentials{};
			socklen_t size = sizeof(credentials);
			if (getsockopt(peer, SOL_SOCKET, SO_PEERCRED, &credentials, &size) < 0
				|| (m_wireless ? credentials.uid != getuid() : (credentials.uid != 2000 && credentials.uid != 0)))
			{
				close(peer);
				return 0;
			}
			m_peer = peer;
		}
		if (!m_tx.empty())
		{
			const ssize_t sent = send(m_peer, m_tx.data(), m_tx.size(), MSG_NOSIGNAL);
			if (sent > 0)
				m_tx.erase(m_tx.begin(), m_tx.begin() + sent);
			else if (sent < 0 && errno != EAGAIN && errno != EINTR)
			{
				disconnect_peer();
				return 0;
			}
		}
		u8 peek;
		const ssize_t received = capacity ? recv(m_peer, input, capacity, 0) : recv(m_peer, &peek, 1, MSG_PEEK);
		if (received == 0 || (received < 0 && errno != EAGAIN && errno != EINTR))
			disconnect_peer();
		return capacity && received > 0 ? unsigned(received) : 0;
	}

private:
	void disconnect_peer()
	{
		if (m_peer >= 0)
			close(m_peer);
		m_peer = -1;
		m_tx.clear();
	}

	int m_listener = -1, m_peer = -1;
	bool m_wireless = false;
	std::vector<u8> m_tx;
};

struct State {
	std::mutex lock;
	Action action = Action::idle;
	int fd = -1, mounted_fd = -1, connector = -1, target = 0;
	bool present = false, ready = false;
	std::string document, mounted_path, label, result;
	std::atomic<int> leds{0};
};
inline State state;
inline link_pc_dock dock;
// Publish a complete touch sample together so a drag cannot mix coordinates from two events.
inline std::atomic<unsigned> pen{0};
inline std::atomic<unsigned> side_buttons{0};
inline std::atomic<bool> contrast_reset_requested{false};
inline bool contrast_reset_ack = false;
inline std::atomic<int> snapshot_request{0}, snapshot_result{0};

inline void stop()
{
	std::lock_guard lock(state.lock);
	dock.detach();
	if (state.fd >= 0) close(state.fd);
	if (state.mounted_fd >= 0) close(state.mounted_fd);
	state.mounted_fd = -1;
	state.fd = -1;
	state.action = Action::idle;
	state.ready = state.present = false;
	state.connector = -1;
	state.document.clear();
	state.label.clear();
	state.mounted_path.clear();
	state.result.clear();
	pen.store(0, std::memory_order_relaxed);
	side_buttons.store(0, std::memory_order_relaxed);
	contrast_reset_requested.store(false, std::memory_order_relaxed);
	contrast_reset_ack = false;
	snapshot_request.store(0);
	snapshot_result.store(0);
	state.leds.store(0, std::memory_order_relaxed);
}

inline void poll(device_slot_interface &slot, ioport_port &port, int lights)
{
	auto *card = slot.get_card_device();
	device_image_interface *image = nullptr;
	if (card) card->interface(image);
	std::lock_guard lock(state.lock);
	state.ready = image != nullptr;
	auto *field = port.field(3);
	if (state.action == Action::connector && field) {
		dock.detach();
		ioport_field::user_settings settings;
		field->get_user_settings(settings);
		settings.value = state.target;
		field->set_user_settings(settings);
		state.result = "配件已切换";
	} else if (state.action == Action::dock) {
		if (state.target < 0) {
			dock.detach();
			state.result = "已断开虚拟同步座";
		} else {
			state.result = dock.attach(state.target == 1) ? "已接入虚拟同步座" : "无法接入虚拟同步座";
		}
	} else if (state.action == Action::attach) {
		if (!image) state.result = "当前卡槽没有配置 SRAM 卡";
		else if (image->exists()) state.result = "请先拔出现有存储卡";
		else {
			const std::string path = "/proc/self/fd/" + std::to_string(state.fd);
			auto [error, detail] = image->load(path);
			if (error) state.result = "插卡失败：" + (detail.empty() ? error.message() : detail);
			else if (image->is_readonly()) {
				image->unload();
				state.result = "文件提供方只允许读取。请在系统文件管理器中将镜像复制到可写位置后重试。";
			} else {
				state.label = std::move(state.document);
				state.mounted_path = image->filename();
				state.mounted_fd = state.fd;
				state.fd = -1;
				state.result = "已插入 " + state.label;
			}
		}
		// Keep the procfs path valid for the lifetime of this mounted image.
		if (state.fd >= 0) close(state.fd);
		state.fd = -1;
	} else if (state.action == Action::eject) {
		if (image && image->exists()) {
			image->unload();
			state.result = "存储卡已拔出";
		} else {
			state.result = "PC 卡槽没有已插入的卡";
		}
	}
	state.action = Action::idle;
	if (field) state.connector = dock.attached() ? dock_connector : int(port.read() & 3);
	state.leds.store(lights | (dock.attached() ? docked_light : 0)
		| (contrast_reset_ack ? contrast_reset_light : 0), std::memory_order_relaxed);
	state.present = image && image->exists();
	if (state.mounted_fd >= 0 && (!state.present || state.mounted_path != image->filename())) {
		close(state.mounted_fd);
		state.mounted_fd = -1;
	}
	if (!state.present) {
		state.label.clear();
		state.mounted_path.clear();
	} else if (state.mounted_path != image->filename()) {
		state.label = image->basename();
		state.mounted_path = image->filename();
	}
}
} // namespace simon_case

extern "C" JNIEXPORT jint JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_lights(JNIEnv *, jclass)
{
	return simon_case::state.leds.load(std::memory_order_relaxed);
}

extern "C" JNIEXPORT jint JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_status(JNIEnv *, jclass)
{
	auto &s = simon_case::state;
	std::lock_guard lock(s.lock);
	return (s.ready ? 1 : 0) | (s.present ? 2 : 0) | (s.action != simon_case::Action::idle ? 4 : 0) |
		((s.connector + 1) << 3);
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_cardName(JNIEnv *env, jclass)
{
	auto &s = simon_case::state;
	std::lock_guard lock(s.lock);
	return env->NewStringUTF(s.label.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_insert(JNIEnv *env, jclass, jint fd, jstring name)
{
	auto &s = simon_case::state;
	std::lock_guard lock(s.lock);
	if (!s.ready || s.present || s.action != simon_case::Action::idle) {
		close(fd);
		return JNI_FALSE;
	}
	const char *text = env->GetStringUTFChars(name, nullptr);
	if (!text) { close(fd); return JNI_FALSE; }
	s.document = text;
	env->ReleaseStringUTFChars(name, text);
	s.result.clear();
	s.fd = fd;
	s.action = simon_case::Action::attach;
	return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_startupCard(JNIEnv *env, jclass, jint fd, jstring name)
{
	auto &s = simon_case::state;
	std::lock_guard lock(s.lock);
	s.mounted_fd = fd;
	s.mounted_path = "/proc/self/fd/" + std::to_string(fd);
	const char *label = env->GetStringUTFChars(name, nullptr);
	if (label) {
		s.label = label;
		env->ReleaseStringUTFChars(name, label);
	}
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_change(JNIEnv *, jclass, jint connector)
{
	auto &s = simon_case::state;
	std::lock_guard lock(s.lock);
	if (s.action != simon_case::Action::idle) return JNI_FALSE;
	if (connector == -1) {
		if (!s.present) return JNI_FALSE;
		s.action = simon_case::Action::eject;
	} else {
		if (s.connector < 0 || connector < 0 || connector > 2) return JNI_FALSE;
		s.action = simon_case::Action::connector;
		s.target = connector;
	}
	s.result.clear();
	return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_setSyncDock(JNIEnv *, jclass, jint mode)
{
	auto &s = simon_case::state;
	std::lock_guard lock(s.lock);
	if (mode < -1 || mode > 1 || s.connector < 0 || s.action != simon_case::Action::idle)
		return JNI_FALSE;
	s.result.clear();
	s.action = simon_case::Action::dock;
	s.target = mode;
	return JNI_TRUE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_interinit_simonulator_SimonCaseHardware_takeResult(JNIEnv *env, jclass)
{
	auto &s = simon_case::state;
	std::lock_guard lock(s.lock);
	if (s.result.empty()) return nullptr;
	jstring result = env->NewStringUTF(s.result.c_str());
	s.result.clear();
	return result;
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonActivity_setPen(JNIEnv *, jclass, jint x, jint y, jboolean down)
{
	simon_case::pen.store((unsigned(x) << 9) | (unsigned(y) << 1) | unsigned(down), std::memory_order_relaxed);
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonActivity_setSideButtons(JNIEnv *, jclass, jint buttons)
{
	simon_case::side_buttons.store(unsigned(buttons) & 6, std::memory_order_relaxed);
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonActivity_requestContrastReset(JNIEnv *, jclass)
{
	simon_case::contrast_reset_requested.store(true, std::memory_order_relaxed);
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonSnapshots_requestSnapshot(JNIEnv *, jclass, jint action)
{
	simon_case::snapshot_result.store(0);
	simon_case::snapshot_request.store(action);
}

extern "C" JNIEXPORT jint JNICALL
Java_org_interinit_simonulator_SimonSnapshots_snapshotResult(JNIEnv *, jclass)
{
	return simon_case::snapshot_result.exchange(0);
}
