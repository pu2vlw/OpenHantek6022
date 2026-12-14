// SPDX-License-Identifier: GPL-2.0-or-later

#include "eventcapture.h"
#include "dsosettings.h"
#include "post/ppresult.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QWidget>
#include <cmath>

void EventCaptureSettings::load() {
    QSettings s;
    s.beginGroup( "eventCapture" );
    channel = s.value( "channel", channel ).toInt();
    measurement = Measurement( s.value( "measurement", int( measurement ) ).toInt() );
    condition = Condition( s.value( "condition", int( condition ) ).toInt() );
    limitLow = s.value( "limitLow", limitLow ).toDouble();
    limitHigh = s.value( "limitHigh", limitHigh ).toDouble();
    minIntervalSec = s.value( "minIntervalSec", minIntervalSec ).toInt();
    maxCaptures = s.value( "maxCaptures", maxCaptures ).toInt();
    savePng = s.value( "savePng", savePng ).toBool();
    saveCsv = s.value( "saveCsv", saveCsv ).toBool();
    folder = s.value( "folder", EventCapture::defaultFolder() ).toString();
    s.endGroup();
}


void EventCaptureSettings::save() const {
    QSettings s;
    s.beginGroup( "eventCapture" );
    s.setValue( "channel", channel );
    s.setValue( "measurement", int( measurement ) );
    s.setValue( "condition", int( condition ) );
    s.setValue( "limitLow", limitLow );
    s.setValue( "limitHigh", limitHigh );
    s.setValue( "minIntervalSec", minIntervalSec );
    s.setValue( "maxCaptures", maxCaptures );
    s.setValue( "savePng", savePng );
    s.setValue( "saveCsv", saveCsv );
    s.setValue( "folder", folder );
    s.endGroup();
}


EventCapture::EventCapture( DsoSettings *dsoSettingsPtr, QWidget *screen, QObject *parent )
    : QObject( parent ), dsoSettings( dsoSettingsPtr ), screenSource( screen ) {
    settings.load();
    settings.enabled = false; // never start armed
}


QString EventCapture::defaultFolder() {
    QString base = QStandardPaths::writableLocation( QStandardPaths::DocumentsLocation );
    if ( base.isEmpty() )
        base = QDir::homePath();
    return QDir( base ).absoluteFilePath( "OpenHantek captures" );
}


bool EventCapture::conditionMet( const EventCaptureSettings &s, double v ) {
    const double lo = std::min( s.limitLow, s.limitHigh ), hi = std::max( s.limitLow, s.limitHigh );
    switch ( s.condition ) {
    case EventCaptureSettings::EVERY_SWEEP:
        return true;
    case EventCaptureSettings::ABOVE:
        return v > s.limitLow;
    case EventCaptureSettings::BELOW:
        return v < s.limitLow;
    case EventCaptureSettings::OUTSIDE:
        return v < lo || v > hi;
    case EventCaptureSettings::INSIDE:
        return v >= lo && v <= hi;
    }
    return false;
}


void EventCapture::setEnabled( bool enable ) {
    if ( settings.enabled == enable )
        return;
    settings.enabled = enable;
    if ( enable ) {
        captures = 0;
        lastCapture = QDateTime();
    }
    emit enabledChanged( enable );
}


void EventCapture::process( const std::shared_ptr< PPresult > &data ) {
    if ( !settings.enabled || !data )
        return;
    if ( captures >= settings.maxCaptures ) {
        setEnabled( false ); // limit reached
        return;
    }
    const QDateTime now = QDateTime::currentDateTime();
    if ( lastCapture.isValid() && lastCapture.secsTo( now ) < settings.minIntervalSec )
        return;

    bool hit = settings.condition == EventCaptureSettings::EVERY_SWEEP;
    for ( ChannelID ch = 0; !hit && ch < data->channelCount(); ++ch ) {
        if ( settings.channel >= 0 && int( ch ) != settings.channel )
            continue;
        if ( ch < dsoSettings->scope.voltage.size() && !dsoSettings->scope.voltage[ ch ].used )
            continue;
        const DataChannel *dc = data->data( ch );
        if ( !dc || dc->voltage.samples.empty() )
            continue;
        double value = 0.0;
        switch ( settings.measurement ) {
        case EventCaptureSettings::VPP:
            value = dc->vmax - dc->vmin;
            break;
        case EventCaptureSettings::VMAX:
            value = dc->vmax;
            break;
        case EventCaptureSettings::VMIN:
            value = dc->vmin;
            break;
        case EventCaptureSettings::RMS:
            value = dc->rms;
            break;
        case EventCaptureSettings::FREQUENCY:
            value = dc->frequency;
            break;
        }
        if ( std::isfinite( value ) && conditionMet( settings, value ) )
            hit = true;
    }
    if ( !hit )
        return;

    QDir dir( settings.folder );
    if ( !dir.mkpath( "." ) ) {
        emit error( tr( "Cannot create folder\n%1" ).arg( settings.folder ) );
        setEnabled( false );
        return;
    }
    lastCapture = now;
    ++captures;
    const QString base = dir.absoluteFilePath( now.toString( "yyyyMMdd_hhmmss_zzz" ) );
    if ( settings.saveCsv && !saveCsv( base + ".csv", data ) ) {
        emit error( tr( "Write error\n%1" ).arg( base + ".csv" ) );
        setEnabled( false );
        return;
    }
    if ( settings.savePng && screenSource ) {
        // let the widget paint this sweep first
        QTimer::singleShot( 40, this, [ this, base ]() {
            if ( screenSource && !screenSource->grab().save( base + ".png" ) )
                emit error( tr( "Write error\n%1" ).arg( base + ".png" ) );
        } );
    }
    emit captured( base, captures );
    if ( captures >= settings.maxCaptures )
        setEnabled( false );
}


