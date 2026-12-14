// SPDX-License-Identifier: GPL-2.0-or-later

#include "screenrecorder.h"
#include <QWidget>
#include <algorithm>

ScreenRecorder::ScreenRecorder( QObject *parent ) : QObject( parent ) {
    timer.setTimerType( Qt::PreciseTimer );
    connect( &timer, &QTimer::timeout, this, &ScreenRecorder::grabFrame );
}


ScreenRecorder::~ScreenRecorder() { stop(); }


bool ScreenRecorder::start( QWidget *widget, const QString &fileName, int fps, int maxSeconds, int maxWidth ) {
    if ( recording || !widget )
        return false;
    source = widget;
    fps = std::clamp( fps, 1, 20 );
    delayMs = 1000 / fps;
    maxMs = qint64( maxSeconds ) * 1000;
    QSize size = widget->size();
    if ( size.width() > maxWidth )
        size = QSize( maxWidth, int( qint64( size.height() ) * maxWidth / size.width() ) );
    size = QSize( std::max( 16, size.width() & ~1 ), std::max( 16, size.height() & ~1 ) );
    frameSize = size;
    if ( !writer.open( fileName, size.width(), size.height() ) )
        return false;
    recording = true;
    elapsed.start();
    grabFrame(); // first frame immediately
    timer.start( delayMs );
    return true;
}


void ScreenRecorder::grabFrame() {
    if ( !recording )
        return;
    if ( !source ) { // widget was deleted
        stop();
        return;
    }
    QImage img = source->grab().toImage();
    if ( !writer.addFrame( img, delayMs ) ) {
        stop();
        return;
    }
    emit frameAdded( writer.frameCount(), writer.fileSize() );
    if ( maxMs > 0 && elapsed.elapsed() >= maxMs )
        stop();
}


void ScreenRecorder::stop() {
    if ( !recording )
        return;
    recording = false;
    timer.stop();
    const QString name = writer.fileName();
    const int frames = writer.frameCount();
    const bool ok = writer.close();
    emit finished( name, ok, frames );
}
