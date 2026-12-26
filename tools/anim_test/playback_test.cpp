#include "world/toon_playback.h"
#include "world/toon_emote.h"
#include "ui/speedchat_data.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using namespace tt::world;
bool near(float a,float b) { return std::fabs(a-b)<.0001f; }

// Original unconditional remainders for valid looping clips. Check exact
// interpolation, including the shorter final interval of odd source lengths.
static ClipSample referenceLoop(float time, float fps, uint32_t frames, float period) {
    double f;
    if (period>0) {
        float t=std::fmod(time,period);
        if (t<0) t+=period;
        f=t*fps;
        const float last=(frames-1)/fps;
        if (t>=last && period>last) f=frames-1+(t-last)/(period-last);
    } else {
        f=std::fmod(static_cast<double>(time)*fps,static_cast<double>(frames));
        if (f<0) f+=frames;
    }
    f=std::fmod(f,static_cast<double>(frames));
    const auto a=static_cast<uint32_t>(f);
    return {a,(a+1)%frames,static_cast<float>(f-a)};
}

static void checkLoopRates() {
    ToonPlayback p;
    for (float duration : {1.f, 16/24.f, 49/24.f}) {
        for (float speed : {1.f, -1.f, 0.9f, -1.2f}) {
            for (int i = 0; i < 90; ++i) {
                p.begin(ClipMode::Loop, 0, -1, speed, i/30.f);
                const float time = p.sample(duration);
                const auto token = p.token;
                p.setLoopRate(-speed, duration);
                assert(p.token == token && p.rate == -speed);
                assert(near(std::remainder(p.sample(duration) - time, duration), 0));
                p.update(1/30.f);
                assert(near(std::remainder(p.sample(duration) - time + speed/30.f, duration), 0));
            }
        }
    }
    p.begin(ClipMode::Loop, 1, 2, 1, 1.25f);
    p.setLoopRate(-1, 5);
    assert(p.sample(5) == 1.25f);
    p.update(.25f);
    assert(p.sample(5) == 1.f);
    p.setLoopRate(1, 5);
    assert(p.sample(5) == 1.f);
    p.setLoopRate(INFINITY, 5);
    assert(p.rate == 1 && p.sample(5) == 1.f);
    for (ClipMode mode : {ClipMode::Hold, ClipMode::Once}) {
        p.begin(mode, 0, 1, 1, 0.25f);
        const float time = p.sample(1);
        p.setLoopRate(-1, 1);
        assert(p.rate == 1 && p.sample(1) == time && p.elapsed == 0.25f);
    }
}

static void checkLoopSamples() {
    int checks=0;
    for (uint32_t n : {2u,8u,12u,25u,46u,99u,4096u}) {
        for (float fps : {12.f,24.f,29.97f,240.f}) {
            const float end=n/fps;
            for (float period : {0.f,end,(n-.5f)/fps,end*1.23f,end*.75f}) {
                auto check=[&](float time) {
                    auto ref=referenceLoop(time,fps,n,period);
                    auto got=clipSample(time,fps,n,true,period);
                    assert(got.a==ref.a && got.b==ref.b);
                    assert(!std::memcmp(&ref.blend,&got.blend,sizeof(float)));
                    ++checks;
                };
                for (int i=-500;i<=500;++i) check(i/30.f);
                for (float t : {-1e38f,-period,-end,-0.f,(n-1)/fps,end,period,1e38f}) {
                    check(t);
                    check(std::nextafter(t,-INFINITY));
                    check(std::nextafter(t,INFINITY));
                }
            }
        }
    }
    std::printf("PASS %d exact looping key and blend comparisons\n",checks);
}

static void checkDurations() {
    // Reference the generated counts independently, including missing clips,
    // the part-specific takes, and the maximum used for unknown parts.
    for (int i = 0; i < kAnimCount; ++i) {
        const auto clip = static_cast<ToonAnim>(i);
        uint16_t longest = 0;
        for (const auto& row : kToonSourceTiming)
            if (row.frames[i] > longest) longest = row.frames[i];
        assert(toonDuration(clip) == longest / 24.0f);
        assert(toonDuration(clip, "other") == longest / 24.0f);
        for (const auto& row : kToonSourceTiming) {
            char key[32];
            std::snprintf(key, sizeof(key), "%s500", row.prefix);
            assert(toonDuration(clip, key) == (row.frames[i] ? row.frames[i] : longest) / 24.0f);
        }
    }
    assert(toonDuration(kAnimCount) == 0);
}

