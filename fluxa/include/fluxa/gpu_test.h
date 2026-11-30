// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: "Test my graphics card". Measures how long this GPU needs to make one in-between picture
// (at the stream's size, at 720p and at 540p) and advises the best frame-generation setting for a
// stream rate and a screen refresh rate. Takes about a second. The result is also stored in LiveState,
// so the frame generator starts at a step that fits.

#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

namespace fluxa {

struct GenerationAdvice
{
	bool possible = false;      // false: this GPU cannot keep up even at 2x / Turbo
	int multiplier = 2;         // 2, 3 or 4
	int quality = 0;            // 0 = Best, 1 = Fast (720p), 2 = Turbo (540p)
	double outFps = 0.0;        // the rate this gives
	double busyMs = 0.0;        // estimated time per real frame of the busiest stage
	QString text;               // one or two sentences for the user

	QVariantMap toVariant() const;
};

// Pure function: the best setting that should fit, from the measured times (milliseconds per generated
// picture) and the stream and screen rates. Goal: fill `targetHz` (or 2x the stream rate if unknown) with
// the best picture quality that still leaves headroom.
GenerationAdvice adviseGeneration(double ms_native, double ms720, double ms540, double stream_fps, double target_hz);

// The same in the background, for QML
class GpuTest : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool available READ available CONSTANT)                    // this build has frame generation
	Q_PROPERTY(bool running READ running NOTIFY runningChanged)
	Q_PROPERTY(bool hasResult READ hasResult NOTIFY resultChanged)
	Q_PROPERTY(QVariantMap result READ result NOTIFY resultChanged)        // msNative, ms720, ms540, advice{...} or error

public:
	explicit GpuTest(QObject *parent = nullptr);

	bool available() const;
	bool running() const { return running_; }
	bool hasResult() const { return has_result; }
	QVariantMap result() const { return result_; }

	// Measures at width x height (the stream's size), then advises for stream_fps and target_hz
	Q_INVOKABLE void start(int width, int height, double stream_fps, double target_hz);

signals:
	void runningChanged();
	void resultChanged();

private:
	bool running_ = false;
	bool has_result = false;
	QVariantMap result_;
};

} // namespace fluxa
