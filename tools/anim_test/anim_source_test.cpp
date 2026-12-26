// Exercise both readers against the same TTA bytes and an instrumented host allocator.
#include "render/anim.h"
#include "world/toon_playback.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

using tt::render::Anim;
using tt::render::AnimSource;
static unsigned allocations, samples;
void* linearAlloc(size_t n) { ++allocations; return std::malloc(n); }
void linearFree(void* p) { std::free(p); }
namespace tt::mem { void linearLock() {} void linearUnlock() {} }
namespace tt::log { void write(const char*, ...) {} }

template<class T>
static void put(u8* p, T value) { std::memcpy(p, &value, sizeof(value)); }

static void checkIdentity(const Anim& anim, u32 a, u32 b) {
    C3D_Mtx m{};
    anim.attach(a,b,.5f,&m);
    assert(m.r[0].x==1 && !m.r[0].y && !m.r[0].z && !m.r[0].w);
    assert(!m.r[1].x && m.r[1].y==1 && !m.r[1].z && !m.r[1].w);
    assert(!m.r[2].x && !m.r[2].y && m.r[2].z==1 && !m.r[2].w);
    assert(!m.r[3].x && !m.r[3].y && !m.r[3].z && m.r[3].w==1);
}

static void checkEdges() {
    // Unaligned input, four keys, two vertices per key and four attachments.
    constexpr size_t size = 256 + 4 * 48;
    u8 blob[size+1]{};
    u8* data = blob+1;
    std::memcpy(data,"TTA1",4);
    put<u16>(data+4,1); put<u16>(data+6,1); put<u32>(data+8,2); put<u16>(data+12,4);
    for (int i=16;i<=28;i+=4) put<float>(data+i,1);
    put<u32>(data+44,128); put<u32>(data+48,16); put<u32>(data+52,256);
    for (int i=0;i<4;i++) data[128+i*16]=u8(i);
    for (int key=0;key<4;++key)
        for (int i=0;i<12;++i) put<float>(data+256+key*48+i*4,float(key*16+i));
    AnimSource source;
    Anim window;
    assert(!window.frame(0));
    checkIdentity(window,0,0);
    put<u16>(data+12,0);
    assert(!source.bind(data,size,2));
    put<u16>(data+12,4);
    float t=0;
    assert(!source.ready() && !window.windowBlend(0,true,&t));
    assert(!source.bind(nullptr,size,2) && !source.bind(data,size,1));
    for (size_t n=0;n<size;n++) assert(!source.bind(data,n,2));
    put<float>(data+size-4,NAN);
    assert(!source.bind(data,size,2));
    put<float>(data+size-4,59);
    put<u32>(data+52,UINT32_MAX);
    assert(!source.bind(data,size,2));
    put<u32>(data+52,256);
    assert(source.bind(data,size,2) && source.ready());
    assert(window.reserveWindow(1) && !window.readMemory(source,0,true));
    assert(window.reserveWindow(2));
    assert(window.readMemory(source,0.25f,true));
    assert(window.windowBlend(0.75f,true,&t) && t==0.75f);
    assert(!window.windowMatches(1.25f,true,&t));
    assert(window.windowBlend(1.25f,true,&t) && t==1);
    assert(window.windowBlend(-0.25f,true,&t) && t==0);
    assert(!window.windowBlend(2.25f,true,&t));
    assert(window.readMemory(source,3.5f,true));
    assert(window.windowBlend(0.25f,true,&t) && t==1);
    // The resident pair spans source keys 3 and 0, including all 12 matrix components.
    assert(!window.frame(2) && !window.frame(UINT32_MAX));
    checkIdentity(window,0,2);
    checkIdentity(window,UINT32_MAX,1);
    auto checkPose = [&](float weight, float base) {
        C3D_Mtx m;
        window.attach(0,1,weight,&m);
        for (int row=0;row<3;++row) {
            const auto& r=m.r[row];
            float x=base+4*row;
            assert(r.x==x && r.y==x+1 && r.z==x+2 && r.w==x+3);
        }
        assert(!m.r[3].x && !m.r[3].y && !m.r[3].z && m.r[3].w==1);
    };
    checkPose(.25f,36);
    checkPose(-1,48);
    checkPose(NAN,48);
    checkPose(2,0);
    assert(window.readMemory(source,2.5f,false));
    assert(window.windowBlend(3.25f,false,&t) && t==1);
    assert(window.readMemory(source,3.5f,false));
    assert(window.windowBlend(2.75f,false,&t) && t==0);
    // A Toon can mix part timings. One request must resolve again when
    // any of fps, source key count or source period changes, even after
    // a failed match. Never reuse a prior window's key identity.
    Anim::WindowQuery query(1.75f,true);
    assert(!window.windowMatches(query,&t));
    auto checkTiming = [&](uint16_t count, float fps, float period) {
        source.clear();
        put<u16>(data+12,count);
        put<float>(data+16,fps);
        assert(source.bind(data,size,2));
        const auto expected=tt::world::clipSample(1.75f,fps,count,true,period);
        assert(window.readMemory(source,query,period));
        assert(*static_cast<const u8*>(window.frame(0))==expected.a);
        assert(*static_cast<const u8*>(window.frame(1))==expected.b);
        assert(window.windowMatches(query,&t) && t==expected.blend);
        assert(window.windowBlend(query,&t) && t==expected.blend);
    };
    checkTiming(4,1,4);
    checkTiming(2,1,4);
    checkTiming(2,1,1.5f);
    checkTiming(2,2,1.5f);
    checkTiming(4,2,1.5f);
    checkTiming(4,1,0);
    source.clear();
    put<u16>(data+12,2);
    assert(source.bind(data,size,2) && window.readMemory(source,0,true));
    assert(window.windowBlend(1.75f,true,&t) && t==0.25f);
    source.clear();
    data[128]=42; data[144]=43;
    assert(*static_cast<const u8*>(window.frame(0))==0 && *static_cast<const u8*>(window.frame(1))==1);
    assert(!window.readMemory(source,0,true) && !window.loaded());
    assert(source.bind(data,size,2));
    assert(!source.bind(data,1,2) && !source.ready());
    assert(!window.frame(0));
    checkIdentity(window,0,1);
    put<u16>(data+6,0);
    assert(source.bind(data,size,2) && window.readMemory(source,0,true));
    checkIdentity(window,0,1);
}

