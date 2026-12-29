// From the checkout: c++ -O2 -std=c++17 -Isource tools/perf_test/view_sweep.cpp
// source/world/{zone,collision}.cpp -o /tmp/views && /tmp/views <data>/zones [trace.csv]
// Use --bench in place of trace.csv for separate Old 30 host CPU timings.
// Measures world submissions, not GPU time. Load opportunities stay at 30 Hz
// for all modes. Each 120 deg/s orbit begins with a stationary warm interval.
// Old30 and Ref60 run the original Old profile. Loss and demotion counts
// compare each frame with that profile at the same cadence, so a publication
// one refresh later during a turn isn't mistaken for a profile regression.
// The peaks are resident bytes. The last column also checks pending reads
// against both hard limits before completeLoads() can release the old LOD.
#include "world/zone.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iterator>
#include <numeric>
#include <vector>

namespace tt::render { class Renderer {}; }
namespace tt::log { void write(const char*, ...) {} }

namespace {
using namespace tt::world;

struct View { int zone; const char* label; Vec3 feet; int far = 0; };
constexpr View views[] = {
    {2000, "HQ", {31.6f,15.5f,4}}, {2000, "Gags", {-81.5f,-86.8f,1}},
    {2000, "Hall", {75.7f,1,5}}, {2000, "Tree", {-38,31.6f,1}},
    {2000, "Center", {0,0,1}}, {1000, "Dock", {-115,-28,6}},
    {1000, "Water", {-22,105,3}}, {2100, "Silly", {-130,-115,.5f}},
    {2200, "Loopy", {-471,-116,0}}, {2300, "Punch", {360,16,-.5f}},
    {3000, "Brrrgh", {-42,-33,3}}, {4000, "Melody", {38,-10,-12}},
    {5000, "Garden", {114,-1,0}}, {9000, "Dream", {-28,75,-10}},
    {11000, "Sell", {-1,-285,1},900}, {12000, "Cash", {122,-529,-48},2000},
};
struct Mode { const char* label; bool newer; int rate; bool baseline=false, constrained=false; };
constexpr Mode modes[] = {
    {"Old30",false,30,true}, {"Ref60",false,60,true}, {"Old60",false,60},
    {"Low60",false,60,false,true}, {"New30",true,30}, {"New60",true,60}
};

// Independently sum the actual starred chunks in Zone::draw's plan, using
// TZ v2/v3 near/far batch and triangle counts. Ignore empty placeholders.
struct Chunk {
    uint32_t prefix[7], draws, tris;
    float lo[3], hi[3];
    uint32_t rest[9], farDraws, farTris;
    // Fixed 48-unit foreground. Test the box against the actual orbit's
    // frustum, not the streamer's larger prefetch cone. A lost submission
    // outside that frustum cannot create a visible hole.
    bool foreground(Vec3 p, Vec3 eye, float angle) const {
        const float xyz[] = {p.x, p.y, p.z};
        float d2 = 0;
        for (int k=0;k<3;k++) {
            const float d = xyz[k] - std::clamp(xyz[k],lo[k],hi[k]);
            d2 += d*d;
        }
        if (d2 > 48*48) return false;
        const float cs=std::cos(angle), sn=std::sin(angle);
        const float tanV=std::tan(tt::render::kTopFovYDeg*3.14159265f/360);
        unsigned outside=31;
        for (int k=0;k<8;k++) {
            const float x=(k&1?hi[0]:lo[0])-eye.x, y=(k&2?hi[1]:lo[1])-eye.y;
            const float height=(k&4?hi[2]:lo[2])-eye.z;
            const float ahead=x*cs+y*sn, right=x*sn-y*cs;
            const float depth=(10*ahead-2*height)/std::sqrt(104.f);
            const float up=(2*ahead+10*height)/std::sqrt(104.f);
            const float v=depth*tanV, h=v*400/240;
            outside &= (depth<1) | ((right>h)<<1) | ((right< -h)<<2) | ((up>v)<<3) | ((up< -v)<<4);
        }
        return !outside;
    }
};
static_assert(sizeof(Chunk)==104);

struct Frame {
    std::array<char,Zone::kMaxChunks> shown{}; // 0 missing, 1 far, 2 near
    unsigned draws=0, tris=0, missing=0, skipped=0, near=0, chunks=0;
};
Frame capture(const Zone& zone, const Chunk* chunks) {
    char plan[4096];
    zone.describePlan(plan,sizeof(plan));
    Frame f;
    for (const char* p=std::strchr(plan,':');p;p=std::strchr(p+1,':')) {
        const char* start=p;
        while (start>plan && start[-1]!=' ') --start;
        int id=std::atoi(start);
        if (id<0 || id>=zone.numChunks()) std::abort();
        const Chunk& c=chunks[id];
        if (!c.draws && !c.farDraws) continue;
        if (p[1]=='x') { ++f.missing; continue; }
        if (p[4]!='*') { ++f.skipped; continue; }
        const bool near=p[1]=='0';
        f.shown[id]=near?2:1;
        f.draws+=near?c.draws:c.farDraws;
        f.tris+=near?c.tris:c.farTris;
        f.near+=near;
        ++f.chunks;
    }
    return f;
}

struct Stats {
    std::vector<unsigned> draws, tris;
    unsigned missing=0, skipped=0, peakGeom=0, peakTex=0, near=0, chunks=0;
    unsigned lost=0, closeLost=0, closeLower=0, lower=0, mismatch=0;
    unsigned overBudget=0;
    void add(const Zone& z,const Frame& f) {
        draws.push_back(f.draws);
        tris.push_back(f.tris);
        missing+=f.missing; skipped+=f.skipped;
        peakGeom=std::max(peakGeom,z.geometryBytes());
        peakTex=std::max(peakTex,z.textureBytes());
        overBudget+=!z.withinStreamingBudget();
        near+=f.near; chunks+=f.chunks;
        mismatch+=f.tris!=z.triangles() || f.draws!=z.drawCalls();
    }
    void compare(const Frame& f,const Frame& ref,const Chunk* chunks,int n,Vec3 feet,Vec3 eye,float angle) {
        for (int i=0;i<n;i++) {
            if (ref.shown[i]<=f.shown[i]) continue;
            if (!f.shown[i]) { ++lost; closeLost+=chunks[i].foreground(feet,eye,angle); }
            else { ++lower; closeLower+=chunks[i].foreground(feet,eye,angle); }
        }
    }
    void show(const char* label,const Mode& mode) {
        std::printf("%-7s %s %4zu",label,mode.label,tris.size());
        for (auto* v : {&draws,&tris}) {
            std::sort(v->begin(),v->end());
            std::printf(" %6.0f/%5u/%5u",std::accumulate(v->begin(),v->end(),0.0)/v->size(),
                        (*v)[(v->size()*95-1)/100],v->back());
        }
        std::printf(" %5.1f %5.2f %5u/%5u %5u/%5u %5u/%5u %5u/%5u %4u %4u\n",
            100.*near/chunks,double(chunks)/tris.size(),peakGeom>>10,peakTex>>10,
            missing,skipped,lost,closeLost,lower,closeLower,mismatch,overBudget);
    }
};

// Keep validation, file reads and diagnostic formatting out of both timers.
// Compare traces with the normal sweep before interpreting any CPU difference.
uint64_t threadNs() {
    timespec t{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t)) {
        std::perror("thread CPU clock");
        std::exit(1);
    }
    return uint64_t(t.tv_sec)*1000000000 + t.tv_nsec;
}

