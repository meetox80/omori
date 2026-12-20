#include "../movie_decode.h"

#include <turbojpeg.h>

#include <thread>

#include "../platform.h"

namespace movie_decode {

static tjhandle g_tj = nullptr;
static int g_failures = 0;

static bool failed() {
    if (++g_failures <= 4) plat::log("movie: %s", tjGetErrorStr2(g_tj));
    return false;
}

bool decode(const uint8_t* jpeg, size_t len, uint32_t* dst, int stride, int rows) {
    if (!g_tj) g_tj = tjInitDecompress();
    if (!g_tj) return false;
    int w = 0, h = 0, sub = 0, space = 0;
    if (tjDecompressHeader3(g_tj, jpeg, (unsigned long)len, &w, &h, &sub, &space) != 0) return failed();
    if (w > stride || h > rows) return false;
    if (tjDecompress2(g_tj, jpeg, (unsigned long)len, (unsigned char*)dst, w, stride * 4, h, TJPF_RGBA, 0) != 0) return failed();
    return true;
}

bool start_thread(void (*fn)()) {
    std::thread(fn).detach();
    return true;
}

}