bool EventCapture::saveCsv( const QString &fileName, const std::shared_ptr< PPresult > &data ) {
    QFile file( fileName );
    if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
        return false;
    QTextStream out( &file );
    out.setLocale( QLocale::c() );
    std::vector< ChannelID > channels;
    size_t rows = 0;
    double interval = 0.0;
    out << "\"t / s\"";
    for ( ChannelID ch = 0; ch < data->channelCount(); ++ch ) {
        const DataChannel *dc = data->data( ch );
        if ( !dc || dc->voltage.samples.empty() )
            continue;
        channels.push_back( ch );
        rows = std::max( rows, dc->voltage.samples.size() );
        if ( interval == 0.0 )
            interval = dc->voltage.interval;
        const QString name = ch < dsoSettings->scope.voltage.size() ? dsoSettings->scope.voltage[ ch ].name : QString();
        out << ",\"" << ( name.isEmpty() ? tr( "CH%1" ).arg( ch + 1 ) : name ) << " / V\"";
    }
    out << "\n";
    for ( size_t row = 0; row < rows; ++row ) {
        out << QString::number( double( row ) * interval, 'g', 9 );
        for ( ChannelID ch : channels ) {
            const auto &s = data->data( ch )->voltage.samples;
            out << ",";
            if ( row < s.size() )
                out << QString::number( s[ row ], 'g', 9 );
        }
        out << "\n";
    }
    out.flush();
    return file.error() == QFileDevice::NoError;
}


// ------------------------------------------------------------------------------------------------

