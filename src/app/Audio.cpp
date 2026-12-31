#include "app/Audio.h"

static const char* kVoiceFiles[int(VoiceLine::Count)] = {
    "target_detected", "target_acquired", "target_destroyed", "ship_destroyed", "hull_damage", "hull_critical",
    "heat_warning", "heat_critical", "propellant_low", "propellant_critical", "altitude_warning",
    "radiators_deployed", "radiators_stowed", "incoming_fire", "coilgun_empty",
    "pilot_joined", "pilot_left", "connected", "connection_lost", "drone_level_up", "friendly_fire", "drones_inbound", "autopilot_off", "autopilot_on", "off_course",
    "fuel_linked", "tanks_full", "fuel_line_broken"};

QStringList Audio::lineNames() {
    QStringList l;
    for (const char* n : kVoiceFiles) l << n;
    return l;
}

#ifdef SJ_HAVE_AUDIO

#include <algorithm>
#include <numbers>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QFile>
#include <QIODevice>
#include <QMediaDevices>
#include <QThread>

#include <atomic>
#include <cmath>
#include <mutex>
#include <vector>

namespace {

enum class Voice { Shot, Hit, Explosion, Spawn, Warning, Clip, Chime, Alert, Critical, Coil, ImpactPlasma, ImpactSlug, Sample };

// rate and gain: a Sample's playback speed (pitch) and level.
struct Active { Voice v; double t = 0; double phase = 0; float lp = 0; float hp = 0; double pos = 0; int clip = -1; float rate = 1, gain = 1; };

// Pull-mode generator: the audio backend calls readData() for more samples.
class Synth : public QIODevice {
public:
    explicit Synth(const QAudioFormat& f) : fmt_(f), rate_(f.sampleRate()) {}

    std::atomic<float> drive{0}, pitch{1}, rcs{0}, servo{0};
    std::atomic<bool> muted{false};
    std::atomic<float> master{0.8f}, effects{1.0f}, voiceVol{1.0f};

    void trigger(Voice v, int clip = -1, float rate = 1, float gain = 1) {
        std::lock_guard<std::mutex> g(m_);
        Active a{v};
        a.clip = clip; a.rate = rate; a.gain = gain;
        pending_.push_back(a);
    }
    // Returns false if the line was already queued (or the queue is full)
    bool queueVoice(int clip, bool urgent) {
        std::lock_guard<std::mutex> g(m_);
        for (int c : voiceQueue_) if (c == clip) return false;
        if (urgent) voiceQueue_.insert(voiceQueue_.begin(), clip);
        else if (voiceQueue_.size() < 4) voiceQueue_.push_back(clip);
        else return false;
        return true;
    }
    // Mono clips at the output sample rate (voice lines, then weapon samples); added before playback starts.
    std::vector<std::vector<float>> clips;

    qint64 bytesAvailable() const override { return 1 << 16; }
    bool isSequential() const override { return true; }

protected:
    qint64 writeData(const char*, qint64) override { return -1; }

