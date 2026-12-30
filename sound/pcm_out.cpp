#include "sound/pcm_out.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>

#if defined(__linux__) && __has_include(<sound/asound.h>)
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <sound/asound.h>
#define KESTREL_SOUND_DEVICE 1
#endif

namespace sound {

#ifdef KESTREL_SOUND_DEVICE
namespace {

// A hardware parameter request as the kernel takes it: everything allowed,
// then what is wanted narrowed down (as tinyalsa builds it).
void any(snd_pcm_hw_params& p) {
    memset(&p, 0, sizeof p);
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_MASK; n <= SNDRV_PCM_HW_PARAM_LAST_MASK; ++n) {
        snd_mask& m = p.masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
        m.bits[0] = m.bits[1] = ~0u;
    }
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; ++n) {
        snd_interval& i = p.intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
        i.min = 0;
        i.max = ~0u;
    }
    p.rmask = ~0u;
    p.info = ~0u;
}
void only(snd_pcm_hw_params& p, int n, unsigned bit) {
    snd_mask& m = p.masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
    memset(m.bits, 0, sizeof m.bits);
    m.bits[bit >> 5] = 1u << (bit & 31);
}
void exactly(snd_pcm_hw_params& p, int n, unsigned v) {
    snd_interval& i = p.intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
    i.min = i.max = v;
    i.integer = 1;
}
void at_least(snd_pcm_hw_params& p, int n, unsigned v) { p.intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = v; }
unsigned got(const snd_pcm_hw_params& p, int n) { return p.intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min; }

}  // namespace

std::string HdmiPcm::find_device() {
    // /proc/asound/cards: " 1 [rockchiphdmi   ]: simple-card - rockchip,hdmi"
    FILE* f = fopen("/proc/asound/cards", "re");
    if (!f) return "";
    char line[256];
    int card = -1;
    while (fgets(line, sizeof line, f)) {
        int n = -1;
        if (sscanf(line, " %d [", &n) != 1) continue;
        for (char* c = line; *c; ++c) *c = char(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
        if (strstr(line, "hdmi")) { card = n; break; }
    }
    fclose(f);
    if (card < 0) return "";
    char path[48];
    snprintf(path, sizeof path, "/dev/snd/pcmC%dD0p", card);
    return access(path, W_OK) == 0 ? path : "";
}

bool HdmiPcm::open() {
    close();
    const std::string dev = find_device();
    if (dev.empty()) { error_ = "no HDMI sound device"; return false; }
    const int fd = ::open(dev.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { error_ = dev + ": " + strerror(errno); return false; }
    // 10 ms periods, a third of a second of them: the player keeps far less
    // queued (live_sound.hpp), the rest is room for a burst.
    snd_pcm_hw_params hw;
    any(hw);
    only(hw, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    only(hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    only(hw, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    exactly(hw, SNDRV_PCM_HW_PARAM_SAMPLE_BITS, 16);
    exactly(hw, SNDRV_PCM_HW_PARAM_FRAME_BITS, 16 * kChannels);
    exactly(hw, SNDRV_PCM_HW_PARAM_CHANNELS, kChannels);
    exactly(hw, SNDRV_PCM_HW_PARAM_RATE, kRate);
    at_least(hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, kRate / 100);
    exactly(hw, SNDRV_PCM_HW_PARAM_PERIODS, 32);
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw) < 0) {
        error_ = dev + ": 48 kHz stereo refused (" + strerror(errno) + ")";
        ::close(fd);
        return false;
    }
    period_ = long(got(hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE));
    buffer_ = period_ * long(got(hw, SNDRV_PCM_HW_PARAM_PERIODS));
    // It runs from the first frame written, and stops when it runs dry: the
    // player then starts it again under a cushion of silence.
    snd_pcm_sw_params sw;
    memset(&sw, 0, sizeof sw);
    sw.tstamp_mode = SNDRV_PCM_TSTAMP_ENABLE;
    sw.period_step = 1;
    sw.avail_min = 1;
    sw.start_threshold = 1;
    sw.stop_threshold = snd_pcm_uframes_t(buffer_);
    if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw) < 0 || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
        error_ = dev + ": " + strerror(errno);
        ::close(fd);
        return false;
    }
    fd_ = fd;
    error_.clear();
    printf("sound: %s open, %d Hz, %d channels, %ld frames of buffer in periods of %ld\n", dev.c_str(), kRate, kChannels,
           buffer_, period_);
    return true;
}

void HdmiPcm::close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

long HdmiPcm::delay() {
    if (fd_ < 0) return -1;
    snd_pcm_sframes_t d = 0;
    if (ioctl(fd_, SNDRV_PCM_IOCTL_DELAY, &d) < 0) return -1;
    return d < 0 ? 0 : long(d);
}

bool HdmiPcm::restart() { return fd_ >= 0 && ioctl(fd_, SNDRV_PCM_IOCTL_PREPARE) == 0; }

long HdmiPcm::write(const int16_t* frames, size_t n) {
    if (fd_ < 0) return -1;
    if (!n) return 0;
    snd_xferi x{};
    x.buf = const_cast<int16_t*>(frames);
    x.frames = n;
    if (ioctl(fd_, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) return errno == EAGAIN ? 0 : -1;
    return long(x.result);
}
#else
// No kernel sound interface in this build (a host that is not Linux).
std::string HdmiPcm::find_device() { return ""; }
bool HdmiPcm::open() { error_ = "no sound device in this build"; return false; }
void HdmiPcm::close() {}
long HdmiPcm::delay() { return -1; }
bool HdmiPcm::restart() { return false; }
long HdmiPcm::write(const int16_t*, size_t) { return -1; }
#endif

}  // namespace sound