EventCaptureDialog::EventCaptureDialog( EventCapture *c, int channelCount, QWidget *parent ) : QDialog( parent ), capture( c ) {
    setWindowTitle( tr( "Event capture" ) );
    auto *form = new QFormLayout( this );
    const EventCaptureSettings &s = capture->settings;

    form->addRow( new QLabel( tr( "Saves the waveform (CSV) and the screen (PNG) automatically\n"
                                  "when a new sweep meets the condition. Capturing stops at the limit." ) ) );

    channelBox = new QComboBox;
    channelBox->addItem( tr( "Any channel" ), -1 );
    for ( int ch = 0; ch < channelCount; ++ch )
        channelBox->addItem( tr( "CH%1" ).arg( ch + 1 ), ch );
    channelBox->setCurrentIndex( std::max( 0, channelBox->findData( s.channel ) ) );
    form->addRow( tr( "Channel" ), channelBox );

    measurementBox = new QComboBox;
    measurementBox->addItem( tr( "Peak-peak (V)" ), EventCaptureSettings::VPP );
    measurementBox->addItem( tr( "Maximum (V)" ), EventCaptureSettings::VMAX );
    measurementBox->addItem( tr( "Minimum (V)" ), EventCaptureSettings::VMIN );
    measurementBox->addItem( tr( "RMS (V)" ), EventCaptureSettings::RMS );
    measurementBox->addItem( tr( "Frequency (Hz)" ), EventCaptureSettings::FREQUENCY );
    measurementBox->setCurrentIndex( std::max( 0, measurementBox->findData( int( s.measurement ) ) ) );
    form->addRow( tr( "Measurement" ), measurementBox );

    conditionBox = new QComboBox;
    conditionBox->addItem( tr( "is above the first limit" ), EventCaptureSettings::ABOVE );
    conditionBox->addItem( tr( "is below the first limit" ), EventCaptureSettings::BELOW );
    conditionBox->addItem( tr( "is outside the two limits" ), EventCaptureSettings::OUTSIDE );
    conditionBox->addItem( tr( "is inside the two limits" ), EventCaptureSettings::INSIDE );
    conditionBox->addItem( tr( "every sweep (e.g. with trigger mode Normal)" ), EventCaptureSettings::EVERY_SWEEP );
    conditionBox->setCurrentIndex( std::max( 0, conditionBox->findData( int( s.condition ) ) ) );
    form->addRow( tr( "Capture when it" ), conditionBox );

    lowSpin = new QDoubleSpinBox;
    highSpin = new QDoubleSpinBox;
    for ( auto *spin : { lowSpin, highSpin } ) {
        spin->setRange( -1e9, 1e9 );
        spin->setDecimals( 4 );
    }
    lowSpin->setValue( s.limitLow );
    highSpin->setValue( s.limitHigh );
    form->addRow( tr( "First limit" ), lowSpin );
    form->addRow( tr( "Second limit" ), highSpin );

    intervalSpin = new QSpinBox;
    intervalSpin->setRange( 0, 86400 );
    intervalSpin->setSuffix( tr( " s" ) );
    intervalSpin->setValue( s.minIntervalSec );
    form->addRow( tr( "Minimum time between captures" ), intervalSpin );

    maxSpin = new QSpinBox;
    maxSpin->setRange( 1, 100000 );
    maxSpin->setValue( s.maxCaptures );
    form->addRow( tr( "Maximum number of captures" ), maxSpin );

    pngCheck = new QCheckBox( tr( "Screen (PNG)" ) );
    pngCheck->setChecked( s.savePng );
    csvCheck = new QCheckBox( tr( "Waveform (CSV)" ) );
    csvCheck->setChecked( s.saveCsv );
    auto *saveRow = new QHBoxLayout;
    saveRow->addWidget( pngCheck );
    saveRow->addWidget( csvCheck );
    form->addRow( tr( "Save" ), saveRow );

    folderEdit = new QLineEdit( s.folder );
    auto *browse = new QPushButton( tr( "Browse .." ) );
    connect( browse, &QPushButton::clicked, this, [ this ]() {
        const QString dir = QFileDialog::getExistingDirectory( this, tr( "Capture folder" ), folderEdit->text(),
                                                               QFileDialog::DontUseNativeDialog );
        if ( !dir.isEmpty() )
            folderEdit->setText( dir );
    } );
    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget( folderEdit );
    folderRow->addWidget( browse );
    form->addRow( tr( "Folder" ), folderRow );

    auto *buttons = new QDialogButtonBox( this );
    auto *startButton = buttons->addButton( capture->settings.enabled ? tr( "Apply" ) : tr( "Start capturing" ),
                                            QDialogButtonBox::AcceptRole );
    auto *stopButton = buttons->addButton( tr( "Stop capturing" ), QDialogButtonBox::DestructiveRole );
    buttons->addButton( QDialogButtonBox::Cancel );
    stopButton->setEnabled( capture->settings.enabled );
    connect( startButton, &QPushButton::clicked, this, [ this ]() {
        apply();
        capture->setEnabled( true );
        accept();
    } );
    connect( stopButton, &QPushButton::clicked, this, [ this ]() {
        capture->setEnabled( false );
        accept();
    } );
    connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );
    form->addRow( buttons );

    connect( conditionBox, &QComboBox::currentIndexChanged, this, &EventCaptureDialog::updateEnabledStates );
    updateEnabledStates();
}


void EventCaptureDialog::updateEnabledStates() {
    const int cond = conditionBox->currentData().toInt();
    lowSpin->setEnabled( cond != EventCaptureSettings::EVERY_SWEEP );
    highSpin->setEnabled( cond == EventCaptureSettings::OUTSIDE || cond == EventCaptureSettings::INSIDE );
    measurementBox->setEnabled( cond != EventCaptureSettings::EVERY_SWEEP );
    channelBox->setEnabled( cond != EventCaptureSettings::EVERY_SWEEP );
}


void EventCaptureDialog::apply() {
    EventCaptureSettings &s = capture->settings;
    s.channel = channelBox->currentData().toInt();
    s.measurement = EventCaptureSettings::Measurement( measurementBox->currentData().toInt() );
    s.condition = EventCaptureSettings::Condition( conditionBox->currentData().toInt() );
    s.limitLow = lowSpin->value();
    s.limitHigh = highSpin->value();
    s.minIntervalSec = intervalSpin->value();
    s.maxCaptures = maxSpin->value();
    s.savePng = pngCheck->isChecked();
    s.saveCsv = csvCheck->isChecked();
    if ( !s.savePng && !s.saveCsv )
        s.saveCsv = true;
    s.folder = folderEdit->text().isEmpty() ? EventCapture::defaultFolder() : folderEdit->text();
    s.save();
}
