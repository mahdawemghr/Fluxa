// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: what the QML screens can see and change. Registered as the QML singleton `Fluxa`
// (import org.streetpea.chiaking).
//
// - Live values (frame generation on/off, what it is doing, fps, load) come from LiveState, which has
//   no signals of its own, so a short timer notices changes (including the Ctrl+G hotkey) and tells QML.
// - Fluxa's own settings and the per-game profiles are kept in a local JSON file:
//   <config folder>/Fluxa/settings.json  (written a moment after every change).
// - The list of screens and the choice of screen for the window.

#pragma once

#include <fluxa/gpu_test.h>
#include <fluxa/network_test.h>

#include <QJsonArray>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class QScreen;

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
	// What frame generation is really doing now (it may have stepped down from the request):
	// pictures per real frame, the generation height (0 = the stream's own size) and the share of the
	// frame time it uses
	Q_PROPERTY(int effectiveMultiplier READ effectiveMultiplier NOTIFY generationChanged)
	Q_PROPERTY(int effectiveScale READ effectiveScale NOTIFY generationChanged)
	Q_PROPERTY(int loadPercent READ loadPercent NOTIFY generationChanged)

	// ---- saved settings ----
	// "performance", "balanced", "quality" or "custom" (the picture settings were changed by hand)
	Q_PROPERTY(QString preset READ preset WRITE setPreset NOTIFY presetChanged)
	// How many pictures per real frame: 0 = Auto (fills the screen's refresh rate), 2, 3 or 4
	Q_PROPERTY(int frameGenMultiplier READ frameGenMultiplier WRITE setFrameGenMultiplier NOTIFY frameGenMultiplierChanged)
	// Best quality allowed for the in-between pictures: 0 = Best, 1 = Fast (720p), 2 = Turbo (540p)
	Q_PROPERTY(int frameGenQuality READ frameGenQuality WRITE setFrameGenQuality NOTIFY frameGenQualityChanged)
	// Turn frame generation on automatically when a stream starts
	Q_PROPERTY(bool startWithFrameGen READ startWithFrameGen WRITE setStartWithFrameGen NOTIFY startWithFrameGenChanged)
	// 0..1, applied by the renderer for every frame
	Q_PROPERTY(double sharpening READ sharpening WRITE setSharpening NOTIFY sharpeningChanged)
	// 0.1..0.9, how different two frames must be to count as a scene cut
	Q_PROPERTY(double sceneCutThreshold READ sceneCutThreshold WRITE setSceneCutThreshold NOTIFY sceneCutThresholdChanged)
	// The first-launch GPU check has been shown
	Q_PROPERTY(bool gpuCheckDone READ gpuCheckDone WRITE setGpuCheckDone NOTIFY gpuCheckDoneChanged)
	// Per-game profiles: list of {titleId, name, preset, frameGen, multiplier, quality, sharpening}
	Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
	// The network test (M7): start(address), then read running / progress / report / recommendation
	Q_PROPERTY(QObject *network READ network CONSTANT)
	// The graphics card test: start(width, height, streamFps, targetHz), then read running / result
	Q_PROPERTY(QObject *gpuTest READ gpuTest CONSTANT)
	// The game the current / next stream is for (set from the Home screen before connecting)
	Q_PROPERTY(QString currentTitleId READ currentTitleId NOTIFY currentGameChanged)
	Q_PROPERTY(QString currentGameName READ currentGameName NOTIFY currentGameChanged)

	// ---- screens ----
	// All screens: list of {name, label, width, height, refreshRate, primary, current}
	Q_PROPERTY(QVariantList screens READ screens NOTIFY screensChanged)
	// The screen the window should be on; empty = wherever it is. Applying it is up to the window (QML).
	Q_PROPERTY(QString preferredScreen READ preferredScreen WRITE setPreferredScreen NOTIFY preferredScreenChanged)
	// Refresh rate (Hz) of the chosen screen, or of the one the window is on; what "Auto" fills
	Q_PROPERTY(int refreshRate READ refreshRate NOTIFY screensChanged)

public:
	explicit QmlBridge(QObject *parent = nullptr);
	~QmlBridge() override;

	bool frameGenAvailable() const;
	bool frameGenRequested() const;
	void setFrameGenRequested(bool on);
	int frameGenMode() const;
	double fpsIn() const;
	double fpsOut() const;
	int effectiveMultiplier() const;
	int effectiveScale() const;
	int loadPercent() const;

	QString preset() const { return preset_; }
	void setPreset(const QString &preset);
	int frameGenMultiplier() const;
	void setFrameGenMultiplier(int multiplier);
	int frameGenQuality() const;
	void setFrameGenQuality(int quality);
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
	QObject *gpuTest() const { return gpu_test; }

	QVariantList screens() const;
	QString preferredScreen() const { return preferred_screen; }
	void setPreferredScreen(const QString &name);
	int refreshRate() const;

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
	// Looks at the screens again (they change when a monitor is plugged in or out)
	Q_INVOKABLE void refreshScreens();

signals:
	void frameGenRequestedChanged();
	void frameGenModeChanged();
	void fpsChanged();
	void generationChanged();
	void presetChanged();
	void frameGenMultiplierChanged();
	void frameGenQualityChanged();
	void startWithFrameGenChanged();
	void sharpeningChanged();
	void sceneCutThresholdChanged();
	void gpuCheckDoneChanged();
	void profilesChanged();
	void currentGameChanged();
	void screensChanged();
	void preferredScreenChanged();

private:
	void poll();
	void load();
	void save();
	void scheduleSave();
	QScreen *activeScreen() const;

	QTimer timer;
	QTimer save_timer;
	bool last_requested = false;
	int last_mode = 0;
	double last_fps_in = 0.0;
	double last_fps_out = 0.0;
	int last_multiplier = 1;
	int last_scale = 0;
	int last_load = 0;
	int last_refresh = 0;

	QString preset_ = QStringLiteral("balanced");
	bool start_with_frame_gen = false;
	double sharpening_ = 0.0;
	double scene_cut_threshold = 0.45;
	bool gpu_check_done = false;
	QString preferred_screen;
	QJsonArray profiles_json;
	NetworkTest *network_test = nullptr;
	GpuTest *gpu_test = nullptr;
	QString current_title_id;
	QString current_game_name;
};

} // namespace fluxa
