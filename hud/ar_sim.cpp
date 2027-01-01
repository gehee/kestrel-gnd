#include "hud/ar_sim.hpp"

#include <dirent.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

extern "C" {
#include <libavformat/avformat.h>
}

namespace hud {

namespace {

constexpr double kJumpS = 0.05;       // the two clocks' difference moved more than this: one of them started over
constexpr double kPastS = 12.0;       // a recording says its clock every 10 s: it goes on this long after the last

// "20261227-145244" or "20261227_145338" in a file's name, as seconds; below 0: none.
double name_time(const std::string& name) {
    for (size_t i = 0; i + 15 <= name.size(); i++) {
        int d = 0, s = 0, n = 0;
        if (std::sscanf(name.c_str() + i, "%8d%*1[-_]%6d%n", &d, &s, &n) != 2 || n != 15) continue;
        std::tm tm{};
        tm.tm_year = d / 10000 - 1900;
        tm.tm_mon = d / 100 % 100 - 1;
        tm.tm_mday = d % 100;
        tm.tm_hour = s / 10000;
        tm.tm_min = s / 100 % 100;
        tm.tm_sec = s % 100;
        return (double)timegm(&tm);
    }
    return -1;
}

// The first or last "# clock" line in a piece of a file.
bool clock_in(const std::string& s, bool last, double* goggles) {
    bool any = false;
    double air = 0, g = 0;
    for (size_t i = 0; (i = s.find("# clock ", i)) != std::string::npos; i += 8) {
        if (std::sscanf(s.c_str() + i, "# clock %lf %lf", &air, &g) != 2) continue;
        *goggles = g;
        any = true;
        if (!last) break;
    }
    return any;
}

}  // namespace

// ---- the video ------------------------------------------------------------------------------

void SimVideo::take(const char* json, size_t n) {
    const std::string s(json, n);
    auto pair = [&](const char* key, std::vector<std::pair<double, double>>* to) {
        const size_t i = s.find(key);
        double a = 0, b = 0;
        if (i != std::string::npos && std::sscanf(s.c_str() + i + std::strlen(key), "[%lf,%lf]", &a, &b) == 2) to->push_back({ a * 1e-6, b * 1e-6 });
    };
    pair("\"clock\":", &goggles);
    if (s.find("\"hud_in_picture\":true") != std::string::npos) screen = true;
}

bool read_sim_video(const std::string& path, SimVideo* out, const std::atomic<bool>& stop) {
    AVFormatContext* f = nullptr;
    if (avformat_open_input(&f, path.c_str(), nullptr, nullptr) != 0) return false;
    // Its data track alone: the pictures are passed over unread.
    bool any = false;
    for (unsigned i = 0; i < f->nb_streams; i++) {
        const bool meta = f->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_DATA && f->streams[i]->codecpar->codec_tag == MKTAG('m', 'e', 't', 't');
        if (!meta) f->streams[i]->discard = AVDISCARD_ALL;
        any |= meta;
    }
    AVPacket* p = av_packet_alloc();
    while (any && !stop && av_read_frame(f, p) >= 0) {
        if (f->streams[p->stream_index]->discard != AVDISCARD_ALL) out->take((const char*)p->data, (size_t)p->size);
        av_packet_unref(p);
    }
    av_packet_free(&p);
    avformat_close_input(&f);
    return !out->goggles.empty();
}

// ---- the flight -----------------------------------------------------------------------------

bool SimFlight::load(const std::string& path, const std::atomic<bool>& stop) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    std::vector<char> buf(1 << 20);
    bool ok = true;
    for (size_t n; ok && !stop && (n = std::fread(buf.data(), 1, buf.size(), f)) > 0;) ok = parse(buf.data(), n);
    std::fclose(f);
    done();
    return ok && !stop;
}

