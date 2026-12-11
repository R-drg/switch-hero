#include "vocal_lane.hpp"
#include "lang.hpp"
#include <algorithm>
#include <cmath>

namespace fret {
using namespace look;
namespace {
Style plain(float size, SDL_Color c) {
    Style s;
    s.face = Face::Body, s.size = size, s.top = s.bottom = c;
    return s;
}
Style stamp(float size, SDL_Color top, SDL_Color bottom) {
    Style s;
    s.face = Face::Stencil, s.size = size, s.top = top, s.bottom = bottom;
    s.outline = {0, 0, 0, 220}, s.outlineWidth = std::max(2.0f, size / 22), s.shear = .1f;
    return s;
}
SDL_Color ratingColor(int r) {
    static const SDL_Color colors[VocalRatings] = {
        {226, 32, 44, 255}, {255, 140, 50, 255}, {214, 216, 226, 255},
        {110, 210, 255, 255}, {168, 255, 62, 255}, {255, 214, 84, 255}};
    return colors[std::clamp(r, 0, VocalRatings - 1)];
}
double noteStart(const VocalNote &n) { return n.slide ? std::min(n.time, n.glideStart) : n.time; }
} // namespace

SDL_Color VocalLane::partColor(int part) {
    // The lead and the first harmony in sky blue, then orange and violet, so
    // three parts crossing each other stay apart.
    static const SDL_Color colors[VocalParts] = {
        {80, 196, 255, 255}, {80, 196, 255, 255}, {255, 156, 48, 255}, {196, 128, 255, 255}};
    return colors[std::clamp(part, 0, VocalParts - 1)];
}

void VocalLane::setup(const Song &s, bool h) {
    song = &s, harmonies = h;
    shown.clear();
    if (h) {
        for (int k = Harmony1; k <= Harmony3; ++k)
            if (!s.vocals[size_t(k)].empty())
                shown.push_back(k);
    } else
        shown.push_back(LeadVocals);
    std::vector<const VocalPart *> parts;
    for (int k : shown)
        parts.push_back(&s.vocals[size_t(k)]);
    // Harmonies chart their range shifts on HARM1.
    windows = pitchWindows(parts, s.vocals[size_t(h ? Harmony1 : LeadVocals)]);
    for (int k = 0; k < VocalParts; ++k) {
        auto &out = lines[size_t(k)];
        out.clear();
        for (const auto &l : s.vocals[size_t(k)].lines) {
            Line line;
            line.start = l.startTime, line.end = l.endTime;
            for (size_t i = 0; i < l.syllables.size(); ++i) {
                line.text += l.syllables[i].text;
                line.ends.push_back(line.text.size());
                line.starts.push_back(l.syllables[i].time);
                if (!l.syllables[i].joinNext && i + 1 < l.syllables.size())
                    line.text += ' ';
            }
            out.push_back(std::move(line));
        }
    }
}

bool VocalLane::drawLyrics(float x, float y, float w, float h, double time, int part, bool small, bool faded) const {
    const auto &ls = lines[size_t(std::clamp(part, 0, VocalParts - 1))];
    auto it = std::lower_bound(ls.begin(), ls.end(), time, [](const Line &l, double t) { return l.end <= t; });
    if (it == ls.end() || it->start - time > 2.5)
        return false;
    // The line being sung, or the next one shortly before it starts; then
    // the one after, smaller, as the originals show it.
    const float big = small ? 22 : std::min(32.0f, h * .52f), next = small ? 15 : std::min(21.0f, h * .32f);
    static std::string done, rest; // reused: nothing is allocated per frame
    for (int row = 0; row < 2 && it != ls.end(); ++row, ++it) {
        const Line &l = *it;
        const bool live = row == 0 && time >= l.start - .1 && !faded;
        float size = row == 0 ? big : next;
        if (const float width = measure(l.text, Face::Body, size); width > w - 40)
            size *= (w - 40) / width;
        size_t sung = 0;
        if (live)
            for (size_t i = 0; i < l.starts.size(); ++i)
                if (l.starts[i] <= time)
                    sung = l.ends[i];
        done.assign(l.text, 0, sung);
        rest.assign(l.text, sung, std::string::npos);
        const float width = measure(l.text, Face::Body, size), left = x + (w - width) / 2;
        const float ly = y + (row == 0 ? 0 : big + 6);
        if (!done.empty()) {
            auto lit = plain(size, ink::acid);
            lit.glow = alpha(ink::acid, .45f);
            text(left, ly, done, lit);
        }
        if (!rest.empty())
            text(left + measure(done, Face::Body, size), ly, rest,
                 plain(size, row == 0 ? (live ? SDL_Color{236, 238, 244, 255} : SDL_Color{170, 172, 184, 255})
                                      : ink::dim));
    }
    return true;
}

void VocalLane::draw(float x, float y, float w, float h, float lyricsBand, double time, double ui,
                     const VocalSinger *singers, size_t count) const {
    if (!song)
        return;
    const float nowX = x + std::min(250.0f, w * .2f);
    const double perSecond = (x + w - nowX) / ahead, behind = (nowX - x) / perSecond;
    auto X = [&](double t) { return nowX + float((t - time) * perSecond); };
    float low = 48, high = 72;
    laneRange(windows, time, low, high);
    const float top = y + 12, bottom = y + h - 12;
    auto Y = [&](float pitch) {
        const float u = std::clamp((pitch - low) / (high - low), -.03f, 1.03f);
        return bottom - u * (bottom - top);
    };
    const float tube = std::clamp((bottom - top) / (high - low) * 1.15f, 10.0f, 18.0f);
    bool power = false;
    for (size_t s = 0; s < count; ++s)
        power = power || (singers[s].session && singers[s].session->powerActive);

    // The lane: a dark strip of glass with chrome edges and faint staff lines
    // on every C and G, lit blue while overdrive burns.
    rect(x, y, w, h, power ? SDL_Color{8, 22, 40, 236} : SDL_Color{6, 6, 10, 232});
    rect(x, y, w, 2, {150, 154, 168, 200});
    rect(x, y + h - 2, w, 2, {150, 154, 168, 200});
    for (int p = int(std::ceil(low)); p <= int(std::floor(high)); ++p)
        if (p % 12 == 0 || p % 12 == 7)
            rect(x, Y(float(p)) - .5f, w, 1, {150, 160, 190, Uint8(p % 12 == 0 ? 34 : 16)});
    const VocalPart &lead = song->vocals[size_t(shown.empty() ? 0 : shown.front())];
    // Overdrive phrases glow across the lane; phrase ends are thin rules.
    for (const auto &ph : lead.phrases) {
        if (ph.endTime < time - behind || ph.time > time + ahead)
            continue;
        if (ph.overdrive)
            rect(std::max(x, X(ph.time)), y + 2, std::min(x + w, X(ph.endTime)) - std::max(x, X(ph.time)), h - 4,
                 alpha(ink::power, .1f));
        if (X(ph.endTime) > x && X(ph.endTime) < x + w)
            rect(X(ph.endTime), y + 2, 1, h - 4, {200, 204, 220, 40});
    }

    // Notes, the other parts' dimmed underneath the ones being sung.
    for (int pass = 0; pass < 2; ++pass)
        for (int k : shown) {
            const VocalSinger *singer = nullptr;
            for (size_t s = 0; s < count; ++s)
                if (singers[s].part == k)
                    singer = &singers[s];
            if ((singer != nullptr) != (pass == 1))
                continue;
            const auto &part = song->vocals[size_t(k)];
            // Parts nobody sings are thinner and faded, there to sing against.
            const SDL_Color base = singer ? partColor(k) : alpha(mix(partColor(k), {110, 110, 120, 255}, .5f), .4f);
            const float thick = singer ? tube : tube * .6f;
            auto first = std::lower_bound(part.notes.begin(), part.notes.end(), time - behind,
                                          [](const VocalNote &n, double t) { return n.end < t; });
            for (auto it = first; it != part.notes.end() && noteStart(*it) <= time + ahead; ++it) {
                const auto &n = *it;
                const size_t i = size_t(it - part.notes.begin());
                SDL_Color c = base;
                bool lit = false;
                if (singer && singer->session && n.end < time) {
                    // Behind the line, a note stays lit if it was sung, and greys if not.
                    const double length = n.end - noteStart(n);
                    lit = length > 0 && singer->session->noteCredit[i] / length > .5;
                    c = lit ? mix(base, ink::white, .35f) : SDL_Color{80, 82, 92, 220};
                }
                const bool od = singer && n.phrase >= 0 && size_t(n.phrase) < part.phrases.size() &&
                                part.phrases[size_t(n.phrase)].overdrive;
                if (od && !(n.end < time && !lit))
                    c = mix(c, ink::power, .45f);
                const float x0 = X(n.time), x1 = X(n.end), py = Y(n.pitch);
                if (n.talkie) {
                    // Spoken: a hollow bar, since there is no pitch to hit.
                    const float half = thick * .55f;
                    rect(x0, py - half, x1 - x0, 2, c);
                    rect(x0, py + half - 2, x1 - x0, 2, c);
                    rect(x0, py - half, 2, half * 2, c);
                    rect(x1 - 2, py - half, 2, half * 2, c);
                    rect(x0, py - half, x1 - x0, half * 2, alpha(c, .14f));
                    continue;
                }
                if (od && singer)
                    glow((x0 + x1) / 2, py, (x1 - x0) + 40, thick * 4, alpha(ink::power, .25f));
                // A tube of light: a dark rim, the colour, and a bright core.
                const SDL_Color rim = alpha(mix(c, {0, 0, 0, 255}, .6f), c.a / 255.0f);
                const float sx = n.slide ? std::max(x0, X(n.glideEnd)) : x0;
                for (int layer = 0; layer < 2; ++layer) {
                    const float t = layer ? thick : thick + 4;
                    const SDL_Color col = layer ? c : rim;
                    if (n.slide && n.glideEnd > n.glideStart)
                        thickLine(X(n.glideStart), Y(n.glideFrom), X(n.glideEnd), py, t * .8f, col);
                    if (x1 > sx) {
                        thickLine(sx, py, x1, py, t, col);
                        disc(sx, py, t / 2, t / 2, col, col, 14);
                        disc(x1, py, t / 2, t / 2, col, col, 14);
                    }
                }
                if (singer && x1 > sx)
                    thickLine(sx, py - thick * .16f, x1, py - thick * .16f, thick * .3f,
                              {255, 255, 255, Uint8(lit || n.end >= time ? 130 : 30)});
            }
            // Percussion: a drum head to tap on the mic.
            if (!singer)
                continue;
            for (size_t j = 0; j < part.percussion.size(); ++j) {
                const auto &pc = part.percussion[j];
                if (!pc.scored || pc.time < time - behind || pc.time > time + ahead)
                    continue;
                const bool hit = singer->session && singer->session->percussionDone[j];
                const float px = X(pc.time), py = y + h / 2;
                const SDL_Color head = hit ? ink::white : pc.time < time ? SDL_Color{80, 82, 92, 255} : SDL_Color{255, 196, 60, 255};
                if (hit && time - pc.time < .3)
                    glow(px, py, 70, 70, alpha(ink::acid, float(1 - (time - pc.time) / .3)));
                disc(px, py, 11, 11, head, mix(head, {0, 0, 0, 255}, .5f), 20);
                disc(px, py, 6, 6, mix(head, {0, 0, 0, 255}, .3f), head, 16);
            }
        }

    // The now-line, breathing a little so it reads as live.
    glow(nowX, y + h / 2, 30, h * 1.2f, alpha(power ? ink::power : ink::white, .2f + .06f * float(std::sin(ui * 4))));
    rect(nowX - 1.5f, y + 2, 3, h - 4, alpha(power ? ink::power : ink::white, .85f));

    // CLAP!: while a clap would deploy the singer's overdrive, the lane's
    // edges light up and the word pulses behind the now-line, where the
    // notes have gone by.
    if (count && singers[0].session && singers[0].session->canDeploy(time)) {
        const float pulse = .5f + .5f * float(std::sin(ui * 9));
        for (float edge : {y + 1, y + h - 1}) {
            glow(x + w / 2, edge, w * 1.2f, 44, alpha(ink::power, .45f + .3f * pulse));
            rect(x, edge - 1.5f, w, 3, alpha(mix(ink::power, ink::white, .4f), .7f + .3f * pulse));
        }
        const char *word = lang::tr("CLAP!");
        const float room = nowX - x - 50;
        auto st = stamp(std::min(36.0f, 36 * room / std::max(1.0f, measure(word, Face::Stencil, 36))) * (1 + .06f * pulse),
                        mix(ink::power, ink::white, .6f), ink::power);
        st.align = Align::Center, st.glow = alpha(ink::power, .5f + .3f * pulse), st.glowSpread = 1.3f;
        text(x + (nowX - x) * .45f, y + h / 2 - st.size * .55f, word, st);
    }

    for (size_t s = 0; s < count; ++s) {
        const auto &singer = singers[s];
        const VocalSession *session = singer.session;
        if (!session)
            continue;
        const auto &part = song->vocals[size_t(singer.part)];
        // The arrow sits in the octave of the note being sung (or the next).
        float ref = (low + high) / 2;
        auto at = std::lower_bound(part.notes.begin(), part.notes.end(), time,
                                   [](const VocalNote &n, double t) { return n.end < t; });
        if (at != part.notes.end() && !at->talkie)
            ref = targetPitch(*at, std::max(time, at->time));
        const float age = float(time - session->lastPitchAt);
        const bool singing = session->lastPitch >= 0 && age < .25f;
        const float arrowPitch = singing ? nearestOctave(session->lastPitch, ref) : ref;
        // The trail: the last second or so, each point in the octave of the
        // one after it, so the line never jumps an octave mid-note.
        if (singer.trail && singing) {
            const auto &tr = *singer.trail;
            float shown = arrowPitch, nextX = nowX, nextY = Y(arrowPitch);
            double nextT = session->lastPitchAt;
            for (size_t k = 0; k < tr.count; ++k) {
                const auto &[t, p] = tr.points[(tr.next + PitchTrail::capacity - 1 - k) % PitchTrail::capacity];
                if (t > session->lastPitchAt + 1e-6)
                    continue;
                if (t < time - behind)
                    break;
                const float px = X(t);
                if (p < 0 || nextT - t > .06) {
                    nextT = t, nextX = px, nextY = -1;
                    continue;
                }
                shown = nearestOctave(p, shown);
                const float py = Y(shown);
                const float fade = float(std::clamp(1 - (time - t) / behind, 0.0, 1.0));
                if (nextY >= 0)
                    thickLine(px, py, nextX, nextY, 4, alpha(singer.color, .75f * fade));
                nextT = t, nextX = px, nextY = py;
            }
        }
        const float ay = Y(arrowPitch), fade = singing ? 1 - std::max(0.0f, age - .1f) / .15f : .25f;
        const SDL_Color c = alpha(singer.color, std::clamp(fade, .25f, 1.0f));
        if (singing)
            glow(nowX, ay, 60, 60, alpha(singer.color, .6f * fade));
        quad({nowX - 22, ay - 13}, {nowX + 4, ay}, {nowX + 4, ay}, {nowX - 22, ay + 13}, c);
        quad({nowX - 17, ay - 6}, {nowX - 2, ay}, {nowX - 2, ay}, {nowX - 17, ay + 6}, {255, 255, 255, Uint8(200 * fade)});

        // The phrase meter, on the lane's left edge: how full this phrase is,
        // in the colour of the rating it is heading for.
        const int k = session->phraseAt(time);
        if (s == 0 && k >= 0 && time >= part.phrases[size_t(k)].time && session->phrases[size_t(k)].needed > 0) {
            const float f = float(std::min(1.0, session->fill(size_t(k))));
            int heading = 0;
            for (int r = VocalRatings - 1; r > 0; --r)
                if (f >= VocalSession::ratingFill[r] - 1e-6) {
                    heading = r;
                    break;
                }
            const float mx = x + 10, mh = h - 20;
            rect(mx, y + 10, 10, mh, {30, 30, 38, 230});
            rect(mx, y + 10 + mh * (1 - f), 10, mh * f, ratingColor(heading));
            if (f >= 1)
                glow(mx + 5, y + h / 2, 40, h, alpha(ratingColor(heading), .5f));
        }
        // The rating, popping up as each phrase ends.
        if (session->lastRated >= 0) {
            const auto &ph = session->phrases[size_t(session->lastRated)];
            const double since = time - ph.ratedAt;
            if (since >= 0 && since < 1.4 && ph.rating >= 0) {
                const float pop = 1 + .4f * std::pow(1 - std::min(float(since) * 5, 1.0f), 2.0f);
                const float a = std::min(1.0f, float(1.4 - since) * 3);
                const SDL_Color rc = ratingColor(ph.rating);
                auto st = stamp(34 * pop, alpha(mix(rc, ink::white, .3f), a), alpha(rc, a));
                st.align = Align::Center, st.glow = alpha(rc, .6f * a), st.glowSpread = 1.2f;
                text(nowX + 130, y + h * .5f - 17 * pop - 10 * float(since), lang::tr(ratingName(VocalRating(ph.rating))), st);
            }
        }
    }
    if (count && lyricsBand > 0) {
        rect(x, y + h, w, lyricsBand, {0, 0, 0, 150});
        // A harmony resting shows the lead line, faded, so the singer keeps their place.
        if (!drawLyrics(x, y + h + 6, w, lyricsBand - 8, time, singers[0].part, lyricsBand < 60, false) && harmonies &&
            singers[0].part != Harmony1)
            drawLyrics(x, y + h + 6, w, lyricsBand - 8, time, Harmony1, lyricsBand < 60, true);
    }
}
} // namespace fret
