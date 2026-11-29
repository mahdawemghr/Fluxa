// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: what the QML screens can see and change. Registered as the QML singleton `Fluxa`
// (import org.streetpea.chiaking).
//
// - Live values (frame generation on/off, mode, fps) come from LiveState, which has no signals of
//   its own, so a short timer notices changes (including the Ctrl+G hotkey) and tells QML.
// - Fluxa's own settings and the per-game profiles are kept in a local JSON file:
//   <config folder>/Fluxa/settings.json  (written a moment after every change).

#pragma once

#include <fluxa/network_test.h>

#include <QJsonArray>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace fluxa {

class QmlBridge : public QObject
{
	Q_OBJECT
	// ---- live ----
	// False if this build has no frame generation (ncnn was not available at build time)
	Q_PROPERTY(bool frameGenAvailable READ frameGenAvailable CONSTANT)
	// What the user asked for; writing it turns frame generation on or off live
	Q_PROPERTY(bool frameGenRequested READ frameGenRequested WRITE setFrameGenRequested NOTIFY frameGenRequestedChanged)
	// 0 = off, 1 = active, 2 = paused (too slow), 3 = unavailable (see FrameGenMode)
	Q_PROPERTY(int frameGenMode READ frameGenMode NOTIFY frameGenModeChanged)
	Q_PROPERTY(double fpsIn READ fpsIn NOTIFY fpsChanged)
	Q_PROPERTY(double fpsOut READ fpsOut NOTIFY fpsChanged)

	// ---- saved settings ----
	// "performance", "balanced", "quality" or "custom" (the picture settings were changed by hand)
	Q_PROPERTY(QString preset READ preset WRITE setPreset NOTIFY presetChanged)
	// Turn frame generation on automatically when a stream starts
	Q_PROPERTY(bool startWithFrameGen READ startWithFrameGen WRITE setStartWithFrameGen NOTIFY startWithFrameGenChanged)
	// 0..1, applied by the renderer for every frame
	Q_PROPERTY(double sharpening READ sharpening WRITE setSharpening NOTIFY sharpeningChanged)
	// 0.1..0.9, how different two frames must be to count as a scene cut
	Q_PROPERTY(double sceneCutThreshold READ sceneCutThreshold WRITE setSceneCutThreshold NOTIFY sceneCutThresholdChanged)
	// The first-launch GPU check has been shown
	Q_PROPERTY(bool gpuCheckDone READ gpuCheckDone WRITE setGpuCheckDone NOTIFY gpuCheckDoneChanged)
	// Per-game profiles: list of {titleId, name, preset, frameGen, sharpening}
	Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
	// The network test (M7): start(address), then read running / progress / report / recommendation
	Q_PROPERTY(QObject *network READ network CONSTANT)
	// The game the current / next stream is for (set from the Home screen before connecting)
	Q_PROPERTY(QString currentTitleId READ currentTitleId NOTIFY currentGameChanged)
	Q_PROPERTY(QString currentGameName READ currentGameName NOTIFY currentGameChanged)

public:
	explicit QmlBridge(QObject *parent = nullptr);
	~QmlBridge() override;

	bool frameGenAvailable() const;
	bool frameGenRequested() const;
	void setFrameGenRequested(bool on);
	int frameGenMode() const;
	double fpsIn() const;
	double fpsOut() const;

	QString preset() const { return preset_; }
	void setPreset(const QString &preset);
	bool startWithFrameGen() const { return start_with_frame_gen; }
	void setStartWithFrameGen(bool on);
	double sharpening() const { return sharpening_; }
	void setSharpening(double value);
	double sceneCutThreshold() const { return scene_cut_threshold; }
	void setSceneCutThreshold(double value);
	bool gpuCheckDone() const { return gpu_check_done; }
	void setGpuCheckDone(bool done);
	QVariantList profiles() const;
	QObject *network() const { return network_test; }

	// Saves the current preset / frame generation / sharpening as the profile of a game
	Q_INVOKABLE void saveProfile(const QString &title_id, const QString &name);
	Q_INVOKABLE void deleteProfile(const QString &title_id);
	// If the game has a profile: applies its frame generation and sharpening and returns it
	// ({} if there is none). The caller applies the preset's Chiaki video preset.
	Q_INVOKABLE QVariantMap applyProfileFor(const QString &title_id);
	Q_INVOKABLE bool hasProfile(const QString &title_id) const;
	Q_INVOKABLE void setCurrentGame(const QString &title_id, const QString &name);
	QString currentTitleId() const { return current_title_id; }
	QString currentGameName() const { return current_game_name; }

	// Where the settings file lives (for the About / help text)
	Q_INVOKABLE QString settingsFilePath() const;

signals:
	void frameGenRequestedChanged();
	void frameGenModeChanged();
	void fpsChanged();
	void presetChanged();
	void startWithFrameGenChanged();
	void sharpeningChanged();
	void sceneCutThresholdChanged();
	void gpuCheckDoneChanged();
	void profilesChanged();
	void currentGameChanged();

private:
	void poll();
	void load();
	void save();
	void scheduleSave();

	QTimer timer;
	QTimer save_timer;
	bool last_requested = false;
	int last_mode = 0;
	double last_fps_in = 0.0;
	double last_fps_out = 0.0;

	QString preset_ = QStringLiteral("balanced");
	bool start_with_frame_gen = false;
	double sharpening_ = 0.0;
	double scene_cut_threshold = 0.45;
	bool gpu_check_done = false;
	QJsonArray profiles_json;
	NetworkTest *network_test = nullptr;
	QString current_title_id;
	QString current_game_name;
};

} // namespace fluxa


