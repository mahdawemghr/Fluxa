// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/network_test.h>
#include <fluxa/frame_stats.h>

#include <QMetaObject>
#include <QThread>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#endif

namespace fluxa {

namespace {

constexpr int kProbes = 20;               // small pings for latency, jitter and loss
constexpr int kProbeIntervalMs = 100;
constexpr int kCapacityRounds = 8;        // small and large pings each, for the speed estimate
constexpr int kSmallPayload = 1024;       // bytes
constexpr int kLargePayload = 32768;      // bytes (the system splits it into packets)
constexpr double kMinResolvableMs = 0.4;  // a smaller small/large difference cannot be told from noise

double clampDouble(double v, double lo, double hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

} // namespace

// ---------- results as QML-friendly maps ----------

QVariantMap NetworkReport::toVariant() const
{
	QVariantMap m;
	m.insert(QStringLiteral("ok"), ok);
	m.insert(QStringLiteral("error"), error);
	m.insert(QStringLiteral("adapterName"), adapterName);
	m.insert(QStringLiteral("wireless"), wireless);
	m.insert(QStringLiteral("linkMbps"), linkMbps);
	m.insert(QStringLiteral("sent"), sent);
	m.insert(QStringLiteral("received"), received);
	m.insert(QStringLiteral("lossPercent"), lossPercent);
	m.insert(QStringLiteral("avgMs"), avgMs);
	m.insert(QStringLiteral("minMs"), minMs);
	m.insert(QStringLiteral("maxMs"), maxMs);
	m.insert(QStringLiteral("jitterMs"), jitterMs);
	m.insert(QStringLiteral("reliable"), reliable);
	m.insert(QStringLiteral("capacityKnown"), capacityKnown);
	m.insert(QStringLiteral("capacityMbps"), capacityMbps);
	return m;
}

QVariantMap Recommendation::toVariant() const
{
	QVariantMap m;
	m.insert(QStringLiteral("resolution"), resolution);
	m.insert(QStringLiteral("fps"), fps);
	m.insert(QStringLiteral("bitrateMbps"), bitrateMbps);
	m.insert(QStringLiteral("reason"), reason);
	return m;
}

// ---------- the recommendation ----------

// Picks a resolution, frame rate and bitrate for a local stream.
//  1. "usable" speed: the slower of this PC's link and the estimated path, times a safety factor
//     (cable 70%, Wi-Fi 50%, because Wi-Fi speeds are rarely reached).
//  2. Steps from usable speed to quality (the bitrates stay well under the usable speed, so a stream
//     does not fill the line and a busy network does not stall it).
//  3. A lossy or jittery connection drops one resolution step and 30% of the bitrate.
Recommendation recommend(const NetworkReport &r)
{
	Recommendation rec;
	if (!r.ok) {
		rec.reason = r.error;
		return rec;
	}

	double speed = r.linkMbps > 0.0 ? r.linkMbps : 1000.0;
	if (r.capacityKnown && r.capacityMbps > 0.0)
		speed = (std::min)(speed, r.capacityMbps);
	const double usable = speed * (r.wireless ? 0.5 : 0.7);

	double bitrate;
	if (usable >= 30.0) {
		rec.resolution = 4; rec.fps = 60; bitrate = clampDouble(usable * 0.4, 15.0, 50.0);
	} else if (usable >= 15.0) {
		rec.resolution = 4; rec.fps = 60; bitrate = clampDouble(usable * 0.45, 10.0, 20.0);
	} else if (usable >= 8.0) {
		rec.resolution = 3; rec.fps = 60; bitrate = clampDouble(usable * 0.5, 6.0, 12.0);
	} else if (usable >= 4.0) {
		rec.resolution = 2; rec.fps = 30; bitrate = clampDouble(usable * 0.5, 3.0, 6.0);
	} else {
		rec.resolution = 1; rec.fps = 30; bitrate = 2.0;
	}

	// When the console answered slowly or unevenly, its own speed could not be measured. Stay moderate:
	// a console behind a slow port or a busy Wi-Fi would otherwise be asked for far too much.
	if (!r.reliable)
		bitrate = (std::min)(bitrate, 30.0);

	const bool unstable = r.lossPercent > 2.0 || r.jitterMs > 20.0;
	if (unstable) {
		rec.resolution = (std::max)(2, rec.resolution - 1);
		bitrate *= 0.7;
	}
	rec.bitrateMbps = static_cast<int>(clampDouble(std::round(bitrate), 2.0, 100.0));

	static const char *const names[] = {"", "360p", "540p", "720p", "1080p"};
	QString why;
	if (!r.reliable) {
		why = QObject::tr("Cautious guess: %1 at %2 fps and %3 Mbps. The console answered slowly and unevenly (it is probably in rest mode), so its own speed could not be measured. Wake it up and test again for an exact result.")
			.arg(QLatin1String(names[rec.resolution])).arg(rec.fps).arg(rec.bitrateMbps);
	} else {
		why = QObject::tr("About %1 Mbps usable on this connection").arg(static_cast<int>(std::round(usable)));
		if (unstable)
			why += QObject::tr(", but it drops packets or varies a lot, so one step lower to stay smooth");
		why += QObject::tr(": %1 at %2 fps and %3 Mbps.").arg(QLatin1String(names[rec.resolution])).arg(rec.fps).arg(rec.bitrateMbps);
	}
	rec.reason = why;
	return rec;
}

// ---------- the measurement (Windows) ----------

#ifdef Q_OS_WIN

namespace {

struct Pinger
{
	HANDLE handle = INVALID_HANDLE_VALUE;
	IPAddr destination = 0;

