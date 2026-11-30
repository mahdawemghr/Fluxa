// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/gpu_test.h>
#include <fluxa/frame_stats.h>
#include <fluxa/live_state.h>

#ifdef FLUXA_HAVE_RIFE
#include <fluxa/frame_gen.h>
#include <fluxa/rife_interpolator.h>
#include <QCoreApplication>
#include <QDir>
#endif

#include <QMetaObject>
#include <QThread>

#include <algorithm>
#include <cmath>

namespace fluxa {

QVariantMap GenerationAdvice::toVariant() const
{
	QVariantMap m;
	m.insert(QStringLiteral("possible"), possible);
	m.insert(QStringLiteral("multiplier"), multiplier);
	m.insert(QStringLiteral("quality"), quality);
	m.insert(QStringLiteral("outFps"), outFps);
	m.insert(QStringLiteral("busyMs"), busyMs);
	m.insert(QStringLiteral("text"), text);
	return m;
}

// Same arithmetic as the generator's own start-up choice: stage B needs (N-1) pictures of AI time per
// real frame (plus a margin, because a real stream shares the GPU with decoding and drawing), and
// should use at most 80% of the frame time.
GenerationAdvice adviseGeneration(double ms_native, double ms720, double ms540, double stream_fps, double target_hz)
{
	GenerationAdvice a;
	if (ms_native <= 0.0 || stream_fps <= 0.0) {
		a.text = QObject::tr("The speed of this graphics card could not be measured.");
		return a;
	}
	if (ms720 <= 0.0)
		ms720 = ms_native * 0.5;
	if (ms540 <= 0.0)
		ms540 = ms_native * 0.3;
	const double interval_ms = 1000.0 / stream_fps;
	const double ms[3] = {ms_native, ms720, ms540};
	auto busy = [&](int n, int q) { return (n - 1) * ms[q] * 1.10 + 0.5; };
	auto fits = [&](int n, int q) { return busy(n, q) <= 0.80 * interval_ms; };

	// How many pictures per real frame would fill the screen (a little tolerance: 120 Hz -> 2x, 144 Hz -> 3x)
	int wanted = 2;
	if (target_hz > 0.0)
		wanted = std::clamp(static_cast<int>(std::ceil(target_hz / stream_fps - 0.25)), 2, 4);

	// The wanted multiplier at the best quality that fits; otherwise the next lower multiplier, and so on
	for (int n = wanted; n >= 2; --n) {
		for (int q = 0; q < 3; ++q) {
			if (fits(n, q)) {
				a.possible = true;
				a.multiplier = n;
				a.quality = q;
				a.outFps = stream_fps * n;
				a.busyMs = busy(n, q);
				static const char *const names[3] = {"Best", "Fast (720p)", "Turbo (540p)"};
				a.text = QObject::tr("Your graphics card can make %1 pictures per real frame at %2 quality: %3 fps from a %4 fps stream. It would use about %5% of the frame time.")
					.arg(n).arg(QLatin1String(names[q])).arg(static_cast<int>(std::round(a.outFps))).arg(static_cast<int>(std::round(stream_fps)))
					.arg(static_cast<int>(std::round(100.0 * a.busyMs / interval_ms)));
				if (n < wanted)
					a.text += QObject::tr(" That is less than the %1x your screen could use.").arg(wanted);
				return a;
			}
		}
	}
	a.text = QObject::tr("This graphics card is too slow to keep up with frame generation at this stream rate, even at 2x with the lowest quality. It is better left off.");
	return a;
}

// ---------- background runner ----------

GpuTest::GpuTest(QObject *parent)
	: QObject(parent)
{
}

bool GpuTest::available() const
{
#ifdef FLUXA_HAVE_RIFE
	return true;
#else
	return false;
#endif
}

void GpuTest::start(int width, int height, double stream_fps, double target_hz)
{
	if (running_)
		return;
	running_ = true;
	emit runningChanged();

	QThread *thread = QThread::create([this, width, height, stream_fps, target_hz]() {
		QVariantMap result;
#ifdef FLUXA_HAVE_RIFE
		const QString model_dir = QCoreApplication::applicationDirPath() + "/fluxa/models/rife-v4.6";
		RifeInterpolator rife;
		if (!QDir(model_dir).exists()) {
			result.insert(QStringLiteral("error"), QObject::tr("The AI model is missing: %1").arg(model_dir));
		} else if (!rife.init(model_dir.toStdWString())) {
			result.insert(QStringLiteral("error"), QObject::tr("No usable Vulkan graphics card was found."));
		} else {
			const int w = width > 0 ? width : 1920, h = height > 0 ? height : 1080;
			const FrameGen::Speed s = FrameGen::measureSpeed(rife, w, h);
			LiveState::get().setRifeBenchmark(s.native_ms, s.ms720, s.ms540); // the generator starts at what fits
			result.insert(QStringLiteral("msNative"), s.native_ms);
			result.insert(QStringLiteral("ms720"), s.ms720);
			result.insert(QStringLiteral("ms540"), s.ms540);
			result.insert(QStringLiteral("width"), w);
			result.insert(QStringLiteral("height"), h);
			result.insert(QStringLiteral("advice"), adviseGeneration(s.native_ms, s.ms720, s.ms540, stream_fps, target_hz).toVariant());
		}
#else
		Q_UNUSED(width) Q_UNUSED(height) Q_UNUSED(stream_fps) Q_UNUSED(target_hz)
		result.insert(QStringLiteral("error"), QObject::tr("This build does not include frame generation."));
#endif
		QMetaObject::invokeMethod(this, [this, result]() {
			result_ = result;
			has_result = true;
			running_ = false;
			qCInfo(fluxaLog).noquote() << "[fluxa] graphics card test:" << (result.contains("error") ? result.value("error").toString()
				: QString("%1 ms native, %2 ms at 720p, %3 ms at 540p").arg(result.value("msNative").toDouble(), 0, 'f', 1)
					.arg(result.value("ms720").toDouble(), 0, 'f', 1).arg(result.value("ms540").toDouble(), 0, 'f', 1));
			emit resultChanged();
			emit runningChanged();
		}, Qt::QueuedConnection);
	});
	connect(thread, &QThread::finished, thread, &QObject::deleteLater);
	thread->start();
}

} // namespace fluxa
