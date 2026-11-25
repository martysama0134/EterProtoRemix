#pragma once

namespace eterproto {

// How a proto block is compressed: LZO (MCOZ, r156 and older clients) or raw Snappy (MCSP, r199 and r207 clients).
enum class Compression
{
    Lzo,
    Snappy,
};

}