    qint64 readData(char* data, qint64 maxlen) override {
        const int ch = fmt_.channelCount();
        const int bps = fmt_.bytesPerSample();
        const qint64 frames = maxlen / (ch * bps);
        {
            std::lock_guard<std::mutex> g(m_);
            for (auto& p : pending_) if (active_.size() < 48) active_.push_back(p);
            pending_.clear();
            bool speaking = false;
            for (const Active& a : active_) speaking |= a.v == Voice::Clip;
            waiting_ = !voiceQueue_.empty();
            // A line waits for the effects to fade down under it (kFadeDown), so the dip is gentle rather than sudden
            if (!speaking && waiting_ && duckDb_ <= kDuckDb + 0.5f) {
                Active a{Voice::Clip};
                a.clip = voiceQueue_.front();
                voiceQueue_.erase(voiceQueue_.begin());
                active_.push_back(a);
            }
        }
        const double dt = 1.0 / rate_;
        const float fx = effects.load(), vv = voiceVol.load(), mv = master.load();
        const float tDrive = muted ? 0.f : drive.load() * fx, tRcs = muted ? 0.f : rcs.load() * fx, tServo = muted ? 0.f : servo.load() * fx;
        const float pt = pitch.load();
        for (qint64 i = 0; i < frames; ++i) {
            // Smooth the continuous controls to avoid zipper noise.
            sDrive_ += (tDrive - sDrive_) * 0.0008f;
            sRcs_ += (tRcs - sRcs_) * 0.03f;   // ~1 ms: valve-like on/off
            sServo_ += (tServo - sServo_) * 0.002f;
            const float white = float(rand01() * 2 - 1);
            // Drive: deep rumble. Noise through two low-pass stages (~70 Hz) for the roar,
            // two sub-bass tones that beat against each other, and a slow throb.
            const float kLow = float(2 * std::numbers::pi * 70.0 / rate_);
            dLp1_ += (white - dLp1_) * kLow;
            dLp2_ += (dLp1_ - dLp2_) * kLow;
            const float kMid = float(2 * std::numbers::pi * 260.0 / rate_);
            dMid_ += (white - dMid_) * kMid;
            drivePhase_ += 2 * std::numbers::pi * 31.0 * pt * dt;
            subPhase_ += 2 * std::numbers::pi * 46.5 * pt * dt;
            throbPhase_ += 2 * std::numbers::pi * 2.7 * dt;
            const float throb = 0.82f + 0.18f * float(std::sin(throbPhase_));
            float s = sDrive_ * throb * (11.0f * dLp2_ + 0.9f * dMid_ + 0.34f * float(std::sin(drivePhase_)) + 0.22f * float(std::sin(subPhase_)));
            // RCS: soft band-limited hiss (no harsh top end)
            rLo_ += (white - rLo_) * 0.06f;
            rHi_ += (white - rHi_) * 0.35f;
            s += sRcs_ * 0.07f * (rHi_ - rLo_);
            // Servo: low, quiet motor hum
            servoPhase_ += 2 * std::numbers::pi * (150.0 + 90.0 * sServo_) * dt;
            s += sServo_ * 0.025f * float(std::sin(servoPhase_) + 0.3 * std::sin(2.0 * servoPhase_));
            // One-shots. Voice (callouts, chimes) has its own channel: it skips the effects' limiter, and the effects duck
            // under it. Mixed together, drive and gunfire buried a callout 17 dB down and its ending 35 dB down.
            float sv = 0;
            bool talking = false;   // a callout playing (chimes are too short to duck for)
            for (size_t k = 0; k < active_.size();) {
                Active& a = active_[k];
                float v = 0;
                bool done = false;
                switch (a.v) {
                case Voice::Shot: {
                    // "Pew": a fast downward sweep with a soft attack, warm harmonics and a sub-octave body.
                    const double f = 170 + 950 * std::exp(-a.t * 16);
                    a.phase += 2 * std::numbers::pi * f * dt;
                    const double attack = std::min(1.0, a.t / 0.004);
                    const double env = attack * std::exp(-a.t * 11);
                    const double tone = std::sin(a.phase) + 0.35 * std::sin(2 * a.phase + 0.5) + 0.5 * std::sin(0.5 * a.phase);
                    a.lp += float((tone - a.lp) * 0.35);
                    v = float(a.lp * env * 0.17);
                    done = a.t > 0.35;
                    break;
                }
                case Voice::Hit:
                    a.phase += 2 * std::numbers::pi * 2300 * dt;
                    v = float((std::sin(a.phase) * 0.25 + white * 0.25) * std::exp(-a.t * 45));
                    done = a.t > 0.2;
                    break;
                case Voice::Explosion: {
                    const float cutoff = float(0.02 + 0.25 * std::exp(-a.t * 3));
                    a.lp += (white - a.lp) * cutoff;
                    a.phase += 2 * std::numbers::pi * (55 * std::exp(-a.t * 2) + 25) * dt;
                    v = float((a.lp * 2.6 + 0.9 * std::sin(a.phase) * std::exp(-a.t * 3)) * std::exp(-a.t * 1.2) * 0.65);
                    done = a.t > 3.5;
                    break;
                }
                case Voice::Spawn: {
                    const double f = 380 + 900 * std::min(1.0, a.t / 0.3);
                    a.phase += 2 * std::numbers::pi * f * dt;
                    v = float(std::sin(a.phase) * 0.12 * std::sin(std::min(1.0, a.t / 0.35) * std::numbers::pi));
                    done = a.t > 0.35;
                    break;
                }
                case Voice::Clip: {
                    // Cockpit intercom: gentle band-limit (~250-4500 Hz), clean (no saturation).
                    const auto& buf = clips[size_t(a.clip)];
                    const size_t i0 = size_t(a.pos);
                    done = i0 + 1 >= buf.size();
                    if (!done) {
                        const float x = buf[i0];
                        a.lp += (x - a.lp) * float(1.0 - std::exp(-2 * std::numbers::pi * 4500.0 / rate_));
                        a.hp += (a.lp - a.hp) * float(1.0 - std::exp(-2 * std::numbers::pi * 250.0 / rate_));
                        v = (a.lp - a.hp) * 0.9f;   // peaks near 0.65: the voice channel has no limiter
                    }
                    a.pos += 1.0;
                    break;
                }
                case Voice::Sample: {
                    // A recorded effect, unfiltered, read at a.rate (linear interpolation) for a little pitch variety.
                    const auto& buf = clips[size_t(a.clip)];
                    const size_t i0 = size_t(a.pos);
                    done = i0 + 1 >= buf.size();
                    if (!done) {
                        const float fr = float(a.pos - double(i0));
                        v = (buf[i0] * (1 - fr) + buf[i0 + 1] * fr) * a.gain;
                    }
                    a.pos += a.rate;
                    break;
                }
                case Voice::Coil: {
                    // Coilgun: a deep electromagnetic "thoom" with a crack on top.
                    a.phase += 2 * std::numbers::pi * (38 + 110 * std::exp(-a.t * 9)) * dt;
                    a.lp += (white - a.lp) * float(0.02 + 0.3 * std::exp(-a.t * 30));
                    // Long tail: the low body rings down over ~1.8 s.
                    v = float((0.75 * std::sin(a.phase) * std::exp(-a.t * 2.2) + 1.4 * a.lp * std::exp(-a.t * 3.0)) * 0.6);
                    done = a.t > 2.2;
                    break;
                }
                case Voice::ImpactPlasma: {
                    // Electrical discharge across the hull: sputtering crackle over a low thump.
                    a.lp += (white - a.lp) * 0.6f;
                    const double crackle = (rand01() < 0.08 * std::exp(-a.t * 4)) ? (rand01() * 2 - 1) * 1.8 : 0.0;
                    a.phase += 2 * std::numbers::pi * (95 * std::exp(-a.t * 6) + 40) * dt;
                    v = float((0.55 * (white - a.lp) * std::exp(-a.t * 7) + crackle + 1.1 * std::sin(a.phase) * std::exp(-a.t * 9)) * 0.55);
                    done = a.t > 0.8;
                    break;
                }
                case Voice::ImpactSlug: {
                    // Heavy kinetic hit: inharmonic metal partials ringing over a deep boom.
                    const double t = a.t;
                    a.phase += 2 * std::numbers::pi * dt;
                    const double ring = 0.45 * std::sin(a.phase * 173) * std::exp(-t * 3.0) + 0.35 * std::sin(a.phase * 461) * std::exp(-t * 4.5)
                                      + 0.25 * std::sin(a.phase * 907) * std::exp(-t * 6.0) + 0.15 * std::sin(a.phase * 1381) * std::exp(-t * 9.0);
                    const double boom = 1.4 * std::sin(a.phase * (48 + 70 * std::exp(-t * 8))) * std::exp(-t * 2.5);
                    a.lp += (white - a.lp) * float(0.05 + 0.6 * std::exp(-t * 40));
                    v = float((ring + boom + 1.5 * a.lp * std::exp(-t * 12)) * 0.6);
                    done = t > 1.6;
                    break;
                }
                case Voice::Chime: {
                    const double f = a.t < 0.18 ? 988 : 740;
                    a.phase += 2 * std::numbers::pi * f * dt;
                    const double tt = a.t < 0.18 ? a.t : a.t - 0.18;
                    v = float(std::sin(a.phase) * 0.09 * std::exp(-tt * 9));
                    done = a.t > 0.6;
                    break;
                }
                case Voice::Critical: {
                    // Critical callouts: three fast, sharp high beeps (0.33 s)
                    const int k = std::min(2, int(a.t / 0.11));
                    const double tt = a.t - k * 0.11;
                    a.phase += 2 * std::numbers::pi * 1480.0 * dt;
                    const double env = std::min(1.0, tt / 0.003) * (tt < 0.07 ? 1.0 : std::max(0.0, 1.0 - (tt - 0.07) / 0.01));   // 70 ms on, 40 ms off
                    v = float((std::sin(a.phase) + 0.33 * std::sin(3 * a.phase) + 0.2 * std::sin(5 * a.phase)) * 0.12 * env);
                    done = a.t > 0.33;
                    break;
                }
                case Voice::Alert: {
                    // Warning callouts: two quick rising beeps (0.27 s)
                    const bool second = a.t >= 0.15;
                    const double tt = second ? a.t - 0.15 : a.t;
                    a.phase += 2 * std::numbers::pi * (second ? 1175.0 : 880.0) * dt;
                    const double env = std::min(1.0, tt / 0.005) * std::max(0.0, 1.0 - tt / 0.11);   // 5 ms in, 110 ms out
                    v = float((std::sin(a.phase) + 0.25 * std::sin(3 * a.phase)) * 0.13 * env);
                    done = a.t > 0.27;
                    break;
                }
                case Voice::Warning:
                    a.phase += 2 * std::numbers::pi * 620 * dt;
                    v = float(std::sin(a.phase) * 0.07 * std::sin(std::min(1.0, a.t / 0.16) * std::numbers::pi));
                    done = a.t > 0.16;
                    break;
                }
                const bool voice = a.v == Voice::Clip || a.v == Voice::Chime || a.v == Voice::Alert || a.v == Voice::Critical;
                talking |= a.v == Voice::Clip;
                if (!muted) { if (voice) sv += v * vv; else s += v * fx; }
                a.t += dt;
                if (done) { active_[k] = active_.back(); active_.pop_back(); } else ++k;
            }
            // Fade the effects down while a line waits or plays, up once the queue is empty: even steps in dB, so the ear
            // hears a steady fade (kFadeDown s down, kFadeUp s back)
            if (talking || waiting_) duckDb_ = std::max(kDuckDb, duckDb_ + float(kDuckDb / kFadeDown * dt));
            else duckDb_ = std::min(0.0f, duckDb_ - float(kDuckDb / kFadeUp * dt));
            const float duck = std::pow(10.0f, duckDb_ / 20);
            s = (std::tanh(s * 1.2f) * 0.8f * duck + sv) * mv;
            s = std::clamp(s, -1.0f, 1.0f);
            for (int c = 0; c < ch; ++c) {
                char* out = data + (i * ch + c) * bps;
                if (fmt_.sampleFormat() == QAudioFormat::Float) *reinterpret_cast<float*>(out) = s;
                else if (fmt_.sampleFormat() == QAudioFormat::Int32) *reinterpret_cast<qint32*>(out) = qint32(s * 2147483000.0f);
                else *reinterpret_cast<qint16*>(out) = qint16(s * 32000.0f);
            }
        }
        return frames * ch * bps;
    }

private:
    double rand01() { seed_ = seed_ * 1664525u + 1013904223u; return (seed_ >> 8) / double(1 << 24); }

