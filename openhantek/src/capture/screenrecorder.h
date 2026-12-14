// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once
#include "gifwriter.h"
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QWidget;

/// \brief Records a widget (the scope screen) into an animated GIF file.
class ScreenRecorder : public QObject {
    Q_OBJECT

  public:
    explicit ScreenRecorder( QObject *parent = nullptr );
    ~ScreenRecorder() override;

    /// \param source widget to record, \param fileName GIF file, \param fps frames per second (1..20)
    /// \param maxSeconds automatic stop (0 = no limit), \param maxWidth wider widgets are scaled down
    bool start( QWidget *source, const QString &fileName, int fps = 8, int maxSeconds = 120, int maxWidth = 1000 );
    void stop();
    bool isRecording() const { return recording; }
    int frameCount() const { return writer.frameCount(); }

  signals:
    void frameAdded( int frames, qint64 bytes );
    /// Recording ended, \param fileName the GIF, \param ok false on write error, \param frames number of frames
    void finished( const QString &fileName, bool ok, int frames );

  private:
    void grabFrame();

    GifWriter writer;
    QTimer timer;
    QPointer< QWidget > source;
    QElapsedTimer elapsed;
    QSize frameSize;
    int delayMs = 125;
    qint64 maxMs = 0;
    bool recording = false;
};
