// Call the exact public HubLink frame parser, without any TCP bind/connect.
// Private-state access only in this test translation unit.
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#define private public
#include "app/hub_link.h"
#undef private
#include "app/hub_link.cpp"
#include <cstdio>
static void check(bool b,const char*s){if(!b){std::fprintf(stderr,"FAIL %s\n",s);std::exit(1);}}
static void try_hello(unsigned proto,const std::string& version,unsigned expect,bool valid_magic=true){
    int f[2];check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0,"socketpair");
    check(app::net::set_nonblocking(f[0])&&app::net::set_nonblocking(f[1]),"nonblocking");
    app::HubLink h;h.host_=true;h.seat_=1;h.version_="0.18";h.state_=app::HubLink::State::Lobby;
    auto p=std::make_unique<app::HubLink::Peer>();p->sock=f[0];p->connected=true;h.peers_.push_back(std::move(p));auto&peer=*h.peers_[0];
    std::vector<uint8_t> payload{'D','R','L',uint8_t(valid_magic?'K':'X'),uint8_t(proto),uint8_t(proto>>8)};
    payload.insert(payload.end(),version.begin(),version.end());
    std::vector<uint8_t> packet{1,uint8_t(payload.size()),uint8_t(payload.size()>>8)};packet.insert(packet.end(),payload.begin(),payload.end());
    check(::write(f[1],packet.data(),packet.size())==int(packet.size()),"send HELLO over unnamed socket");
    h.receive(peer);
    h.flush(peer);
    uint8_t bytes[256];int n=::read(f[1],bytes,sizeof bytes);
    if(expect){check(n>=4&&bytes[0]==3&&bytes[3]==expect,"expected Reject reason");check(!peer.greeted&&peer.sock<0&&h.players()==1,"rejected before guest");}
    else {check(n>=4&&peer.greeted&&h.players()==2&&h.state()==app::HubLink::State::Lobby,"compatible guest enters lobby");
        bool welcome=false;for(int at=0;at+3<=n;){int len=bytes[at+1]|(bytes[at+2]<<8);if(at+3+len>n)break;welcome|=bytes[at]==2;check(bytes[at]!=5,"no auto START");at+=3+len;}
        check(welcome,"WELCOME decoded");
    }
    ::close(f[1]);std::printf("HELLO proto=%u version=%s -> %s (%u)\n",proto,version.c_str(),expect?"reject":"lobby",expect);
}
static void regroup_round(){
    int f[2];check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0,"regroup socketpair");
    check(app::net::set_nonblocking(f[0])&&app::net::set_nonblocking(f[1]),"regroup nonblocking");
    app::HubLink h;h.host_=true;h.seat_=1;h.version_="0.18";h.state_=app::HubLink::State::Started;
    h.ready_=true;h.ready_count_=2;h.players_=2;h.gone_=4;
    auto p=std::make_unique<app::HubLink::Peer>();p->sock=f[0];p->connected=p->greeted=p->ready=true;p->seat=2;h.peers_.push_back(std::move(p));
    h.inbox_={1,2,3};h.states_.push_back({2,{5,6}});
    check(h.regroup()&&h.state()==app::HubLink::State::Lobby&&!h.ready()&&h.ready_count()==0&&h.gone_==0,"regroup resets readiness and gone mask");
    check(!h.can_start()&&!h.start(),"no stale ready for next race");
    uint8_t bytes[128];check(::read(f[1],bytes,sizeof bytes)>0,"regroup frame emitted");
    h.set_ready(true);uint8_t ready[]{1,0,0,0};h.handle(*h.peers_[0],11,ready,4);
    check(h.can_start()&&h.start(),"fresh readiness starts new round");
    check(h.inbox_.empty()&&h.states_.empty()&&h.state()==app::HubLink::State::Started,"new race clears previous data queues");
    ::close(f[1]);puts("PASS real regroup/new-start clears prior readiness and data, no listeners.");
}
int main(){
    static_assert(app::HubLink::kProtocol==3);
    try_hello(3,"0.18",0);
    try_hello(3,"0.17",2);
    try_hello(3,"0.18-Linux",2);
    try_hello(3,"0.18-Deck",2);
    try_hello(2,"0.18",1);
    try_hello(3,"0.18",1,false);
    puts("PASS six real HubLink HELLO parser tests, unnamed sockets only, no TCP listeners.");
    regroup_round();
}
