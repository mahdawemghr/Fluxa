// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/qml_bridge.h>
#include <fluxa/live_state.h>
#include <fluxa/frame_stats.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtGlobal>

namespace fluxa {

namespace {

constexpr int kSettingsVersion = 1;

QString presetOrDefault(const QString &value)
{
	static const QStringList known = {QStringLiteral("performance"), QStringLiteral("balanced"), QStringLiteral("quality"), QStringLiteral("custom")};
	return known.contains(value) ? value : QStringLiteral("balanced");
}

} // namespace

QmlBridge::QmlBridge(QObject *parent)
	: QObject(parent)
	, network_test(new NetworkTest(this))
{
	load();

	// Apply the saved values to the parts that run outside QML
	LiveState &live = LiveState::get();
	live.setSharpening(sharpening_);
	live.setSceneCutThreshold(scene_cut_threshold);
	// FLUXA_FRAMEGEN=2x (set in the environment) wins over the saved start-up choice
	if (qEnvironmentVariable("FLUXA_FRAMEGEN").isEmpty())
		live.setFrameGenRequested(start_with_frame_gen);

	last_requested = frameGenRequested();
	last_mode = frameGenMode();
	timer.setInterval(500);
	connect(&timer, &QTimer::timeout, this, &QmlBridge::poll);
	timer.start();

	// Several quick changes (a slider drag) become a single write
	save_timer.setSingleShot(true);
	save_timer.setInterval(400);
	connect(&save_timer, &QTimer::timeout, this, &QmlBridge::save);
}

QmlBridge::~QmlBridge()
{
	if (save_timer.isActive()) {
		save_timer.stop();
		save();
	}
}

// ---------- live values ----------

bool QmlBridge::frameGenAvailable() const
{
#ifdef FLUXA_HAVE_RIFE
	return true;
#else
	return false;
#endif
}

bool QmlBridge::frameGenRequested() const
{
	return LiveState::get().frameGenRequested();
}

void QmlBridge::setFrameGenRequested(bool on)
{
	LiveState::get().setFrameGenRequested(on);
	poll(); // tell QML right away instead of at the next tick
}

int QmlBridge::frameGenMode() const
{
	return static_cast<int>(LiveState::get().mode());
}

double QmlBridge::fpsIn() const
{
	return LiveState::get().fpsIn();
}

double QmlBridge::fpsOut() const
{
	return LiveState::get().fpsOut();
}

void QmlBridge::poll()
{
	const bool requested = frameGenRequested();
	if (requested != last_requested) {
		last_requested = requested;
		emit frameGenRequestedChanged();
	}
	const int mode = frameGenMode();
	if (mode != last_mode) {
		last_mode = mode;
		emit frameGenModeChanged();
	}
	const double in = fpsIn(), out = fpsOut();
	if (in != last_fps_in || out != last_fps_out) {
		last_fps_in = in;
		last_fps_out = out;
		emit fpsChanged();
	}
}

// ---------- saved settings ----------

void QmlBridge::setPreset(const QString &preset)
{
	const QString value = presetOrDefault(preset);
	if (value == preset_)
		return;
	preset_ = value;
	emit presetChanged();
	scheduleSave();
}

void QmlBridge::setStartWithFrameGen(bool on)
{
	if (on == start_with_frame_gen)
		return;
	start_with_frame_gen = on;
	emit startWithFrameGenChanged();
	scheduleSave();
}

void QmlBridge::setSharpening(double value)
{
	value = qBound(0.0, value, 1.0);
	if (qFuzzyCompare(value + 1.0, sharpening_ + 1.0))
		return;
	sharpening_ = value;
	LiveState::get().setSharpening(value);
	emit sharpeningChanged();
	scheduleSave();
}

void QmlBridge::setSceneCutThreshold(double value)
{
	value = qBound(0.1, value, 0.9);
	if (qFuzzyCompare(value, scene_cut_threshold))
		return;
	scene_cut_threshold = value;
	LiveState::get().setSceneCutThreshold(value);
	emit sceneCutThresholdChanged();
	scheduleSave();
}

void QmlBridge::setGpuCheckDone(bool done)
{
	if (done == gpu_check_done)
		return;
	gpu_check_done = done;
	emit gpuCheckDoneChanged();
	scheduleSave();
}

// ---------- profiles ----------

QVariantList QmlBridge::profiles() const
{
	return profiles_json.toVariantList();
}

bool QmlBridge::hasProfile(const QString &title_id) const
{
	for (const QJsonValue &v : profiles_json)
		if (v.toObject().value(QStringLiteral("titleId")).toString() == title_id)
			return true;
	return false;
}

void QmlBridge::saveProfile(const QString &title_id, const QString &name)
{
	if (title_id.isEmpty())
		return;
	QJsonObject profile;
	profile.insert(QStringLiteral("titleId"), title_id);
	profile.insert(QStringLiteral("name"), name.isEmpty() ? title_id : name);
	profile.insert(QStringLiteral("preset"), preset_);
	profile.insert(QStringLiteral("frameGen"), frameGenRequested());
	profile.insert(QStringLiteral("sharpening"), sharpening_);

	bool replaced = false;
	for (int i = 0; i < profiles_json.size(); ++i) {
		if (profiles_json.at(i).toObject().value(QStringLiteral("titleId")).toString() == title_id) {
			profiles_json.replace(i, profile);
			replaced = true;
			break;
		}
	}
	if (!replaced)
		profiles_json.append(profile);
	qCInfo(fluxaLog).noquote() << "[fluxa] saved profile for" << title_id;
	emit profilesChanged();
	scheduleSave();
}

void QmlBridge::deleteProfile(const QString &title_id)
{
	for (int i = 0; i < profiles_json.size(); ++i) {
		if (profiles_json.at(i).toObject().value(QStringLiteral("titleId")).toString() == title_id) {
			profiles_json.removeAt(i);
			emit profilesChanged();
			scheduleSave();
			return;
		}
	}
}

void QmlBridge::setCurrentGame(const QString &title_id, const QString &name)
{
	if (title_id == current_title_id && name == current_game_name)
		return;
	current_title_id = title_id;
	current_game_name = name;
	emit currentGameChanged();
}

QVariantMap QmlBridge::applyProfileFor(const QString &title_id)
{
	for (const QJsonValue &v : profiles_json) {
		const QJsonObject o = v.toObject();
		if (o.value(QStringLiteral("titleId")).toString() != title_id)
			continue;
		setPreset(o.value(QStringLiteral("preset")).toString());
		setSharpening(o.value(QStringLiteral("sharpening")).toDouble());
		setFrameGenRequested(o.value(QStringLiteral("frameGen")).toBool());
		qCInfo(fluxaLog).noquote() << "[fluxa] applied the profile of" << title_id;
		return o.toVariantMap();
	}
	return {};
}

// ---------- file ----------

QString QmlBridge::settingsFilePath() const
{
	const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
	return base + QStringLiteral("/Fluxa/settings.json");
}

void QmlBridge::load()
{
	QFile file(settingsFilePath());
	if (!file.open(QIODevice::ReadOnly))
		return; // first start: defaults
	QJsonParseError error;
	const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
	if (error.error != QJsonParseError::NoError || !doc.isObject()) {
		qCWarning(fluxaLog).noquote() << "[fluxa] settings file is not valid JSON, using defaults:" << error.errorString();
		return;
	}
	const QJsonObject o = doc.object();
	preset_ = presetOrDefault(o.value(QStringLiteral("preset")).toString());
	start_with_frame_gen = o.value(QStringLiteral("startWithFrameGen")).toBool(false);
	sharpening_ = qBound(0.0, o.value(QStringLiteral("sharpening")).toDouble(0.0), 1.0);
	scene_cut_threshold = qBound(0.1, o.value(QStringLiteral("sceneCutThreshold")).toDouble(0.45), 0.9);
	gpu_check_done = o.value(QStringLiteral("gpuCheckDone")).toBool(false);
	profiles_json = o.value(QStringLiteral("profiles")).toArray();
}

void QmlBridge::scheduleSave()
{
	save_timer.start();
}

void QmlBridge::save()
{
	QJsonObject o;
	o.insert(QStringLiteral("version"), kSettingsVersion);
	o.insert(QStringLiteral("preset"), preset_);
	o.insert(QStringLiteral("startWithFrameGen"), start_with_frame_gen);
	o.insert(QStringLiteral("sharpening"), sharpening_);
	o.insert(QStringLiteral("sceneCutThreshold"), scene_cut_threshold);
	o.insert(QStringLiteral("gpuCheckDone"), gpu_check_done);
	o.insert(QStringLiteral("profiles"), profiles_json);

	const QString path = settingsFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path); // writes to a temp file and renames, so a crash never leaves half a file
	if (!file.open(QIODevice::WriteOnly)) {
		qCWarning(fluxaLog).noquote() << "[fluxa] cannot write settings:" << path;
		return;
	}
	file.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
	if (!file.commit())
		qCWarning(fluxaLog).noquote() << "[fluxa] could not save settings:" << path;
}

} // namespace fluxa