bool SimFlight::parse(const char* text, size_t n) {
    for (const char* p = text, *end = text + n; p < end;) {
        const char* e = (const char*)std::memchr(p, '\n', (size_t)(end - p));
        part_.append(p, (size_t)((e ? e : end) - p));
        if (!e) break;
        p = e + 1;
        if (!part_.empty() && part_[0] != 'I') {
            const size_t at = text_.size();
            text_ += part_;
            text_ += '\0';          // (each line as Session::play takes it)
            line(at);
        }
        part_.clear();
        if (text_.size() > kMostBytes) return false;
    }
    return true;
}

void SimFlight::done() { part_.clear(); }   // (a last line cut short is none)

void SimFlight::line(size_t at) {
    const char* l = text_.c_str() + at;
    double t = 0, g = 0;
    int on = 0;
    if (l[0] == '#') {
        if (std::sscanf(l, "# clock %lf %lf", &t, &g) == 2) clock_.push_back({ t, g, at });
        SimFlight::Shown p;
        if (std::sscanf(l, "# picture %d %d %lf", &p.w, &p.h, &p.share) == 3 && p.w > 0 && p.h > 0) shown_.push_back({ at, p });
    } else if (l[0] == 'L' && l[1] == ' ') learned_.push_back(at);
    else if (l[0] == 'R' && std::sscanf(l + 1, "%lf %d", &t, &on) == 2) {
        if (on) armed_.push_back(at);
    } else if (l[0] == 'O' && l[1] == ' ' && std::sscanf(l + 1, "%lf %d", &t, &on) == 2) {
        by_picture_ |= on == 1;
    } else if (l[0] == 'K' && l[1] == ' ') gates_ = true;
    else if (l[0] == 'G' && l[1] == ' ') gyro_ = true;
}

bool SimFlight::at(double g, double* t, size_t* from) const {
    if (clock_.empty() || g < clock_.front().goggles - 0.5 || g > clock_.back().goggles + kPastS) return false;
    size_t i = 0;
    while (i + 1 < clock_.size() && clock_[i + 1].goggles <= g) i++;
    auto diff = [&](size_t k) { return clock_[k].goggles - clock_[k].air; };
    double d = diff(i);
    if (i + 1 < clock_.size() && std::fabs(diff(i + 1) - d) < kJumpS && clock_[i + 1].goggles > clock_[i].goggles)
        d += (diff(i + 1) - d) * std::max(0.0, (g - clock_[i].goggles) / (clock_[i + 1].goggles - clock_[i].goggles));
    else if (g - clock_[i].goggles > kPastS) return false;   // (nothing was recorded for a while)
    size_t s = i;
    while (s > 0 && std::fabs(diff(s) - diff(s - 1)) < kJumpS) s--;
    *t = g - d;
    *from = s ? clock_[s].at : 0;
    return true;
}

double SimFlight::picture(size_t at) const {
    const char* l = text_.c_str() + at;
    return l[0] == (gyro_ ? 'G' : 'F') && l[1] == ' ' ? std::strtod(l + 2, nullptr) : -1;
}

size_t SimFlight::before(size_t from, double t) const {
    size_t p = from;
    while (p < text_.size()) {
        if (picture(p) > t) return p;
        p += std::strlen(text_.c_str() + p) + 1;
    }
    return text_.size();
}

size_t SimFlight::armed_before(size_t end) const {
    const auto i = std::lower_bound(armed_.begin(), armed_.end(), end);
    return i == armed_.begin() ? 0 : *(i - 1);
}

const char* SimFlight::learned(size_t from) const {
    size_t end = text_.size();
    for (size_t i = 1; i < clock_.size(); i++)
        if (clock_[i].at > from && std::fabs((clock_[i].goggles - clock_[i].air) - (clock_[i - 1].goggles - clock_[i - 1].air)) >= kJumpS) { end = clock_[i].at; break; }
    const auto i = std::lower_bound(learned_.begin(), learned_.end(), end);
    return i == learned_.begin() ? "" : text_.c_str() + *(i - 1);
}