    QAudioFormat fmt_;
    double rate_;
    std::mutex m_;
    std::vector<Active> pending_, active_;
    std::vector<int> voiceQueue_;
    unsigned seed_ = 777;
    float sDrive_ = 0, sRcs_ = 0, sServo_ = 0;
    float duckDb_ = 0;          // effects' level under callouts, dB
    bool waiting_ = false;      // a line is queued
    static constexpr float kDuckDb = -18;                  // effects under a callout
    static constexpr double kFadeDown = 0.5, kFadeUp = 0.8;   // s
    float dLp1_ = 0, dLp2_ = 0, dMid_ = 0, rLo_ = 0, rHi_ = 0;
    double drivePhase_ = 0, subPhase_ = 0, throbPhase_ = 0, servoPhase_ = 0;
};

} // namespace

// Minimal RIFF/WAVE reader: PCM 16-bit, any channel count and rate; mixed to mono and resampled.
static std::vector<float> loadWav(const QString& path, double outRate) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray d = f.readAll();
    if (d.size() < 44 || !d.startsWith("RIFF") || d.mid(8, 4) != "WAVE") return {};
    int channels = 1, rate = 22050, bits = 16;
    qsizetype p = 12;
    QByteArray pcm;
    while (p + 8 <= d.size()) {
        const QByteArray id = d.mid(p, 4);
        const quint32 len = quint32(uchar(d[p + 4])) | quint32(uchar(d[p + 5])) << 8 | quint32(uchar(d[p + 6])) << 16 | quint32(uchar(d[p + 7])) << 24;
        if (id == "fmt " && p + 24 <= d.size()) {
            channels = uchar(d[p + 10]) | uchar(d[p + 11]) << 8;
            rate = int(uchar(d[p + 12]) | uchar(d[p + 13]) << 8 | uchar(d[p + 14]) << 16 | uchar(d[p + 15]) << 24);
            bits = uchar(d[p + 22]) | uchar(d[p + 23]) << 8;
        } else if (id == "data") {
            pcm = d.mid(p + 8, qsizetype(len));
        }
        p += 8 + qsizetype(len) + (len & 1);
    }
    if (bits != 16 || channels < 1 || pcm.isEmpty()) return {};
    const auto* s = reinterpret_cast<const qint16*>(pcm.constData());
    const size_t frames = size_t(pcm.size()) / (2 * size_t(channels));
    std::vector<float> mono(frames);
    for (size_t i = 0; i < frames; ++i) {
        float acc = 0;
        for (int c = 0; c < channels; ++c) acc += s[i * size_t(channels) + size_t(c)] / 32768.0f;
        mono[i] = acc / channels;
    }
    std::vector<float> out(size_t(frames * outRate / rate));
    for (size_t i = 0; i < out.size(); ++i) {
        const double x = i * double(rate) / outRate;
        const size_t k = size_t(x);
        const double fr = x - k;
        out[i] = float(mono[std::min(k, frames - 1)] * (1 - fr) + mono[std::min(k + 1, frames - 1)] * fr);
    }
    return out;
}

