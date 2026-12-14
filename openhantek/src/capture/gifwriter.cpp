// SPDX-License-Identifier: GPL-2.0-or-later

#include "gifwriter.h"

#include <algorithm>
#include <array>
#include <unordered_map>

namespace {

void put16( QByteArray &b, int v ) {
    b.append( char( v & 0xff ) );
    b.append( char( ( v >> 8 ) & 0xff ) );
}

/// Collects variable width codes LSB first into bytes
struct BitPacker {
    std::vector< uint8_t > &out;
    uint32_t acc = 0;
    int bits = 0;
    explicit BitPacker( std::vector< uint8_t > &o ) : out( o ) {}
    void put( uint32_t code, int width ) {
        acc |= code << bits;
        bits += width;
        while ( bits >= 8 ) {
            out.push_back( uint8_t( acc & 0xff ) );
            acc >>= 8;
            bits -= 8;
        }
    }
    void flush() {
        if ( bits > 0 )
            out.push_back( uint8_t( acc & 0xff ) );
        acc = 0;
        bits = 0;
    }
};

inline int rgb15( QRgb c ) { return ( ( qRed( c ) >> 3 ) << 10 ) | ( ( qGreen( c ) >> 3 ) << 5 ) | ( qBlue( c ) >> 3 ); }

} // namespace


GifWriter::~GifWriter() { close(); }


bool GifWriter::open( const QString &fileName, int width, int height ) {
    close();
    w = std::max( 1, std::min( width, 65535 ) );
    h = std::max( 1, std::min( height, 65535 ) );
    frames = 0;
    failed = false;
    previous = QImage();
    file.setFileName( fileName );
    if ( !file.open( QIODevice::WriteOnly ) )
        return false;
    QByteArray hdr( "GIF89a", 6 );
    put16( hdr, w );
    put16( hdr, h );
    hdr.append( char( 0x00 ) ); // no global color table
    hdr.append( char( 0 ) );    // background
    hdr.append( char( 0 ) );    // aspect
    // endless loop (NETSCAPE2.0)
    hdr.append( QByteArray( "\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00", 19 ) );
    if ( file.write( hdr ) != hdr.size() ) {
        file.close();
        return false;
    }
    return true;
}


bool GifWriter::addFrame( const QImage &frame, int delayMs ) {
    if ( !file.isOpen() || failed || frame.isNull() )
        return false;
    QImage img = frame;
    if ( img.size() != QSize( w, h ) )
        img = img.scaled( w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation );
    img = img.convertToFormat( QImage::Format_RGB32 );

    int x0 = 0, y0 = 0, x1 = w - 1, y1 = h - 1;
    if ( !previous.isNull() ) { // find the bounding box of the changed pixels
        int minX = w, minY = h, maxX = -1, maxY = -1;
        for ( int y = 0; y < h; ++y ) {
            const QRgb *a = reinterpret_cast< const QRgb * >( img.constScanLine( y ) );
            const QRgb *b = reinterpret_cast< const QRgb * >( previous.constScanLine( y ) );
            if ( std::equal( a, a + w, b ) )
                continue;
            int first = 0, last = w - 1;
            while ( a[ first ] == b[ first ] )
                ++first;
            while ( a[ last ] == b[ last ] )
                --last;
            minX = std::min( minX, first );
            maxX = std::max( maxX, last );
            minY = std::min( minY, y );
            maxY = y;
        }
        if ( maxX < 0 ) { // identical frame: a single pixel keeps the timing
            minX = maxX = minY = maxY = 0;
        }
        x0 = minX;
        y0 = minY;
        x1 = maxX;
        y1 = maxY;
    }
    QImage sub = img.copy( x0, y0, x1 - x0 + 1, y1 - y0 + 1 );
    writeSubImage( sub, x0, y0, std::max( 2, ( delayMs + 5 ) / 10 ) );
    // The decoder now shows the quantized sub image. Keep the original as reference,
    // so small quantization errors do not accumulate in the changed-pixel detection.
    previous = img;
    ++frames;
    return !failed;
}