SimFlight::Shown SimFlight::shown(size_t at) const {
    Shown p;
    for (const auto& s : shown_) if (s.first <= at || &s == &shown_.front()) p = s.second;
    return p;
}

std::string find_sim_flight(const std::string& ar_dir, const std::string& video_name, const SimVideo& v, const std::atomic<bool>& stop) {
    if (v.goggles.empty()) return "";
    const double v0 = v.goggles.front().second, v1 = v.goggles.back().second;
    const double video_at = name_time(video_name);
    std::string best;
    double best_off = 1e18;
    DIR* d = opendir(ar_dir.c_str());
    if (!d) return "";
    while (const dirent* e = readdir(d)) {
        if (stop) break;
        const std::string name = e->d_name;
        if (name.size() < 4 || name.compare(name.size() - 4, 4, ".kar") != 0) continue;
        FILE* f = std::fopen((ar_dir + "/" + name).c_str(), "r");
        if (!f) continue;
        // Its first clock line and its last (they are 10 s apart at most, some 0.7 MB of it).
        double a = 0, b = 0;
        std::string piece(256 << 10, '\0');
        piece.resize(std::fread(&piece[0], 1, piece.size(), f));
        bool ok = clock_in(piece, false, &a);
        if (ok) {
            std::fseek(f, 0, SEEK_END);
            const long size = std::ftell(f), tail = std::min(size, 2l << 20);
            std::fseek(f, size - tail, SEEK_SET);
            piece.assign((size_t)tail, '\0');
            piece.resize(std::fread(&piece[0], 1, piece.size(), f));
            ok = clock_in(piece, true, &b);
        }
        std::fclose(f);
        if (!ok || a > v1 || b + kPastS < v0) continue;
        // The clock starts at nothing with the goggles: of two that say the same, the one whose goggles
        // were started when the video's were. (A name's time is the wall's: it may have been set between.)
        const double made = name_time(name);
        const double off = video_at < 0 || made < 0 ? 1e9 : std::fabs((video_at - v0) - (made - a));
        if (off < best_off) { best_off = off; best = ar_dir + "/" + name; }
    }
    closedir(d);
    return best_off < 600 || best_off == 1e9 ? best : "";
}

// ---- the session ----------------------------------------------------------------------------

bool ArSim::Play::same_flight(const Play& o) const {
    return x.game == o.x.game && x.mod == o.x.mod && x.race_level == o.x.race_level && x.canyon == o.x.canyon && x.race_gap == o.x.race_gap && x.options == o.x.options && x.area_m == o.x.area_m &&
           x.ceiling.metres == o.x.ceiling.metres && x.ghost == o.x.ghost && (x.rabbit > 0) == (o.x.rabbit > 0) && gates == o.gates && signal == o.signal;
}

ArSim::ArSim(const std::string& video, const std::string& ar_dir, const ar::SessionConfig& c, std::function<void()> ready)
    : cfg_(c), ready_(std::move(ready)) {
    thread_ = std::thread([this, video, ar_dir] { run(video, ar_dir); });
}

ArSim::ArSim(SimVideo v, std::shared_ptr<SimFlight> f, const ar::SessionConfig& c, std::function<void()> ready) : cfg_(c), ready_(std::move(ready)) {
    open(std::move(v), std::move(f));
    thread_ = std::thread([this] { work(); });
}

ArSim::~ArSim() {
    stop_ = true;
    { std::lock_guard<std::mutex> l(job_mu_); }
    job_.notify_all();
    if (thread_.joinable()) thread_.join();
}

std::string ArSim::why() const {
    std::lock_guard<std::mutex> l(why_mu_);
    return why_;
}

