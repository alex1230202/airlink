#include "airlink.hpp"
#include <algorithm>
#include <bit>
#include <fstream>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#ifndef AIRLINK_WITNESS
#define AIRLINK_WITNESS "evidence/weak-clock.cf32"
#endif
using namespace air;
void need(bool x,const char* reason){if(!x)throw std::runtime_error(reason);}
template<class F> void run(const char* name,F f){f();std::cout<<"PASS "<<name<<"\n";}
Bytes random_bytes(size_t n,uint64_t seed){std::mt19937_64 r(seed);Bytes x(n);for(auto& b:x)b=uint8_t(r());return x;}
void add(std::vector<IQ>& x,const std::vector<IQ>& a,size_t gap=0){x.resize(x.size()+gap);x.insert(x.end(),a.begin(),a.end());}
struct Output{std::vector<Frame> frames;Stats stats;};
Output rx(const std::vector<IQ>& x,size_t chunk,Options opts={}){
    Output o;Receiver r([&](Frame&& f){o.frames.push_back(std::move(f));},opts);
    for(size_t i=0;i<x.size();i+=chunk)r.push(std::span(x).subspan(i,std::min(chunk,x.size()-i)));
    r.finish();o.stats=r.stats();return o;
}
int main(){
try{
const double clean=std::numeric_limits<double>::infinity();
const std::array<Path,3> paths={Path{0,{0.85,0.15}},Path{4,{0.36,-0.26}},Path{9,{-0.19,0.16}}};
run("unitary FFT vs slow direct DFT",[]{
    std::array<IQ,64>x{};for(size_t i=0;i<64;++i)x[i]=IQ(double(i%5),double(i%7))/5.;
    const auto y=transform(x),z=transform(y,true);
    for(size_t k=0;k<64;++k){
        IQ a{};for(size_t n=0;n<64;++n)a+=x[n]*std::polar(1.,-2*std::numbers::pi*double(k*n)/64.);
        need(std::abs(a/8.-y[k])<1e-11,"DFT mismatch");need(std::abs(z[k]-x[k])<1e-12,"FFT roundtrip");
    }
});
run("CRC-32 published check value",[]{const std::string s="123456789";need(crc32(Bytes(s.begin(),s.end()))==0xcbf43926u,"CRC");});
run("independent exhaustive maximum-likelihood score for Viterbi",[]{
    const std::array<double,24> m={0.2,-0.3,0.1,0.6,-1.2,-0.1,0.4,0.5,0.1,-1.5,0.3,0.1,-0.1,1.1,0.5,0.1,-0.35,0.8,0.2,-0.8,0.9,0.2,-0.1,-0.4};
    double best=-1e9;Bytes chosen;
    for(unsigned mask=0;mask<64;++mask){
        std::array<unsigned,7> d{};Bytes b;double score=0;
        for(size_t j=0;j<12;++j){
            for(int k=6;k>0;--k)d[k]=d[k-1];
            d[0]=j<6?(mask>>j)&1:0;if(j<6)b.push_back(uint8_t(d[0]));
            const unsigned a=d[0]^d[3]^d[4]^d[5]^d[6],c=d[0]^d[1]^d[3]^d[4]^d[6];
            score+=(a?-1:1)*m[2*j]+(c?-1:1)*m[2*j+1];
        }
        if(score>best){best=score;chosen=b;}
    }
    need(viterbi(m)==chosen,"ML differs");
    const Bytes b{1};const Bytes known{1,1,0,1,0,0,1,1,1,1,1,0,1,1};
    need(convolution(b)==known,"impulse vector");
});
run("no padding at EOF, empty to max payload",[]{
    for(bool coded:{false,true})for(size_t n:{0,1,5,6,7,11,12,13,128,1023,1024}){
        auto p=random_bytes(n,n);auto o=rx(transmit({77,coded,p}),1);
        need(o.stats.accepted==1,"frame count");need(o.frames[0].packet.payload==p,"payload");need(o.frames[0].packet.seq==77,"sequence");need(o.stats.peak_buffer<15000,"bounded buffer");
    }
});
run("nonzero phase, positive/negative CFO and multipath", [&]{
    std::vector<IQ>x(137);auto p=random_bytes(495,2);add(x,transmit({9,true,p}));x.resize(x.size()+15);
    for(auto c:{-.81,-.38,.28,.79})for(auto eq:{Equalizer::mmse,Equalizer::zf}){
        auto o=rx(propagate(x,paths,c,23,3,1.25),37,{eq,true,true});
        need(o.stats.accepted==1,"impairments frame");need(o.frames[0].packet.payload==p,"impairments payload");
        need(std::abs(o.frames[0].cfo_bins-c)<0.025,"CFO accuracy");
        need(std::abs(double(o.frames[0].start)-137)<=4,"start accuracy");
    }
});
run("chunk-invariant multi-frame stream, zero-gap and ring wrap", [&]{
    std::vector<IQ>x(32133);std::vector<Bytes> packets;
    for(unsigned i=0;i<23;++i){auto p=random_bytes(57+i*11,i);packets.push_back(p);add(x,transmit({uint16_t(i),bool(i%2),p}),i%2?0:89);}
    x=propagate(x,paths,.31,30,14,2.1);
    const auto a=rx(x,1);
    need(a.stats.accepted==packets.size(),"not all packets recovered");need(a.frames.size()==packets.size(),"unexpected CRC");
    for(size_t c:{2,17,64,79,80,127,255,256,511,4096,999999}){
        auto b=rx(x,c);need(a.frames.size()==b.frames.size(),"chunk count");
        for(size_t i=0;i<packets.size();++i){need(a.frames[i].packet.payload==packets[i]&&b.frames[i].packet.payload==packets[i],"chunk payload");need(a.frames[i].start==b.frames[i].start,"chunk timing");}
    }
});
run("reference and butterfly trellis agree on noisy payload decisions", [&]{
    for(unsigned i=0;i<12;++i){
        const auto p=random_bytes(61+i*17,77+i);
        const auto x=propagate(transmit({uint16_t(i),true,p}),paths,.48,6.+i,43+i);
        const auto a=rx(x,151,{Equalizer::mmse,true,true,true,false,false,false,true});
        const auto b=rx(x,151,{Equalizer::mmse,true,true,true,false,false,false,false});
        need(a.frames.size()==b.frames.size()&&a.stats.accepted==b.stats.accepted,"trellis frame count");
        for(size_t n=0;n<a.frames.size();++n)need(a.frames[n].packet.payload==b.frames[n].packet.payload&&a.frames[n].crc_ok==b.frames[n].crc_ok,"trellis exact output");
    }
});
run("noise-only rejection", [&]{
    auto x=propagate(std::vector<IQ>(250000),{},0,10,8);
    need(rx(x,1024).stats.accepted==0,"false accept");
});
run("bad header and bad payload do not poison subsequent frames", [&]{
    auto x=transmit({1,true,random_bytes(64,1)});std::fill(x.begin()+240,x.begin()+400,IQ{});
    auto corrupt=transmit({2,true,random_bytes(100,2)});
    auto other=transmit({2,true,random_bytes(100,3)});
    std::copy(other.begin()+400,other.end(),corrupt.begin()+400);
    // Flip one entire long section of data-tone IQ, leaving the pilot tones unchanged.
    for(size_t k=400;k<640;k+=80){
        std::array<IQ,64>a{};std::copy_n(corrupt.begin()+k+16,64,a.begin());a=transform(a);
        for(int n=-26;n<=26;++n)if(n!=-21&&n!=-7&&n!=7&&n!=21)a[(n+64)%64]*=-1;
        a=transform(a,true);std::copy(a.end()-16,a.end(),corrupt.begin()+k);std::copy(a.begin(),a.end(),corrupt.begin()+k+16);
    }
    add(x,corrupt,47);auto gold=random_bytes(49,9);add(x,transmit({3,true,gold}),43);
    auto o=rx(x,193);need(o.stats.header_reject>0&&o.stats.crc_reject==1,"fault gates");need(o.stats.accepted==1,"resync");need(o.frames.back().packet.payload==gold,"resync data");
});
run("truncated long burst followed by valid short burst", [&]{
    auto x=transmit({1,true,random_bytes(1024,1)});x.resize(800);
    auto gold=random_bytes(37,5);add(x,transmit({2,true,gold}),80);
    auto o=rx(x,127);need(o.stats.truncated>0,"truncated counter");need(o.stats.accepted==1&&o.frames.back().packet.payload==gold,"truncated resync");
});
run("CFO ablation fails while blind receiver recovers", [&]{
    auto x=transmit({7,true,random_bytes(187,7)});x=propagate(x,paths,0.72,clean,0,1);
    need(rx(x,64).stats.accepted==1,"full chain");need(rx(x,64,{Equalizer::mmse,false,true}).stats.accepted==0,"CFO ablation");
});
run("wide blind acquisition across modulo-2 boundaries", [&]{
    const auto payload=random_bytes(173,902);
    std::vector<IQ> tx(173);add(tx,transmit({31,true,payload}));tx.resize(tx.size()+24);
    for(double d:{-4.9,-4.2,-3.05,-2.95,-1.05,-.95,0.,.95,1.05,2.95,3.05,4.2,4.9}){
        const auto x=propagate(tx,paths,d,22,721,2.6);
        const auto w=rx(x,13), wide=rx(x,1024), narrow=rx(x,61,{Equalizer::mmse,true,true,false});
        need(w.stats.accepted==1&&wide.stats.accepted==1,"wide recovery");
        need(w.frames[0].packet.payload==payload && wide.frames[0].packet.payload==payload,"wide payload");
        need(std::abs(w.frames[0].cfo_bins-d)<.02,"wide estimate");
        need(w.frames[0].cfo_bins==wide.frames[0].cfo_bins,"wide chunk invariance");
        if(std::abs(d)>.99)need(narrow.stats.accepted==0,"narrow-mode failure reference");
        else need(narrow.stats.accepted==1,"narrow in-band reference");
    }
});
run("positive then negative wide CFO bursts without gap", [&]{
    const auto a=random_bytes(134,59),b=random_bytes(145,60);
    auto x=propagate(transmit({1,true,a}),paths,4.35,25,14,0.8);
    auto y=propagate(transmit({2,true,b}),paths,-4.52,25,17,1.1);
    add(x,y);
    const auto o=rx(x,67);
    need(o.stats.accepted==2&&o.frames.size()==2,"wide reacquisition count");
    need(o.frames[0].packet.payload==a&&o.frames[1].packet.payload==b,"wide reacquisition data");
});
run("clock tracking rescues maximum packets, both signs, no EOF padding", [&]{
    const auto payload=random_bytes(1024,9721);
    std::vector<IQ> x(185);add(x,transmit({31,true,payload}));
    for(double ppm:{-2000.,-400.,-100.,0.,100.,400.,2000.}){
        const auto y=propagate(sample_clock(x,ppm),paths,1.32,24,981,.73);
        const auto a=rx(y,1,{Equalizer::mmse,true,true,true,true});
        const auto b=rx(y,8192,{Equalizer::mmse,true,true,true,true});
        const auto old=rx(y,71);
        need(a.stats.accepted==1&&b.stats.accepted==1,"clock tracked valid count");
        need(a.frames[0].packet.payload==payload&&b.frames[0].packet.payload==payload,"clock tracked byte identity");
        need(a.frames[0].clock_ppm==b.frames[0].clock_ppm,"clock chunk invariance");
        need(a.frames[0].clock_ppm && std::abs(*a.frames[0].clock_ppm-ppm)<135,"clock estimate accuracy");
        if(std::abs(ppm)>=400)need(old.stats.accepted==0,"uncompensated clock should lose long packet");
        if(ppm==0)need(old.stats.accepted==1,"uncompensated control");
    }
});
run("clock tracker resets between adjacent long bursts", [&]{
    const auto p=random_bytes(1008,2);
    auto a=sample_clock(transmit({49,true,p}),-1200);
    auto b=sample_clock(transmit({50,true,p}),1400);
    auto x=propagate(a,paths,-2.3,25,8,.2);
    add(x,propagate(b,paths,3.2,25,9,1.2));
    const auto o=rx(x,71,{Equalizer::mmse,true,true,true,true});
    need(o.stats.accepted==2 && o.frames.size()==2,"clock reset frame count");
    need(o.frames[0].packet.seq==49&&o.frames[1].packet.seq==50&&o.frames[0].packet.payload==p&&o.frames[1].packet.payload==p,"clock reset bytes");
});
run("clock mode keeps clean-clock weak-link baseline", [&]{
    for(unsigned i=0;i<5;++i){
        auto payload=random_bytes(1024,89811+i);
        auto x=transmit({13,true,payload});
        x=propagate(x,paths,2.16,14,21+i,.31);
        auto a=rx(x,213), b=rx(x,213,{Equalizer::mmse,true,true,true,true});
        need(b.stats.accepted>=a.stats.accepted,"clock fallback must preserve fixed receiver");
        if(b.stats.accepted)need(b.frames.back().packet.payload==payload,"fallback payload");
    }
});
run("clock mode rejects truncated packet and finds the next", [&]{
    auto x=transmit({61,true,random_bytes(1024,50)});x.resize(700);
    auto payload=random_bytes(100,51);add(x,transmit({62,true,payload}),60);
    auto y=sample_clock(x,900);
    auto o=rx(y,93,{Equalizer::mmse,true,true,true,true});
    need(o.stats.truncated>0&&o.stats.accepted==1,"clock truncation recovery");
    need(o.frames.back().packet.seq==62&&o.frames.back().packet.payload==payload,"clock truncation data");
});
run("blind whole-frame clock refit rescues the same weak packet", [&]{
    std::mt19937_64 rng(62001);
    Packet p{0,true,Bytes(1024)};
    for(auto& b:p.payload)b=uint8_t(rng());
    std::ifstream in(AIRLINK_WITNESS,std::ios::binary);
    need(bool(in),"missing weak clock fixture");
    std::array<unsigned char,8> raw{};
    std::vector<IQ> x;
    while(in.read(reinterpret_cast<char*>(raw.data()),8)){
        const auto u=[&](size_t off){uint32_t b=0;for(size_t j=0;j<4;++j)b|=uint32_t(raw[off+j])<<(8*j);return std::bit_cast<float>(b);};
        x.emplace_back(u(0),u(4));
    }
    need(in.eof()&&in.gcount()==0&&!x.empty(),"invalid weak clock fixture");
    const auto base=rx(x,197,{Equalizer::mmse,true,true,true,true,false});
    const auto a=rx(x,1,{Equalizer::mmse,true,true,true,true,true});
    const auto b=rx(x,8192,{Equalizer::mmse,true,true,true,true,true});
    const auto v13=rx(x,197,{Equalizer::mmse,true,true,true,true,true,false,true});
    need(v13.stats.accepted==1&&v13.frames[0].packet.payload==p.payload&&v13.stats.retry_full==1,"legacy reference CRC");
    need(a.stats.retry_local==1&&a.stats.retry_full==0&&a.frames[0].local_retry,"reuse decoded frame location");
    need(a.stats.payload_decodes==2&&v13.stats.payload_decodes==3,"optimized retry avoids redundant decode");
    need(base.stats.header_valid==1&&base.stats.crc_reject==1,"weak baseline fails at payload, not sync/header");
    need(a.stats.clock_retries==1&&a.stats.clock_recovered==1&&a.stats.accepted==1,"bounded successful retry");
    need(b.stats.accepted==1&&a.frames[0].packet.payload==p.payload&&b.frames[0].packet.payload==p.payload,"refit payload invariant");
    need(a.frames[0].refined_clock&&a.frames[0].clock_fit_ppm&&std::abs(*a.frames[0].clock_fit_ppm-100)<6,"blind fit accuracy");
});
run("validation and idempotent finish", []{
    Receiver r([](Frame&&){});r.finish();r.finish();
    try {r.push({}); need(false,"push after finish accepted");}catch(const std::logic_error&){}
    try {transmit({0,true,Bytes(max_payload+1)});need(false,"oversize payload accepted");}catch(const std::invalid_argument&){}
    Receiver s([](Frame&&){});const std::vector<IQ> invalid={IQ(std::numeric_limits<double>::quiet_NaN())};
    try {s.push(invalid);need(false,"NaN accepted");}catch(const std::invalid_argument&){}
});
} catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}
}
