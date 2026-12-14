// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once
#include <QDateTime>
#include <QDialog>
#include <QObject>
#include <QPointer>
#include <memory>

class DsoSettings;
class PPresult;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;
class QWidget;

/// \brief Settings for the automatic capture, stored with QSettings.
struct EventCaptureSettings {
    enum Measurement { VPP, VMAX, VMIN, RMS, FREQUENCY };
    enum Condition { EVERY_SWEEP, ABOVE, BELOW, OUTSIDE, INSIDE };

    bool enabled = false;
    int channel = -1; ///< -1 = any channel
    Measurement measurement = VPP;
    Condition condition = ABOVE;
    double limitLow = 1.0;  ///< V or Hz
    double limitHigh = 2.0; ///< V or Hz (only for OUTSIDE/INSIDE)
    int minIntervalSec = 5; ///< minimum time between two captures
    int maxCaptures = 100;  ///< stop after that many captures per session
    bool savePng = true;
    bool saveCsv = true;
    QString folder;

    void load();
    void save() const;
};

/// \brief Watches the measurements of every new sweep and saves the waveform (CSV) and
/// the screen (PNG) when the configured condition is met, so unattended measurements are possible.
class EventCapture : public QObject {
    Q_OBJECT

  public:
    EventCapture( DsoSettings *dsoSettings, QWidget *screenSource, QObject *parent = nullptr );

    EventCaptureSettings settings;
    /// Call for every new sweep (GUI thread).
    void process( const std::shared_ptr< PPresult > &data );
    /// Arm/disarm, the counter is reset when armed.
    void setEnabled( bool enable );
    int captureCount() const { return captures; }

    /// \return true if the condition is met by the given value
    static bool conditionMet( const EventCaptureSettings &s, double value );
    static QString defaultFolder();

  signals:
    void enabledChanged( bool enabled );
    /// A capture was saved, \param baseName path without extension, \param count number of captures so far
    void captured( const QString &baseName, int count );
    void error( const QString &message );

  private:
    bool saveCsv( const QString &fileName, const std::shared_ptr< PPresult > &data );

    DsoSettings *dsoSettings;
    QPointer< QWidget > screenSource;
    QDateTime lastCapture;
    int captures = 0;
};


/// \brief Dialog to configure and arm the automatic capture.
class EventCaptureDialog : public QDialog {
    Q_OBJECT

  public:
    EventCaptureDialog( EventCapture *capture, int channelCount, QWidget *parent = nullptr );

  private:
    void updateEnabledStates();
    void apply();

    EventCapture *capture;
    QComboBox *channelBox, *measurementBox, *conditionBox;
    QDoubleSpinBox *lowSpin, *highSpin;
    QSpinBox *intervalSpin, *maxSpin;
    QCheckBox *pngCheck, *csvCheck;
    QLineEdit *folderEdit;
};