void ArSim::run(std::string video, std::string ar_dir) {
    pthread_setname_np(pthread_self(), "ar-sim");
    auto none = [&](const char* why) {
        { std::lock_guard<std::mutex> l(why_mu_); why_ = why; }
        state_ = State::None;
        printf("ar sim: %s\n", why);
        if (ready_ && !stop_) ready_();
    };
    SimVideo v;
    if (!read_sim_video(video, &v, stop_)) return none("THIS VIDEO HAS NO CLOCK TO FIND ITS FLIGHT BY");
    const std::string kar = find_sim_flight(ar_dir, video.substr(video.rfind('/') + 1), v, stop_);
    if (kar.empty()) return none("NO AR RECORDING OF THIS FLIGHT: IT NEEDS AR ON WHILE FLYING");
    auto f = std::make_shared<SimFlight>();
    if (!f->load(kar, stop_)) return none("ITS AR RECORDING COULD NOT BE READ");
    printf("ar sim: %s, %.0f s of it%s\n", kar.substr(kar.rfind('/') + 1).c_str(), f->last() - f->first(), v.screen ? ", video from the screen" : "");
    open(std::move(v), std::move(f));
    if (ready_ && !stop_) ready_();
    work();
}

void ArSim::open(SimVideo v, std::shared_ptr<SimFlight> f) {
    // What was learned of the quad then is in the recording, and nothing is kept.
    cfg_.learn = false;
    cfg_.library_dir.clear();
    screen_ = v.screen;
    by_picture_ = f->by_picture();
    gates_ = f->gates();
    video_ = std::move(v);
    flight_ = std::move(f);
    state_ = State::Ready;
}

// The goggles' clock at a time of the video: by the middle one of the pairs near it that agree. One
// alone is some milliseconds off; a pause in the recording moves all after it.
double ArSim::goggles_at(double v) const {
    const auto& pairs = video_.goggles;
    size_t near = 0;
    for (size_t i = 1; i < pairs.size(); i++) if (std::fabs(pairs[i].first - v) < std::fabs(pairs[near].first - v)) near = i;
    const double d = pairs[near].second - pairs[near].first;
    std::vector<double> all;
    for (const auto& p : pairs)
        if (std::fabs(p.first - v) < 30 && std::fabs(p.second - p.first - d) < kJumpS) all.push_back(p.second - p.first);
    if (all.empty()) return v + d;
    std::sort(all.begin(), all.end());
    const size_t m = all.size() / 2;
    return v + (all.size() % 2 ? all[m] : (all[m - 1] + all[m]) / 2);
}

bool ArSim::when(double video_s, double* t, size_t* from) const {
    return !video_.goggles.empty() && flight_->at(goggles_at(video_s) - (video_.screen ? kScreenLateS : kStreamLateS), t, from);
}

void ArSim::start_over(const Play& p, size_t from, const SimFlight::Shown& pic) {
    s_ = std::make_unique<ar::Session>();
    s_->configure(cfg_);
    s_->set_picture(pic.w, pic.h, pic.share);
    // The quad as it was known at the end: a flight it was learned in is played from its start.
    const char* learned = flight_->learned(from);
    if (learned[0]) s_->play(learned, nullptr);
    s_->set_layers(p.gates, p.signal, p.home);
    s_->set_extras(p.x);
    play_ = p;
    pic_ = pic;
    from_ = from;
    pos_ = 0;
    t_ = -1e18;
}

void ArSim::feed(size_t end) {
    const std::string& x = flight_->text();
    while (pos_ < end) {
        const char* l = x.c_str() + pos_;
        // What the pilot pressed then was for what was on then - but the tricks flown are the quad's. (The
        // course and the play area as they came of it have lines of their own.) And GA is for a frame that
        // goes up with a later picture.
        const bool pressed = l[0] == 'C' && !std::strstr(l, " trick ");
        if (!pressed && l[0] != '#' && !(l[0] == 'G' && l[1] == 'A') && !(l[0] == 'L' && l[1] == ' ')) s_->play(l, nullptr);
        pos_ += std::strlen(l) + 1;
    }
}

namespace {
bool same(const SimFlight::Shown& a, const SimFlight::Shown& b) { return a.w == b.w && a.h == b.h && a.share == b.share; }
}  // namespace