int benchmark(const char* dir) {
    constexpr int steps=90, repeats=20, frames=steps*repeats;
    uint64_t cameraNs=0, zoneNs=0;
    tt::render::setActiveQuality(false);
    std::puts("Old30   camera ns/cast   zone ns/frame   load requests   detail reloads");
    for (const auto& view : views) {
        tt::render::setPlaceFar(view.far);
        char path[1024];
        std::snprintf(path,sizeof(path),"%s/%d.tz",dir,view.zone);
        Zone zone;
        if (!zone.load(path)) {
            std::fprintf(stderr,"%s: %s\n",path,zone.error());
            return 1;
        }
        zone.setRetainBudget(2u<<20,6u<<20);
        tt::render::Renderer renderer;
        const Vec3 p=view.feet, head{p.x,p.y,p.z+3};
        Vec3 delta[steps], ideal[steps], eye[steps], target[steps];
        for (int i=0;i<steps;++i) {
            const float a=i*(6.283185307f/steps);
            delta[i]={10*std::cos(a),10*std::sin(a),-2};
            ideal[i]={p.x-delta[i].x,p.y-delta[i].y,p.z+5};
        }
        float fraction[steps];
        const auto start=threadNs();
        for (int n=0;n<repeats;++n)
            for (int i=0;i<steps;++i)
                if (!zone.collision().cameraSphereCast(head,ideal[i],1.75f,&fraction[i])) fraction[i]=1;
        const auto camera=threadNs()-start;
        for (int i=0;i<steps;++i) {
            const Vec3 d=delta[i];
            const float t=fraction[i];
            eye[i]={p.x-t*d.x,p.y-t*d.y,head.z+2*t};
            target[i]={eye[i].x+d.x,eye[i].y+d.y,eye[i].z-2};
        }
        auto frame=[&](int i) {
            zone.setCamera(eye[i],target[i]);
            zone.completeLoads();
            if (!zone.update(p) || zone.currentCell()<0) {
                std::fprintf(stderr,"%s failed at step %d: %s\n",view.label,i,zone.error());
                std::exit(1);
            }
            zone.draw(renderer,eye[i],tt::render::activeQuality().drawDistance);
        };
        frame(0);
        zone.warmAround(p,tt::render::baseQuality().drawDistance*1.35f);
        for (int i=1;i<steps;++i) frame(0);
        const auto ready=threadNs();
        for (int n=0;n<repeats;++n)
            for (int i=0;i<steps;++i) frame(i);
        const auto plan=threadNs()-ready;
        cameraNs+=camera;
        zoneNs+=plan;
        std::printf("%-7s %14.2f %15.2f %15u %16u\n",view.label,double(camera)/frames,
                    double(plan)/frames,zone.loadsQueued(),zone.detailReloads());
    }
    constexpr auto total=frames*std::size(views);
    std::printf("Total   %14.2f %15.2f over %zu frames\n",double(cameraNs)/total,double(zoneNs)/total,total);
    return 0;
}

