// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa M7: a quick network test between this PC and the console, and a stream-quality
// recommendation based on it. No stream is needed.
//
// What it measures (about 4 seconds):
//   - which connection of this PC reaches the console (Wi-Fi or cable) and its link speed
//   - latency, jitter and packet loss, from 20 small ping probes
//   - an ESTIMATE of the speed of the whole path, from the difference between small and large pings:
//     the console's own network port is often the limit (a PS5 on a 100 Mbps cable), and this PC's
//     faster network card cannot show that
//
// Windows first (the other systems follow with M11). The ping probes use the system's ICMP API.
// The console must be awake or in rest mode with its network on; a console that is off does not answer.

#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>

namespace fluxa {

struct NetworkReport
{
	bool ok = false;
	QString error;                // set when ok is false

	QString adapterName;          // the connection of this PC that reaches the console
	bool wireless = false;
	double linkMbps = 0.0;        // link speed of that connection (0 = unknown)

	int sent = 0;
	int received = 0;
	double lossPercent = 0.0;
	double avgMs = 0.0;
	double minMs = 0.0;
	double maxMs = 0.0;
	double jitterMs = 0.0;        // average change between neighbouring answers
	// False when the console answered slowly or very unevenly (usually: it is in rest mode, or the
	// network is busy). The numbers are then rough and the speed estimate is skipped.
	bool reliable = true;

	bool capacityKnown = false;   // false when the path is too fast to measure this way
	double capacityMbps = 0.0;    // estimated speed of the whole path

	QVariantMap toVariant() const;
};

struct Recommendation
{
	int resolution = 3;           // Chiaki-ng setting: 1 = 360p, 2 = 540p, 3 = 720p, 4 = 1080p
	int fps = 60;                 // 30 or 60
	int bitrateMbps = 10;         // 2..100 (Chiaki-ng's slider range)
	QString reason;               // one sentence for the user

	QVariantMap toVariant() const;
};

// Turns a report into settings for a stream over the local network. Pure function, no I/O.
Recommendation recommend(const NetworkReport &report);

using ProgressFn = std::function<void(int done, int total)>;

// Runs the whole test and blocks for about 4 seconds. `address` is an IPv4 address or a host name.
NetworkReport measureNetwork(const QString &address, const ProgressFn &progress = {});

// The same, in the background, for QML: start it, watch `running` / `progress`, read the result.
class NetworkTest : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool running READ running NOTIFY runningChanged)
	Q_PROPERTY(double progress READ progress NOTIFY progressChanged)       // 0..1
	Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
	Q_PROPERTY(QVariantMap report READ report NOTIFY resultChanged)
	Q_PROPERTY(QVariantMap recommendation READ recommendation NOTIFY resultChanged)
	Q_PROPERTY(QString address READ address NOTIFY resultChanged)          // what was tested

public:
	explicit NetworkTest(QObject *parent = nullptr);

	bool running() const { return running_; }
	double progress() const { return progress_; }
	bool hasResult() const { return has_result; }
	QVariantMap report() const { return report_.toVariant(); }
	QVariantMap recommendation() const { return recommendation_.toVariant(); }
	QString address() const { return address_; }

	// Starts a test of `address` (ignored while one is running)
	Q_INVOKABLE void start(const QString &address);

signals:
	void runningChanged();
	void progressChanged();
	void resultChanged();

private:
	bool running_ = false;
	double progress_ = 0.0;
	bool has_result = false;
	QString address_;
	NetworkReport report_;
	Recommendation recommendation_;
};

} // namespace fluxa