	~Pinger()
	{
		if (handle != INVALID_HANDLE_VALUE)
			IcmpCloseHandle(handle);
	}

	// Sends one echo request with `payload` bytes; returns the round trip in ms, or a negative value if there was no answer
	double ping(int payload, DWORD timeout_ms = 1000)
	{
		std::vector<char> data(static_cast<size_t>(payload), 'f');
		std::vector<char> reply(sizeof(ICMP_ECHO_REPLY) + static_cast<size_t>(payload) + 64);
		const auto t0 = std::chrono::steady_clock::now();
		const DWORD n = IcmpSendEcho(handle, destination, data.data(), static_cast<WORD>(payload), nullptr,
			reply.data(), static_cast<DWORD>(reply.size()), timeout_ms);
		const auto t1 = std::chrono::steady_clock::now();
		if (n == 0)
			return -1.0;
		const auto *echo = reinterpret_cast<const ICMP_ECHO_REPLY *>(reply.data());
		if (echo->Status != IP_SUCCESS)
			return -1.0;
		return std::chrono::duration<double, std::milli>(t1 - t0).count();
	}
};

bool resolveIPv4(const QString &address, IPAddr &out)
{
	const QByteArray utf8 = address.toUtf8();
	in_addr a{};
	if (inet_pton(AF_INET, utf8.constData(), &a) == 1) {
		out = a.S_un.S_addr;
		return true;
	}
	addrinfo hints{};
	hints.ai_family = AF_INET;
	addrinfo *result = nullptr;
	if (getaddrinfo(utf8.constData(), nullptr, &hints, &result) != 0 || !result)
		return false;
	out = reinterpret_cast<sockaddr_in *>(result->ai_addr)->sin_addr.S_un.S_addr;
	freeaddrinfo(result);
	return true;
}

// Which connection of this PC reaches `destination`, and how fast is it
void fillLinkInfo(IPAddr destination, NetworkReport &report)
{
	DWORD if_index = 0;
	if (GetBestInterface(destination, &if_index) != NO_ERROR)
		return;
	ULONG size = 16 * 1024;
	std::vector<char> buffer(size);
	auto *adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
	ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, adapters, &size);
	if (rc == ERROR_BUFFER_OVERFLOW) {
		buffer.resize(size);
		adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
		rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, adapters, &size);
	}
	if (rc != NO_ERROR)
		return;
	for (const IP_ADAPTER_ADDRESSES *a = adapters; a; a = a->Next) {
		if (a->IfIndex != if_index)
			continue;
		report.adapterName = QString::fromWCharArray(a->FriendlyName);
		report.wireless = a->IfType == IF_TYPE_IEEE80211;
		const ULONG64 speed = (std::min)(a->TransmitLinkSpeed, a->ReceiveLinkSpeed);
		if (speed != 0 && speed != static_cast<ULONG64>(-1))
			report.linkMbps = static_cast<double>(speed) / 1e6;
		return;
	}
}

} // namespace

