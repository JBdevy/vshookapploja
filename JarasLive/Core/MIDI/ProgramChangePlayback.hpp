#pragma once
#include "../Tracks/Track.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace jaras {
// Shared by the Windows MIDI worker and CoreMIDI. Each playback head has its
// own cursor; transport jumps send only a cue at the destination, never skipped cues.
class ProgramChangeCursor {
    // Absorbs rounding: a cue sent this early is not due again on the next step.
    static constexpr double reach=.00000001;
    double previous=0;
    bool wasRunning=false;
public:
    void stop() { wasRunning=false; }
    template<class Send> void advance(const std::vector<ProgramChangeMarker>& markers,
                                     double at,bool running,bool jumped,Send&& send) {
        if(!running || !std::isfinite(at)) {stop();return;}
        const bool restart=!wasRunning || jumped || at<previous-.002;
        double from=restart?at-.000001:previous+reach;
        wasRunning=true;
        if(!restart && at<previous)return;
        previous=at;
        for(const auto& marker:markers)
            if(marker.position>from && marker.position<=at+reach)send(marker);
    }
};
// Runs one playback head between transport samples. A scheduled loop or region
// jump is followed at its own boundary, so a cue at the destination is never
// skipped and a cue at the abandoned boundary is never sent.
class ProgramChangeHead {
    static constexpr double tolerance=.08, beforeBoundary=.000002;
    ProgramChangeCursor cursor;
    double position=0, clock=0, boundary=std::numeric_limits<double>::infinity(), destination=0;
    double foldedAt=0, shift=0;
    bool running=false, jumped=false, folded=false;
public:
    void stop() { running=false; folded=false; boundary=std::numeric_limits<double>::infinity(); cursor.stop(); }
    // jumpAt/jumpTo describe the next scheduled jump; pass infinity without one.
    void update(double at,bool play,double now,bool continuous=false,
                double jumpAt=std::numeric_limits<double>::infinity(),double jumpTo=0) {
        const double predicted=position+(running?now-clock:0);
        if(folded && play && running && at<foldedAt && std::abs(at-(predicted+shift))<std::abs(at-predicted)) {
            // This sample was taken before the jump that was already followed.
            position=at-shift;clock=now;return;
        }
        if(!continuous && (running!=play || std::abs(at-predicted)>tolerance))jumped=true;
        position=at;clock=now;running=play;folded=false;
        const bool valid=play && std::isfinite(jumpAt) && std::isfinite(jumpTo) && jumpAt>at;
        boundary=valid?jumpAt:std::numeric_limits<double>::infinity();destination=jumpTo;
    }
    template<class Send> void pulse(const std::vector<ProgramChangeMarker>& markers,double now,Send&& send) {
        if(now<clock)return;
        if(jumped)cursor.advance(markers,position,running,true,send);
        jumped=false;
        double at=position+(running?now-clock:0);
        if(running && at>=boundary-beforeBoundary) {
            cursor.advance(markers,std::max(position,boundary-beforeBoundary),true,false,send);
            foldedAt=boundary;shift=boundary-destination;folded=true;
            position-=shift;at-=shift;boundary=std::numeric_limits<double>::infinity();
            cursor.advance(markers,destination,true,true,send);
        }
        cursor.advance(markers,at,running,false,send);
    }
};
// Summarises the positions of one rendered block: where it starts, where its
// first continuous run ends and where a jump inside the block landed.
struct ProgramChangeBlock {
    double first=0, end=0, landing=std::numeric_limits<double>::quiet_NaN();
    bool moving=false;
    void add(double at,bool running,double step) noexcept {
        if(!running)return;
        if(!moving){first=at;moving=true;}
        else if(std::abs(at-last-step)>step*.5)landing=at;
        last=at;if(std::isnan(landing))end=at+step;
    }
private:
    double last=0;
};
}