static void checkClip(const char* path) {
    FILE* file=std::fopen(path,"rb");
    assert(file && !std::fseek(file,0,SEEK_END));
    const long n=std::ftell(file);
    assert(n>=64 && !std::fseek(file,0,SEEK_SET));
    std::vector<u8> bytes(n);
    assert(std::fread(bytes.data(),1,n,file)==bytes.size());
    u32 vertices,offset;
    u16 frames;
    float fps;
    std::memcpy(&vertices,bytes.data()+8,4);
    std::memcpy(&frames,bytes.data()+12,2);
    std::memcpy(&fps,bytes.data()+16,4);
    std::memcpy(&offset,bytes.data()+44,4);
    AnimSource source;
    Anim disk,ram;
    assert(source.bind(bytes.data(),bytes.size(),vertices));
    assert(disk.reserveWindow(vertices) && ram.reserveWindow(vertices));
    const auto before=allocations;
    const auto compare=[&](float time, bool loop, float period) {
        assert(disk.readWindow(file,time,loop,vertices,period));
        assert(ram.readMemory(source,time,loop,period));
        const auto ref=tt::world::clipSample(time,fps,frames,loop,period);
        float a,b;
        assert(disk.windowMatches(time,loop,&a) && ram.windowMatches(time,loop,&b) && a==b && b==ref.blend);
        assert(ram.windowBlend(time,loop,&b) && b==a);
        assert(!std::memcmp(ram.posScale(),disk.posScale(),12));
        assert(!std::memcmp(ram.posOffset(),disk.posOffset(),12));
        assert(!std::memcmp(ram.frame(0),disk.frame(0),vertices*16));
        assert(!std::memcmp(ram.frame(0),bytes.data()+offset+ref.a*vertices*8,vertices*8));
        assert(!std::memcmp(ram.frame(1),bytes.data()+offset+ref.b*vertices*8,vertices*8));
        assert(ram.hasAttach()==disk.hasAttach());
        if (ram.hasAttach()) {
            C3D_Mtx x,y;
            ram.attach(0,1,b,&x); disk.attach(0,1,a,&y);
            assert(!std::memcmp(&x,&y,sizeof(x)));
        }
        ++samples;
    };
    for (int i=-1;i<=frames;i++) compare((i+0.25f)/fps,true,(frames-0.5f)/fps);
    compare(-4,false,0);
    compare(frames/fps,false,0);
    assert(before==allocations);
    std::fclose(file);
}

int main(int argc, char** argv) {
    checkEdges();
    for (int i=1;i<argc;i++) checkClip(argv[i]);
    std::printf("PASS animation source edges, %u key pairs in %d clips\n",samples,argc-1);
}
