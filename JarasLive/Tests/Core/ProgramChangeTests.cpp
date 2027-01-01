#include "../../Core/MIDI/ProgramChangePlayback.hpp"
#include "../../Core/Transport/Engine.hpp"
#include <cassert>
#include <iostream>
int main(){
    using namespace jaras;
    std::vector<ProgramChangeMarker> m{{"start",0,0,1},{"a",1,127,16},{"b",2,7,3}};
    std::vector<std::string> sent;auto send=[&](const auto &v){sent.push_back(v.id);};
    ProgramChangeCursor c;c.advance(m,0,true,true,send);c.advance(m,.001,true,false,send);
    c.advance(m,1.1,true,false,send);c.advance(m,1.2,true,false,send);
    assert((sent==std::vector<std::string>{"start","a"}));
    c.advance(m,2.5,true,true,send);assert(sent.size()==2);
    c.advance(m,1,true,true,send);assert(sent.back()=="a"&&sent.size()==3);
    ProgramChangeCursor main=c;main.advance(m,1.01,true,false,send);assert(sent.size()==3);
    main.advance(m,2.1,true,false,send);assert(sent.back()=="b");
    main.advance(m,0,false,true,send);main.advance(m,0,true,false,send);assert(sent.back()=="start");
    // A loop follows its own boundary between two transport samples: the cue at
    // the loop start is sent on every pass and the one at the loop end never is.
    std::vector<ProgramChangeMarker> loop{{"in",10,1,1},{"late",11.99,2,1},{"out",12,3,1}};
    sent.clear();ProgramChangeHead head;double tick=0;
    for(double t=0;t<6.5;t+=.001) {
        if(t>=tick){head.update(10+std::fmod(t,2.),true,t,false,12,10);tick+=.033;}
        head.pulse(loop,t,send);
    }
    assert((sent==std::vector<std::string>{"in","late","in","late","in","late","in"}));
    // A sample taken before the boundary but delivered after it changes nothing.
    sent.clear();head={};head.update(11.97,true,0,false,12,10);head.pulse(loop,.05,send);
    head.update(11.995,true,.025,false,12,10);head.pulse(loop,.051,send);
    head.update(10.03,true,.06,false,12,10);head.pulse(loop,.07,send);
    assert((sent==std::vector<std::string>{"late","in"}));
    // A queue cancelled at the last moment keeps playing through the boundary.
    head={};sent.clear();head.update(11.98,true,0,false,12,10);head.pulse(loop,.015,send);
    head.update(12.01,true,.03);head.pulse(loop,.031,send);
    assert((sent==std::vector<std::string>{"late","out"}));
    // Slow start: the sample is 300 ms old when it arrives and no cue is lost.
    std::vector<ProgramChangeMarker> dense;for(int i=0;i<10;++i)dense.push_back({std::to_string(i),i*.05,i,1});
    sent.clear();head={};head.update(0,true,0);head.pulse(dense,.3,send);head.update(.333,true,.333);head.pulse(dense,.5,send);
    assert(sent.size()==10);
    // A rendered block reports where a jump inside it landed.
    ProgramChangeBlock block;for(int i=0;i<480;++i)block.add(i<100?11.9979166667+i/48000.:10+(i-100)/48000.,true,1/48000.);
    assert(block.moving && std::abs(block.first-11.9979166667)<1e-9 && std::abs(block.end-12)<1e-6 && block.landing==10);
    ProgramChangeBlock plain;for(int i=0;i<480;++i)plain.add(3600+i/48000.,true,1/48000.);
    assert(std::isnan(plain.landing) && std::abs(plain.end-3600.01)<1e-9);
    std::cout<<"PROGRAM_CHANGE_LOOP_START_LATE_SAMPLE_SLOW_START_AND_BLOCK_JUMPS_OK\n";
    std::cout<<"PROGRAM_CHANGE_EXACT_START_CROSSINGS_JUMPS_AND_PROMOTION_OK\n";
}
