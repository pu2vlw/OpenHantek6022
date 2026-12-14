// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once
#include "post/ppresult.h"
#include <QElapsedTimer>
#include <QLineEdit>
#include <QList>
#include <QPointer>
#include <QMainWindow>
#include <memory>

#include "scopesettings.h"
#include "usb/devicereconnectionsupervisor.h"

class QShortcut;
class ScreenRecorder;
class EventCapture;
class SpectrumGenerator;
class HantekDsoControl;
class DsoSettings;
class ExporterRegistry;
class DsoWidget;
class HorizontalDock;
class TriggerDock;
class SpectrumDock;
class VoltageDock;
class QAction;

namespace Ui {
class MainWindow;
}

/// \brief The main window of the application.
/// The main window contains the classic oszilloscope-screen and the gui
/// elements used to control the oszilloscope.
class MainWindow : public QMainWindow {
    Q_OBJECT

  public:
    explicit MainWindow( HantekDsoControl *dsoControl, DsoSettings *dsoSettings, ExporterRegistry *exporterRegistry,
                         QWidget *parent = nullptr );
    ~MainWindow() override;
    QElapsedTimer elapsedTime;

  public slots:
    void showNewData( std::shared_ptr< PPresult > newData );
    void exporterStatusChanged( const QString &exporterName, const QString &status );
    void exporterProgressChanged();
    void deviceConnectionStateChanged( DeviceConnectionState state, const QString &message );

  protected:
    void closeEvent( QCloseEvent *event ) override;
    void changeEvent( QEvent *event ) override;

  private:
    Ui::MainWindow *ui;
    QIcon iconPause;
    QIcon iconPlay;
    QLineEdit *commandEdit = nullptr;
    QString lastSaveAsDir = "";

    // Central widgets
    DsoWidget *dsoWidget;

    // Settings used for the whole program
    DsoSettings *dsoSettings;
    ExporterRegistry *exporterRegistry;

    // Taking screenshots
    enum screenshotType_t { SCREENSHOT, HARDCOPY, PRINTER };
    screenshotType_t screenshotType;
    void screenShot( screenshotType_t screenshotType = SCREENSHOT, bool autoSave = false );

    bool openDocument( QString docName );
    void setDeviceCommandUiEnabled( bool enabled );

    // Fullscreen: show only the scope screen, hide menu, toolbars, docks and status bar
    void setFullscreen( bool enable );
    void saveWindowLayout(); ///< store window geometry and dock state (the windowed ones while in fullscreen)
    bool fullscreenWasMaximized = false;
    QByteArray geometryBeforeFullscreen;
    QByteArray stateBeforeFullscreen;
    QList< QPointer< QWidget > > hiddenByFullscreen;
    QShortcut *escapeShortcut = nullptr;

    // Screen recording (GIF) and automatic capture on events
    ScreenRecorder *recorder = nullptr;
    EventCapture *eventCapture = nullptr;
    QAction *recordAction = nullptr;
    QString baseWindowTitle;
    int hwChannels = 2;
    void setupCaptureFeatures();
    void updateWindowTitle();

    QList< QWidget * > deviceCommandWidgets;
    QList< QAction * > deviceCommandActions;

  signals:
    void settingsLoaded( DsoSettingsScope *scope, const Dso::ControlSpecification *spec );
};