// The synthesiser and the audio sink live on their own high-priority thread, so a heavy
// render frame on the GUI thread can never starve the audio buffer (which caused dropouts).
struct Audio::Impl {
    QThread thread;
    QObject* ctx = nullptr;
    Synth* synth = nullptr;
    QAudioSink* sink = nullptr;
    int clip[int(VoiceLine::Count)];
    int sample[Audio::kWeaponSamples];   // clip index of each weapon sample, or -1
    int plasma = 0, coil = 0;            // chosen sample per weapon (0: synthesised)
    unsigned seed = 12345;
    float rand01() { seed = seed * 1664525u + 1013904223u; return float((seed >> 8) / double(1 << 24)); }
    // One shot of a weapon sample: ±3% pitch and ±1.5 dB, so rapid fire doesn't sound like a loop. gain is the base level.
    bool fire(int choice, float gain) {
        if (!synth || choice < 1 || choice > Audio::kWeaponSamples || sample[choice - 1] < 0) return false;
        const float rate = 0.97f + 0.06f * rand01(), db = -1.5f + 3.0f * rand01();
        synth->trigger(Voice::Sample, sample[choice - 1], rate, gain * std::pow(10.0f, db / 20));
        return true;
    }
};



// Playback cues for each line (VoiceLine order). chime: one of four, played at once on the voice channel while the
// effects fade down for the line (synthesised, not part of the clip). urgent: the line jumps the queue (callers can also
// ask for that).
enum class Chime : unsigned char { None, Info, Warn, Critical };
struct Cue { Chime chime : 2; bool urgent : 1; };
static constexpr Cue kCues[int(VoiceLine::Count)] = {
    /* target_detected     */ {Chime::Info, false},     /* target_acquired     */ {Chime::Info, false},
    /* target_destroyed    */ {Chime::Info, false},     /* ship_destroyed      */ {Chime::Critical, true},
    /* hull_damage         */ {Chime::Warn, false},     /* hull_critical       */ {Chime::Critical, true},
    /* heat_warning        */ {Chime::Warn, false},     /* heat_critical       */ {Chime::Critical, true},
    /* propellant_low      */ {Chime::Warn, false},     /* propellant_critical */ {Chime::Critical, true},
    /* altitude_warning    */ {Chime::Critical, true},  /* radiators_deployed  */ {Chime::Info, false},
    /* radiators_stowed    */ {Chime::Info, false},     /* incoming_fire       */ {Chime::Warn, false},
    /* coilgun_empty       */ {Chime::Warn, false},     /* pilot_joined        */ {Chime::Info, false},
    /* pilot_left          */ {Chime::Info, false},     /* connected           */ {Chime::Info, false},
    /* connection_lost     */ {Chime::Warn, false},     /* drone_level_up      */ {Chime::Info, false},
    /* friendly_fire       */ {Chime::Warn, false},     /* drones_inbound      */ {Chime::Warn, false},
    /* autopilot_off       */ {Chime::Warn, false},     /* autopilot_on        */ {Chime::Info, false},
    /* off_course          */ {Chime::Warn, false},     /* fuel_linked         */ {Chime::Info, false},
    /* tanks_full          */ {Chime::Info, false},     /* fuel_line_broken    */ {Chime::Warn, false},
};