NetworkReport measureNetwork(const QString &address, const ProgressFn &progress)
{
	NetworkReport report;

	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
		report.error = QObject::tr("The network system could not be started.");
		return report;
	}
	struct WsaCleanup { ~WsaCleanup() { WSACleanup(); } } cleanup;

	Pinger pinger;
	if (!resolveIPv4(address, pinger.destination)) {
		report.error = QObject::tr("Could not find \"%1\" on the network.").arg(address);
		return report;
	}
	pinger.handle = IcmpCreateFile();
	if (pinger.handle == INVALID_HANDLE_VALUE) {
		report.error = QObject::tr("The network test could not be started.");
		return report;
	}

	fillLinkInfo(pinger.destination, report);

	const int total_steps = kProbes + 2 * kCapacityRounds;
	int done = 0;
	auto step = [&]() {
		++done;
		if (progress)
			progress(done, total_steps);
	};

	// 1. latency, jitter and loss
	std::vector<double> rtts;
	for (int i = 0; i < kProbes; ++i) {
		++report.sent;
		const double rtt = pinger.ping(32);
		if (rtt >= 0.0) {
			++report.received;
			rtts.push_back(rtt);
		}
		step();
		if (i + 1 < kProbes)
			QThread::msleep(kProbeIntervalMs);
	}
	if (rtts.empty()) {
		report.error = QObject::tr("The console did not answer. Wake it up (or put it in rest mode with its network on) and try again.");
		return report;
	}
	report.lossPercent = 100.0 * (report.sent - report.received) / report.sent;
	double sum = 0.0;
	report.minMs = rtts.front();
	report.maxMs = rtts.front();
	for (double v : rtts) {
		sum += v;
		report.minMs = (std::min)(report.minMs, v);
		report.maxMs = (std::max)(report.maxMs, v);
	}
	report.avgMs = sum / static_cast<double>(rtts.size());
	double jitter_sum = 0.0;
	for (size_t i = 1; i < rtts.size(); ++i)
		jitter_sum += std::fabs(rtts[i] - rtts[i - 1]);
	report.jitterMs = rtts.size() > 1 ? jitter_sum / static_cast<double>(rtts.size() - 1) : 0.0;

	report.reliable = report.avgMs <= 15.0 && (report.maxMs - report.minMs) <= 25.0;

	// 2. speed estimate: a bigger ping takes longer by the time the extra bytes need on the slowest link,
	// both ways. The fastest of several tries removes most queueing noise.
	auto fastest = [&](int payload) {
		double best = -1.0;
		for (int i = 0; i < kCapacityRounds; ++i) {
			const double rtt = pinger.ping(payload);
			if (rtt >= 0.0 && (best < 0.0 || rtt < best))
				best = rtt;
			step();
		}
		return best;
	};
	// Only worth doing when the console answers quickly and evenly; otherwise skip (saves the slow pings)
	double small_ms = -1.0, large_ms = -1.0;
	if (report.reliable) {
		small_ms = fastest(kSmallPayload);
		large_ms = fastest(kLargePayload);
	} else {
		done = total_steps;
		if (progress)
			progress(done, total_steps);
	}
	// With a slow, uneven console the small/large difference is lost in the noise: do not guess
	if (report.reliable && small_ms > 0.0 && large_ms > 0.0) {
		const double diff_ms = large_ms - small_ms;
		if (diff_ms >= kMinResolvableMs) {
			const double extra_bits = 2.0 * (kLargePayload - kSmallPayload) * 8.0;   // two ways
			report.capacityMbps = extra_bits / (diff_ms * 1000.0);                    // bits per millisecond * 1000 / 1e6
			report.capacityKnown = true;
		}
	}

	report.ok = true;
	return report;
}

#else // not Windows yet

NetworkReport measureNetwork(const QString &, const ProgressFn &)
{
	NetworkReport report;
	report.error = QObject::tr("The network test is available on Windows for now.");
	return report;
}

#endif

// ---------- background runner for QML ----------

NetworkTest::NetworkTest(QObject *parent)
	: QObject(parent)
{
}

void NetworkTest::start(const QString &address)
{
	if (running_)
		return;
	running_ = true;
	progress_ = 0.0;
	address_ = address;
	emit runningChanged();
	emit progressChanged();

	QThread *thread = QThread::create([this, address]() {
		const NetworkReport report = measureNetwork(address, [this](int done, int total) {
			const double p = total > 0 ? static_cast<double>(done) / total : 0.0;
			QMetaObject::invokeMethod(this, [this, p]() {
				progress_ = p;
				emit progressChanged();
			}, Qt::QueuedConnection);
		});
		QMetaObject::invokeMethod(this, [this, report]() {
			report_ = report;
			recommendation_ = recommend(report);
			has_result = true;
			running_ = false;
			progress_ = 1.0;
			qCInfo(fluxaLog).noquote() << QString("[fluxa] network test %1: %2")
				.arg(address_, report.ok ? QString("loss %1%, avg %2 ms, jitter %3 ms, link %4 Mbps, path %5")
					.arg(report.lossPercent, 0, 'f', 1).arg(report.avgMs, 0, 'f', 2).arg(report.jitterMs, 0, 'f', 2)
					.arg(report.linkMbps, 0, 'f', 0).arg(report.capacityKnown ? QString::number(report.capacityMbps, 'f', 0) + " Mbps" : QString("too fast to measure"))
					: report.error);
			emit resultChanged();
			emit runningChanged();
			emit progressChanged();
		}, Qt::QueuedConnection);
	});
	connect(thread, &QThread::finished, thread, &QObject::deleteLater);
	thread->start();
}

} // namespace fluxa