void GifWriter::writeSubImage( const QImage &rgb, int x, int y, int delayCs ) {
    const int sw = rgb.width(), sh = rgb.height();

    // --- palette: the 256 most frequent colors (15 bit), every other color maps to the nearest one
    std::vector< int > hist( 32768, 0 );
    for ( int j = 0; j < sh; ++j ) {
        const QRgb *p = reinterpret_cast< const QRgb * >( rgb.constScanLine( j ) );
        for ( int i = 0; i < sw; ++i )
            ++hist[ rgb15( p[ i ] ) ];
    }
    std::vector< int > used;
    for ( int c = 0; c < 32768; ++c )
        if ( hist[ c ] )
            used.push_back( c );
    std::sort( used.begin(), used.end(), [ &hist ]( int a, int b ) { return hist[ a ] > hist[ b ]; } );
    const int paletteSize = int( std::min< size_t >( 256, used.size() ) );
    std::array< std::array< uint8_t, 3 >, 256 > palette{};
    auto expand = []( int c5 ) { return uint8_t( ( c5 << 3 ) | ( c5 >> 2 ) ); };
    for ( int i = 0; i < paletteSize; ++i ) {
        palette[ i ] = { expand( ( used[ i ] >> 10 ) & 31 ), expand( ( used[ i ] >> 5 ) & 31 ), expand( used[ i ] & 31 ) };
    }
    std::vector< int16_t > lookup( 32768, -1 );
    for ( int i = 0; i < paletteSize; ++i )
        lookup[ used[ i ] ] = int16_t( i );
    for ( size_t k = paletteSize; k < used.size(); ++k ) { // nearest palette entry for the rare colors
        const int c = used[ k ];
        const int r = expand( ( c >> 10 ) & 31 ), g = expand( ( c >> 5 ) & 31 ), b = expand( c & 31 );
        int best = 0, bestDist = 1 << 30;
        for ( int i = 0; i < paletteSize; ++i ) {
            const int dr = r - palette[ i ][ 0 ], dg = g - palette[ i ][ 1 ], db = b - palette[ i ][ 2 ];
            const int d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
            if ( d < bestDist ) {
                bestDist = d;
                best = i;
            }
        }
        lookup[ c ] = int16_t( best );
    }
    std::vector< uint8_t > indices( size_t( sw ) * sh );
    for ( int j = 0; j < sh; ++j ) {
        const QRgb *p = reinterpret_cast< const QRgb * >( rgb.constScanLine( j ) );
        uint8_t *o = &indices[ size_t( j ) * sw ];
        for ( int i = 0; i < sw; ++i )
            o[ i ] = uint8_t( lookup[ rgb15( p[ i ] ) ] );
    }

    // --- graphic control extension + image descriptor + local color table
    QByteArray blk;
    blk.append( char( 0x21 ) );
    blk.append( char( 0xf9 ) );
    blk.append( char( 0x04 ) );
    blk.append( char( 0x04 ) ); // disposal 1 = leave in place, no transparency
    put16( blk, delayCs );
    blk.append( char( 0 ) ); // transparent index (unused)
    blk.append( char( 0 ) ); // block terminator
    blk.append( char( 0x2c ) );
    put16( blk, x );
    put16( blk, y );
    put16( blk, sw );
    put16( blk, sh );
    blk.append( char( 0x87 ) ); // local color table with 256 entries
    for ( int i = 0; i < 256; ++i ) {
        blk.append( char( palette[ i ][ 0 ] ) );
        blk.append( char( palette[ i ][ 1 ] ) );
        blk.append( char( palette[ i ][ 2 ] ) );
    }
    blk.append( char( 8 ) ); // LZW minimum code size

    std::vector< uint8_t > packed;
    lzwEncode( indices, packed );
    for ( size_t pos = 0; pos < packed.size(); pos += 255 ) { // data sub blocks
        const size_t n = std::min< size_t >( 255, packed.size() - pos );
        blk.append( char( n ) );
        blk.append( reinterpret_cast< const char * >( &packed[ pos ] ), int( n ) );
    }
    blk.append( char( 0 ) ); // end of image data
    if ( file.write( blk ) != blk.size() )
        failed = true;
}


void GifWriter::lzwEncode( const std::vector< uint8_t > &indices, std::vector< uint8_t > &out ) {
    const int clearCode = 256, endCode = 257;
    BitPacker bp( out );
    std::unordered_map< uint32_t, uint16_t > dict;
    dict.reserve( 8192 );
    int nextCode = 258, codeSize = 9;
    bp.put( clearCode, codeSize );
    if ( indices.empty() ) {
        bp.put( endCode, codeSize );
        bp.flush();
        return;
    }
    uint32_t prefix = indices[ 0 ];
    for ( size_t i = 1; i < indices.size(); ++i ) {
        const uint8_t c = indices[ i ];
        const uint32_t key = ( prefix << 8 ) | c;
        auto it = dict.find( key );
        if ( it != dict.end() ) {
            prefix = it->second;
            continue;
        }
        bp.put( prefix, codeSize );
        dict.emplace( key, uint16_t( nextCode ) );
        if ( nextCode == ( 1 << codeSize ) && codeSize < 12 )
            ++codeSize; // the code just added needs one more bit from the next code on
        ++nextCode;
        if ( nextCode >= 4095 ) { // dictionary full: reset
            bp.put( clearCode, codeSize );
            dict.clear();
            nextCode = 258;
            codeSize = 9;
        }
        prefix = c;
    }
    bp.put( prefix, codeSize );
    bp.put( endCode, codeSize );
    bp.flush();
}


bool GifWriter::close() {
    if ( !file.isOpen() )
        return true;
    const char trailer = 0x3b;
    file.write( &trailer, 1 );
    file.close();
    return !failed;
}