bool ArSim::frame(double video_s, const Play& p, const std::function<void(ar::Session&, const SimFlight::Shown&)>& dress, ar::Scene* out, SimFlight::Shown* pic,
                  const std::function<void(ar::Session&)>& after) {
    if (state_ != State::Ready) return false;
    double t = 0;
    size_t from = 0;
    outside_ = !when(video_s, &t, &from);
    if (outside_) return false;
    std::unique_lock<std::mutex> l(s_mu_, std::try_to_lock);
    if (l.owns_lock() && s_ && from == from_ && p.same_flight(play_) && t >= t_ && t < t_ + 0.5) {
        const size_t end = flight_->before(std::max(pos_, from), t);
        if (same(flight_->shown(end), pic_)) {
            feed(end);
            s_->set_layers(p.gates, p.signal, p.home);
            s_->set_extras(p.x);
            play_ = p;
            if (dress) dress(*s_, pic_);
            s_->frame(t, out);
            if (after) after(*s_);
            t_ = t;
            armed_ = s_->armed() == 1;
            *pic = pic_;
            return true;
        }
    }
    if (l.owns_lock()) l.unlock();
    std::lock_guard<std::mutex> j(job_mu_);
    ask_v_ = video_s;
    ask_play_ = p;
    if (!asked_) percent_ = 0;
    asked_ = true;
    job_.notify_all();
    return false;
}

void ArSim::work() {
    while (!stop_) {
        double v = 0;
        Play p;
        {
            std::unique_lock<std::mutex> j(job_mu_);
            job_.wait(j, [&] { return asked_ || stop_; });
            if (stop_) return;
            v = ask_v_;
            p = ask_play_;
        }
        double t = 0;
        size_t from = 0;
        bool left = false;
        if (when(v, &t, &from)) {
            std::lock_guard<std::mutex> l(s_mu_);
            const size_t end = flight_->before(from, t);
            const SimFlight::Shown pic = flight_->shown(end);
            if (!s_ || from != from_ || !same(pic, pic_) || !p.same_flight(play_) || t < t_ || end < pos_) start_over(p, from, pic);
            // The flights before this one at a few pictures a second, for what is kept from them; this
            // one at 30, so that what was flown through counts.
            const size_t took_off = flight_->armed_before(end), begun = pos_;
            const std::string& x = flight_->text();
            double next = -1e18, last = -1e18;
            for (size_t at = pos_, n = 0; at < end && !left; n++) {
                const double pt = flight_->picture(at);
                const size_t after = at + std::strlen(x.c_str() + at) + 1;
                if (pt >= 0 && (pt >= next || pt < last)) {
                    feed(after);
                    s_->set_extras(p.x);     // (a flight by the picture has other rules, known only by now)
                    s_->frame(pt, nullptr);
                    next = pt + (at >= took_off ? 0.03 : 0.1);
                    last = pt;
                }
                at = after;
                if ((n & 1023) == 0) {
                    percent_ = (int)(100.0 * (double)(at - begun) / (double)std::max<size_t>(1, end - begun));
                    std::lock_guard<std::mutex> j(job_mu_);
                    left = stop_ || !ask_play_.same_flight(p) || ask_v_ < v - 0.05;   // (something else by now)
                }
            }
            if (!left) {
                feed(end);
                s_->frame(t, nullptr);
                s_->skip_sounds();   // (it was not watched: what it still plays round is all there is to hear of it)
                t_ = t;
            } else t_ = 1e18;   // (part of the way: over again)
        }
        if (left) continue;
        {
            // The video went on meanwhile: that little more, then its pictures are drawn as they come.
            std::lock_guard<std::mutex> j(job_mu_);
            if (ask_v_ < v - 0.05 || ask_v_ > v + 0.3 || !ask_play_.same_flight(p)) continue;
            asked_ = false;
        }
        if (ready_ && !stop_) ready_();
    }
}

}  // namespace hud