Audio::Audio(bool enabled) : d_(std::make_unique<Impl>()) {
    for (int& c : d_->clip) c = -1;
    for (int& c : d_->sample) c = -1;
    if (!enabled) return;
    const QAudioDevice dev = QMediaDevices::defaultAudioOutput();
    if (dev.isNull()) return;
    QAudioFormat f;
    f.setSampleRate(44100);
    f.setChannelCount(2);
    f.setSampleFormat(QAudioFormat::Int16);
    if (!dev.isFormatSupported(f)) f = dev.preferredFormat();
    const auto sf = f.sampleFormat();
    if (sf != QAudioFormat::Int16 && sf != QAudioFormat::Int32 && sf != QAudioFormat::Float) return;
    std::vector<std::vector<float>> clips;
    for (int i = 0; i < int(VoiceLine::Count); ++i) {
        auto clip = loadWav(QStringLiteral(":/assets/voice/%1.wav").arg(kVoiceFiles[i]), f.sampleRate());
        if (clip.empty()) { qWarning("audio: voice clip %s.wav is missing or not 16-bit PCM", kVoiceFiles[i]); continue; }
        d_->clip[i] = int(clips.size());
        clips.push_back(std::move(clip));
    }
    qInfo("audio: %zu of %d voice clips loaded, output %d Hz", clips.size(), int(VoiceLine::Count), f.sampleRate());
    int samples = 0;
    for (int i = 0; i < kWeaponSamples; ++i) {
        auto clip = loadWav(QStringLiteral(":/assets/sfx/weapons/s%1.wav").arg(i + 1), f.sampleRate());
        if (clip.empty()) continue;
        d_->sample[i] = int(clips.size());
        clips.push_back(std::move(clip));
        ++samples;
    }
    qInfo("audio: %d of %d weapon samples loaded", samples, kWeaponSamples);
    d_->thread.setObjectName("audio");
    d_->thread.start(QThread::TimeCriticalPriority);
    d_->ctx = new QObject;
    d_->ctx->moveToThread(&d_->thread);
    auto* clipsPtr = &clips;
    QMetaObject::invokeMethod(d_->ctx, [this, dev, f, clipsPtr] {
        auto* synth = new Synth(f);
        synth->clips = std::move(*clipsPtr);
        synth->open(QIODevice::ReadOnly);
        d_->sink = new QAudioSink(dev, f);
        d_->sink->setBufferSize(f.bytesForDuration(90000));   // 90 ms
        d_->sink->start(synth);
        d_->synth = synth;
    }, Qt::BlockingQueuedConnection);
}