void sweep(const char* dir,const View& view,const Mode& mode,Stats& all,Frame* ref,FILE* trace) {
    tt::render::setActiveQuality(mode.newer,mode.rate==60 && !mode.baseline,mode.constrained);
    tt::render::setPlaceFar(view.far);
    char path[1024];
    std::snprintf(path,sizeof(path),"%s/%d.tz",dir,view.zone);
    Zone zone;
    if (!zone.load(path)) {
        std::fprintf(stderr,"%s: %s\n",path,zone.error());
        std::exit(1);
    }
    FILE* file=std::fopen(path,"rb");
    uint32_t header[16];
    Chunk chunks[Zone::kMaxChunks];
    if (zone.version()<2 || !file || std::fread(header,sizeof(header),1,file)!=1 ||
        header[3]!=unsigned(zone.numChunks()) || header[3]>Zone::kMaxChunks ||
        std::fseek(file,header[7],SEEK_SET) || std::fread(chunks,sizeof(Chunk),header[3],file)!=header[3]) {
        std::fprintf(stderr,"Cannot measure the v2/v3 chunks in %s\n",path);
        std::exit(1);
    }
    std::fclose(file);
    zone.setRetainBudget((mode.newer?3u:2u)<<20,(mode.newer?7u:6u)<<20);
    tt::render::Renderer renderer;
    const Vec3 p=view.feet;
    const int stride=mode.rate/30;
    Stats stats;
    for (int frame=-90*stride;frame<90*stride;++frame) {
        const float a=std::max(frame,0)*(6.283185307f/(90*stride));
        // Keep the orbit clear of walls with the player's lens radius.
        // Hold the same viewing direction even if the boom collapses to zero.
        const float dx=10*std::cos(a), dy=10*std::sin(a);
        const Vec3 head{p.x,p.y,p.z+3}, ideal{p.x-dx,p.y-dy,p.z+5};
        float t=1;
        if (!zone.collision().cameraSphereCast(head,ideal,1.75f,&t)) t=1;
        const Vec3 eye{p.x-t*dx,p.y-t*dy,head.z+2*t};
        zone.setCamera(eye,{eye.x+dx,eye.y+dy,eye.z-2});
        if (frame%stride==0) zone.completeLoads();
        if (!zone.update(p) || zone.currentCell()<0) {
            std::fprintf(stderr,"%s %s: %s, cell %d\n",view.label,mode.label,zone.error(),zone.currentCell());
            std::exit(1);
        }
        if (frame==-90*stride) zone.warmAround(p,tt::render::baseQuality().drawDistance*1.35f);
        if (frame<0) {
            if (!zone.withinStreamingBudget()) {
                std::fprintf(stderr,"%s %s exceeded the streaming budget during warmup at %d\n",view.label,mode.label,frame);
                std::exit(1);
            }
            continue;
        }
        zone.draw(renderer,eye,tt::render::activeQuality().drawDistance);
        const Frame f=capture(zone,chunks);
        if (!f.draws || !f.tris || f.draws>150 || f.tris>15000 || f.shown[zone.currentCell()]!=2) {
            std::fprintf(stderr,"%s %s %d deg: %u draws %u triangles, underfoot mesh %d\n",
                         view.label,mode.label,frame*4/stride,f.draws,f.tris,f.shown[zone.currentCell()]);
            std::exit(1);
        }
        if (mode.baseline) ref[frame]=f;
        for (Stats* s : {&stats,&all}) {
            s->add(zone,f);
            s->compare(f,ref[frame],chunks,zone.numChunks(),p,eye,a);
        }
        if (trace) {
            char plan[4096];
            zone.describePlan(plan,sizeof(plan));
            std::fprintf(trace,"%s,%s,%d,%u,%u,%u,%u,%u,%u,%u,%u,%s\n",view.label,mode.label,frame*4/stride,
                         f.draws,f.tris,f.near,f.chunks,f.missing,f.skipped,zone.geometryBytes(),zone.textureBytes(),plan);
        }
    }
    stats.show(view.label,mode);

    // Switch rates during streaming, then remain stationary at each setting.
    // In particular a courtyard keeps the same far plane and a pressure
    // change keeps the same horizon. Either must still refresh detail.
    if (!mode.baseline || mode.rate!=60) return;
    const int cell=zone.currentCell();
    uint16_t ids[Zone::kMaxChunks+1], current[Zone::kMaxChunks+1];
    const int count=zone.visibleZones(ids,Zone::kMaxChunks+1);
    const Vec3 eye{p.x-10,p.y,p.z+5};
    zone.setCamera(eye,{p.x,p.y,p.z+3});
    for (int tick=0;tick<500;++tick) {
        const int step = tick<80 ? (tick/5)%4 : ((tick-80)/105)%4;
        tt::render::setActiveQuality(false,step!=0,step==2);
        tt::render::setPlaceFar(view.far);
        if (tick%3==0) zone.completeLoads();
        if (!zone.update(p) || zone.currentCell()!=cell ||
            zone.visibleZones(current,Zone::kMaxChunks+1)!=count ||
            !std::equal(ids,ids+count,current)) {
            std::fprintf(stderr,"%s changed network interests after rate switch at %d\n",view.label,tick);
            std::exit(1);
        }
        zone.draw(renderer,eye,tt::render::activeQuality().drawDistance);
        const Frame live=capture(zone,chunks);
        if (!zone.withinStreamingBudget() || live.shown[cell]!=2 || live.draws>150 || live.tris>Zone::kTriangleBudget ||
            live.draws!=zone.drawCalls() || live.tris!=zone.triangles()) {
            std::fprintf(stderr,"%s invalid rate switch at %d\n",view.label,tick);
            std::exit(1);
        }
    }
}
}

int main(int argc,char** argv) {
    if (argc<2 || argc>3) return 2;
    if (argc==3 && !std::strcmp(argv[2],"--bench")) return benchmark(argv[1]);
    FILE* trace=argc==3?std::fopen(argv[2],"w"):nullptr;
    if (argc==3 && !trace) return 2;
    if (trace) std::fprintf(trace,"view,mode,degrees,draws,triangles,near,chunks,missing,skipped,geometry,texture,plan\n");
    std::puts("view    mode     n   draws avg/p95/max  tris avg/p95/max near% chunk geom/tex KiB miss/ skip  lost/close lower/close diff over");
    Stats all[std::size(modes)];
    for (const auto& view : views) {
        Frame ref30[90],ref60[180];
        for (size_t m=0;m<std::size(modes);m++)
            sweep(argv[1],view,modes[m],all[m],modes[m].rate==30?ref30:ref60,trace);
    }
    bool failed=false;
    for (size_t m=0;m<std::size(modes);m++) {
        all[m].show("Total",modes[m]);
        if (all[m].closeLost || all[m].mismatch || all[m].overBudget) failed=true;
    }
    if (trace) std::fclose(trace);
    return failed ? 1 : 0;
}
