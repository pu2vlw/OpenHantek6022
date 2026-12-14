// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once
#include <QFile>
#include <QImage>
#include <QString>
#include <cstdint>
#include <vector>

/// \brief Minimal streaming writer for animated GIF files (GIF89a, endless loop).
///
/// Frames are appended one by one, so no frames need to be kept in memory.
/// Only the part of a frame that differs from the previous one is stored,
/// each sub-image has its own palette that is built from the most frequent colors.
class GifWriter {
  public:
    ~GifWriter();
    /// Open the file and write the header. \return false on error.
    bool open( const QString &fileName, int width, int height );
    /// Append a frame. The image is converted/scaled to the size given in open(). \param delayMs display time in ms
    bool addFrame( const QImage &frame, int delayMs );
    /// Write the trailer and close the file.
    bool close();
    int frameCount() const { return frames; }
    qint64 fileSize() const { return file.size(); }
    QString fileName() const { return file.fileName(); }

  private:
    void writeSubImage( const QImage &rgb, int x, int y, int delayCs );
    static void lzwEncode( const std::vector< uint8_t > &indices, std::vector< uint8_t > &out );

    QFile file;
    int w = 0, h = 0;
    int frames = 0;
    QImage previous; ///< last frame as Format_RGB32
    bool failed = false;
};
