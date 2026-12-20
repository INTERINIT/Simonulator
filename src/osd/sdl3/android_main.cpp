#ifdef __ANDROID__

#include <atomic>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <jni.h>
#include <mutex>
#include <string>
#include <thread>
#include <SDL3/SDL_audio.h>

extern "C" int SDL_main(int argc, char *argv[]);

// Android delivers battery broadcasts on the UI thread. Simon's PMU reads
// the last reported low-battery state on the emulation thread.
static std::atomic_bool simon_battery_low{false};
static std::atomic_int simon_battery_override{-1};
static std::atomic_int simon_menu_action{0};
static std::atomic_bool simon_menu_open{false};
static std::atomic_bool simon_sleep_requested{false};
static int simon_boot_id = -1;
static std::mutex simon_notice_lock;
static std::deque<std::string> simon_notices;

extern "C" void simon_android_toast(const char *message)
{
	std::lock_guard lock(simon_notice_lock);
	if (simon_notices.size() == 16)
		simon_notices.pop_front();
	simon_notices.emplace_back(message);
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_interinit_simonulator_SimonActivity_pollNotice(JNIEnv *env, jclass)
{
	std::string message;
	{
		std::lock_guard lock(simon_notice_lock);
		if (simon_notices.empty())
			return nullptr;
		message = std::move(simon_notices.front());
		simon_notices.pop_front();
	}
	return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonSession_setBootId(JNIEnv *, jclass, jint id)
{
	simon_boot_id = id; // getArguments runs on SDLThread before MAME starts.
	std::lock_guard lock(simon_notice_lock);
	simon_notices.clear();
}

extern "C" int simon_android_boot_id() { return simon_boot_id; }
extern "C" bool simon_android_take_sleep_request()
{
	return simon_sleep_requested.exchange(false, std::memory_order_relaxed);
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonActivity_requestAppAction(JNIEnv *, jclass, jint action)
{
	simon_menu_action.store(action, std::memory_order_relaxed);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_interinit_simonulator_SimonActivity_mameMenuActive(JNIEnv *, jclass)
{
	return simon_menu_open.load(std::memory_order_relaxed);
}

// The UI thread enqueues the action. Only the emulation thread changes the
// MAME menu stack or schedules shutdown and NVRAM saving.
extern "C" int simon_android_ui_action(bool menu_open)
{
	simon_menu_open.store(menu_open, std::memory_order_relaxed);
	const int action = simon_menu_action.exchange(0, std::memory_order_relaxed);
	if (action == 2 || action == 3)
		simon_sleep_requested.store(true, std::memory_order_relaxed);
	return action;
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonActivity_setHostBatteryLow(JNIEnv *, jclass, jboolean low)
{
	simon_battery_low.store(low == JNI_TRUE, std::memory_order_relaxed);
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonActivity_setBatteryOverride(JNIEnv *, jclass, jint value)
{
	simon_battery_override.store(value, std::memory_order_relaxed);
}

extern "C" bool simon_android_battery_low()
{
	const int override = simon_battery_override.load(std::memory_order_relaxed);
	return override < 0 ? simon_battery_low.load(std::memory_order_relaxed) : override != 0;
}

namespace {

// Match the 10 ms voice frame. Two frames cover the capture callback's
// scheduling jitter, while a separate cap limits recovery from a host stall.
constexpr size_t packet_samples = 80;
constexpr size_t startup_samples = 2 * packet_samples;
constexpr size_t maximum_samples = 4 * packet_samples;
using packet = std::array<int16_t, packet_samples>;

class handset_microphone
{
public:
	void permit(bool permitted)
	{
		std::lock_guard lock(m_mutex);
		m_permitted = permitted;
		if (!permitted) m_samples.clear();
		m_changed.notify_one();
	}

	int16_t sample(bool requested)
	{
		// The emulator is the only caller of sample(). The Android UI thread
		// updates permission and the recording thread supplies whole packets.
		if (requested != m_last_request) {
			std::lock_guard lock(m_mutex);
			m_requested = m_last_request = requested;
			m_position = packet_samples;
			m_started = false;
			m_samples.clear();
			if (requested && !m_thread.joinable())
				m_thread = std::thread(&handset_microphone::record, this);
			m_changed.notify_one();
		}
		if (!requested) return 0;
		if (m_position == packet_samples) {
			std::lock_guard lock(m_mutex);
			m_started = m_samples.size() >= (m_started ? packet_samples : startup_samples);
			if (!m_started) return 0;
			std::copy_n(m_samples.begin(), packet_samples, m_packet.begin());
			m_samples.erase(m_samples.begin(), m_samples.begin() + packet_samples);
			m_position = 0;
		}
		return m_packet[m_position++];
	}

	void stop()
	{
		{
			std::lock_guard lock(m_mutex);
			m_stopping = true;
			m_changed.notify_one();
		}
		if (m_thread.joinable()) m_thread.join();
		std::lock_guard lock(m_mutex);
		m_samples.clear();
		m_requested = m_last_request = m_stopping = false;
		m_position = packet_samples;
		m_started = false;
	}

private:
	void record()
	{
		using namespace std::chrono_literals;
		const SDL_AudioSpec format{SDL_AUDIO_S16, 1, 8000};
		packet captured;
		std::unique_lock lock(m_mutex);
		auto inactive = [this] { return m_stopping || !m_requested || !m_permitted; };
		while (!m_stopping) {
			m_changed.wait(lock, [this] { return m_stopping || (m_requested && m_permitted); });
			if (m_stopping) break;
			lock.unlock();
			// SDL converts the device's native rate and format to the bearer
			// format. Android can temporarily refuse an occupied microphone.
			SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &format, nullptr, nullptr);
			if (stream && !SDL_ResumeAudioStreamDevice(stream)) {
				SDL_DestroyAudioStream(stream);
				stream = nullptr;
			}
			lock.lock();
			if (!stream) {
				m_changed.wait_for(lock, 1s, inactive);
				continue;
			}
			int bytes = 0;
			float previous_input = 0.0F;
			float high_pass = 0.0F;
			float peak = 0.0F;
			while (!inactive()) {
				lock.unlock();
				bytes = SDL_GetAudioStreamData(stream, captured.data(), sizeof(captured));
				// Reject DC and rumble below about 110 Hz before raising quiet
				// speech. A fast peak detector and slow release keep loud
				// speech within the bearer range without lookahead.
				const size_t count = bytes > 0 ? size_t(bytes) / sizeof(int16_t) : 0;
				for (size_t i = 0; i < count; ++i) {
					const float input = captured[i];
					high_pass = 0.918F * (high_pass + input - previous_input);
					previous_input = input;
					peak = std::max(std::abs(high_pass), peak * 0.999F);
					const float gain = 24000.0F / std::max(1000.0F, peak);
					captured[i] = int16_t(std::lround(high_pass * gain));
				}
				lock.lock();
				if (bytes < 0 || inactive()) break;
				m_samples.insert(m_samples.end(), captured.begin(), captured.begin() + count);
				if (m_samples.size() > maximum_samples)
					m_samples.erase(m_samples.begin(), m_samples.end() - maximum_samples);
				if (bytes < int(sizeof(captured))) m_changed.wait_for(lock, 2ms, inactive);
			}
			lock.unlock();
			SDL_DestroyAudioStream(stream);
			lock.lock();
			if (bytes < 0) m_changed.wait_for(lock, 1s, inactive);
		}
	}

	std::mutex m_mutex;
	std::condition_variable m_changed;
	std::thread m_thread;
	std::deque<int16_t> m_samples;
	bool m_permitted = false, m_requested = false, m_stopping = false;
	packet m_packet{};
	size_t m_position = packet_samples;
	bool m_last_request = false;
	bool m_started = false;
};

handset_microphone microphone;
}

extern "C" JNIEXPORT void JNICALL
Java_org_interinit_simonulator_SimonActivity_setHostRecordingAllowed(JNIEnv *, jclass, jboolean allowed)
{
	microphone.permit(allowed == JNI_TRUE);
}

extern "C" int16_t simon_android_microphone_sample(bool active) { return microphone.sample(active); }
extern "C" void simon_android_close_microphone() { microphone.stop(); }

// Using this in main library to prevent linker removing SDL_main
int dummy_main(int argc, char** argv)
{
	return SDL_main(argc, argv);
}

#endif /* __ANDROID__ */