int main() {
    checkDurations();
    checkLoopSamples();
    checkLoopRates();
    static_assert(kAnimCount==67 && kAnimWave==4,"IDs");
    ToonPlayback p;
    p.begin(ClipMode::Once,.45f,-1,1,.5f);
    assert(near(p.sample(40/24.0f),.95f) && !p.finished(40/24.0f));
    p.update(10);assert(p.finished(40/24.0f) && near(p.sample(40/24.0f),40/24.0f));
    auto s=clipSample(100,12,20,false);assert(s.a==19 && s.b==19 && s.blend==0);
    // The last index cannot always be represented by a float.
    s=clipSample(1e38f,12,UINT32_MAX,false);
    assert(s.a==UINT32_MAX-1 && s.b==s.a && s.blend==0);
    for (bool loop : {false,true}) {
        s=clipSample(-.25f,12,0,loop);
        assert(!s.a && !s.b && !s.blend);
    }
    p.begin(ClipMode::Once,0,2,-2,.25f);assert(near(p.sample(5),1.5f));
    p.update(2);assert(near(p.sample(5),0) && p.finished(5));
    p.begin(ClipMode::Once,2,0,1,.5f);assert(near(p.sample(5),1.5f));
    p.begin(ClipMode::Loop,1,2,1,1.25f);assert(near(p.sample(5),1.25f));
    p.begin(ClipMode::Hold,3/24.0f,-1,0);p.update(99);assert(near(p.sample(5),.125f) && !p.finished(5));
    s=clipSample(.125f,12,10,false);assert(s.a==1 && s.b==2 && near(s.blend,.5f));
    s=clipSample(1e38f,240,1,true,.001f);assert(s.a==0 && s.b==0);
    s=clipSample(1e38f,240,10,true);assert(s.a<10 && s.b<10);
    s=clipSample(-.01f,12,10,true);assert(s.a==9 && s.b==0);
    s=clipSample(2.02f,12,25,true,49/24.0f);assert(s.a==24 && s.b==0 && s.blend>.4f);
    s=clipSample(49/24.0f,12,25,true,49/24.0f);assert(s.a==0);
    assert(near(clipElapsed(20,UINT32_MAX-979),1));
    assert(clipElapsed(100,200)==0);
    p.begin(ClipMode::Once,0,2,1,clipElapsed(5000,4000));assert(near(p.sample(2),1));
    const auto token=p.token;p.begin(ClipMode::Once,0,2,1);assert(p.token==token+1 && p.elapsed==0);
    for(int id=0;id<25;id++) {
        assert(validEmote(id));
        for(int i=0;i<100;i++) { const auto pose=emotePose(id,emoteDuration(id)*i/100);assert(pose.clip>=0 && pose.clip<51 && std::isfinite(pose.time)); }
    }
    assert(!validEmote(-1) && !validEmote(25));
    assert(emotePose(16,0).body==false && emotePose(19,0).body==false);
    assert(emotePose(13,0,true).clip==kAnimCurtsy && emotePose(13,0,false).clip==kAnimBow);
    assert(emotePose(24,1).loop && near(emotePose(24,1).time,10));
    assert(near(emoteDuration(7),94/24.0f));assert(near(emoteDuration(15),20/18.0f));
    assert(near(headGesture(.95f,true),0) && near(headGesture(.95f,false),0));
    int menu=-1,emotes=0;
    for(int i=0;i<tt::sc::kNumMenus;i++) if(!std::strcmp(tt::sc::kMenus[i].title,"EMOTIONS")) menu=i;
    assert(menu>=0);
    const auto& m=tt::sc::kMenus[menu];
    for(int i=0;i<m.numItems;i++) {const auto& item=tt::sc::kItems[m.firstItem+i];assert(item.value==65535 && item.emote>=0 && item.emote<25 && item.emote!=16);++emotes;}
    assert(emotes==24);
    std::puts("PASS playback: forward/reverse/subrange/hold/restart, source-period loops, timestamp wrap/seek, 25 emotes and menu IDs");
}