Audio::~Audio() {
    if (!d_->ctx) return;
    QMetaObject::invokeMethod(d_->ctx, [this] {
        if (d_->sink) { d_->sink->stop(); delete d_->sink; d_->sink = nullptr; }
        delete d_->synth;
        d_->synth = nullptr;
    }, Qt::BlockingQueuedConnection);
    d_->thread.quit();
    d_->thread.wait();
    delete d_->ctx;
}

bool Audio::available() const { return d_->synth != nullptr; }
void Audio::setMuted(bool m) { if (d_->synth) d_->synth->muted = m; }
void Audio::setVolumes(float master, float effects, float voice) {
    if (!d_->synth) return;
    d_->synth->master = master; d_->synth->effects = effects; d_->synth->voiceVol = voice;
}
bool Audio::muted() const { return d_->synth && d_->synth->muted; }
void Audio::setDrive(float level, float pitch) { if (d_->synth) { d_->synth->drive = level; d_->synth->pitch = pitch; } }
void Audio::setRcs(float level) { if (d_->synth) d_->synth->rcs = level; }
void Audio::setServo(float level) { if (d_->synth) d_->synth->servo = level; }
// Samples are mastered near full scale; these base levels sit them with the synthesised mix (the repeater fires 8 a second).
void Audio::shot() { if (d_->synth && !d_->fire(d_->plasma, 0.30f)) d_->synth->trigger(Voice::Shot); }
void Audio::hit() { if (d_->synth) d_->synth->trigger(Voice::Hit); }
void Audio::explosion() { if (d_->synth) d_->synth->trigger(Voice::Explosion); }
void Audio::spawn() { if (d_->synth) d_->synth->trigger(Voice::Spawn); }
void Audio::warning() { if (d_->synth) d_->synth->trigger(Voice::Warning); }
void Audio::alarm() { if (d_->synth) d_->synth->trigger(Voice::Critical); }
void Audio::coilgun() { if (d_->synth && !d_->fire(d_->coil, 0.55f)) d_->synth->trigger(Voice::Coil); }
void Audio::setWeaponSounds(int plasma, int coilgun) { d_->plasma = plasma; d_->coil = coilgun; }
void Audio::impact(bool slug) { if (d_->synth) d_->synth->trigger(slug ? Voice::ImpactSlug : Voice::ImpactPlasma); }
void Audio::say(VoiceLine line, bool urgent) {
    if (!d_->synth) return;
    const int c = d_->clip[int(line)];
    const Cue cue = kCues[int(line)];
    const Voice chime = cue.chime == Chime::Critical ? Voice::Critical : cue.chime == Chime::Warn ? Voice::Alert : Voice::Chime;
    if (c < 0) { d_->synth->trigger(chime); return; }   // no clip: the chime alone (Info's if the line has none)
    if (d_->synth->queueVoice(c, urgent || cue.urgent) && cue.chime != Chime::None) d_->synth->trigger(chime);   // not again for a queued line
}

#else   // no Qt Multimedia: silent stubs

struct Audio::Impl {};
Audio::Audio(bool) : d_(std::make_unique<Impl>()) {}
Audio::~Audio() = default;
bool Audio::available() const { return false; }
void Audio::setMuted(bool) {}
void Audio::setVolumes(float, float, float) {}
bool Audio::muted() const { return false; }
void Audio::setDrive(float, float) {}
void Audio::setRcs(float) {}
void Audio::setServo(float) {}
void Audio::shot() {}
void Audio::hit() {}
void Audio::explosion() {}
void Audio::spawn() {}
void Audio::warning() {}
void Audio::alarm() {}
void Audio::coilgun() {}
void Audio::setWeaponSounds(int, int) {}
void Audio::impact(bool) {}
void Audio::say(VoiceLine, bool) {}

#endif
