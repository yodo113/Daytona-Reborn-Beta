#include "private_tls_pair.h"
#include "app/mac_wss.h"
#include <poll.h>
#include <atomic>
#include <chrono>
#include <stdexcept>
using B=app::RelayBridge;using H=app::HubLink;using S=H::State;
using app::mac_relay::Session;
namespace {
Pair *host_pair=nullptr,*guest_pair=nullptr;
const std::string invitation_id(96,'a');
bool select_fixture(CurlRelayWebSocket& w,const std::string& host,const std::string& path){
    if(host!="relay.test")return false;
    if(path.starts_with("/v1/room/") && path.ends_with("?role=host")) {
        const auto room=path.substr(9,path.size()-9-10);
        if(room.size()!=32||room.find_first_not_of("0123456789ABCDEF")!=room.npos)return false;
        host_pair->attach(w);
    } else if(path=="/v1/invite/"+invitation_id+"?role=guest") guest_pair->attach(w);
    else return false;
    return true;
}
void record(Peer& host,uint8_t type,uint8_t channel,const std::vector<uint8_t>& data){
    std::vector<uint8_t> v;B::put_record(v,type,channel,data.data(),data.size());host.packet(v);
}
void simulate_worker(Pair& h,Pair& g,const char* cert,const char* key,
                     const std::atomic<bool>& stop,std::atomic<unsigned>& forwards,
                     std::atomic<unsigned>& admits){
    Peer hp(h.fd[1]),gp(g.fd[1]);
    check(hp.tls(cert,key),"host TLS socketpair");
    check(hp.handshake().find("?role=host HTTP/1.1")!=std::string::npos,"real host role requested");
    record(hp,B::Invite,0,std::vector<uint8_t>(invitation_id.begin(),invitation_id.end()));
    check(gp.tls(cert,key),"guest TLS socketpair");
    check(gp.handshake().find("/v1/invite/"+invitation_id+"?role=guest HTTP/1.1")!=std::string::npos,"guest invite route");
    record(hp,B::Open,7,{});
    pollfd fds[]={{hp.fd,POLLIN,0},{gp.fd,POLLIN,0}};
    while(!stop){
        int res=poll(fds,2,10);check(res>=0,"poll private descriptors");
        if((fds[0].revents&POLLIN)||SSL_pending(hp.ssl)){
            std::vector<uint8_t> d;
            if(!hp.read_packet(d))break;
            std::vector<B::Record> rs;check(B::parse_records(d.data(),d.size(),rs),"host records");
            for(auto &r:rs){
                if(r.type==B::Data){check(r.channel==7,"host channel");gp.packet(r.bytes);++forwards;}
                else if(r.type==B::Admission){check(r.bytes.size()==1,"admission frame");++admits;}
                else if(r.type==B::Close){check(r.channel==7,"close channel");gp.frame(0x88,{0x0F,0xA0});return;}
                else check(false,"unexpected control frame");
            }
        }
        if((fds[1].revents&POLLIN)||SSL_pending(gp.ssl)){
            std::vector<uint8_t> d;
            if(!gp.read_packet(d))break;
            record(hp,B::Data,7,d);++forwards;
        }
        if((fds[0].revents|fds[1].revents)&(POLLHUP|POLLERR))break;
    }
}
template<class Poll,class Pred>void wait_for(Poll tick,Pred pred,const char* reason){
    auto until=std::chrono::steady_clock::now()+std::chrono::seconds(6);
    while(!pred()&&std::chrono::steady_clock::now()<until){tick();std::this_thread::sleep_for(std::chrono::milliseconds(2));}
    check(pred(),reason);
}
void cancel_host_before_ready(const char* cert){
    Pair hp;hp.ca=cert;host_pair=&hp;guest_pair=nullptr;CurlRelayWebSocket::select_fixture=select_fixture;
    auto h=app::mac_relay::host_session(true,"https://relay.test");
    check(bool(h)&&h->hub&&h->relay,"cancel test WSS host local");
    char byte;check(::read(hp.fd[1],&byte,1)==1,"bridge ClientHello started, no TLS response");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    check(h->relay->state()==B::State::Connecting&&h->relay->invitation().url.empty(),"connecting not ready");
    auto t=std::chrono::steady_clock::now();
    h->request_cancel();auto request=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-t).count();
    check(h->relay->state()==B::State::Closed&&h->relay->invitation().url.empty(),"cancel invalidates pending invitation");
    check(!app::mac_relay::ready_to_start(*h->hub,*h->relay),"canceled host cannot start");
    h.reset(); // relay destroyed before private hub; silent peer still open
    auto joined=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-t).count();
    std::printf("CANCEL stage=bridge_host request_us=%lld joined_us=%lld ready=0\n",(long long)request,(long long)joined);
    std::fflush(stdout);
    check(request<100000,"bridge cancel request <100ms");
    check(joined<3500000,"bridge cancel cleanup <3500ms with silent peer");
    CurlRelayWebSocket::select_fixture=nullptr;host_pair=nullptr;
}
void trial(const char* cert,const char* key,bool mismatch){
    Pair hp,gp;hp.ca=gp.ca=cert;host_pair=&hp;guest_pair=&gp;CurlRelayWebSocket::select_fixture=select_fixture;
    std::atomic<bool> stop=false;std::atomic<unsigned> forwards=0,admits=0;
    std::thread server([&]{simulate_worker(hp,gp,cert,key,stop,forwards,admits);});
    auto h=app::mac_relay::host_session(true,"https://relay.test");
    check(bool(h)&&h->hub&&h->hub->code().empty(),"explicit WSS host local without direct code");
    wait_for([&]{h->hub->poll();},[&]{return h->relay->state()==B::State::Ready && !h->relay->invitation().url.empty();},"relay issued actual fixture invite");
    check(!app::mac_relay::ready_to_start(*h->hub,*h->relay),"cannot start alone");
    unsigned drafts=0;
    auto opener=[&](const std::string& u){
        ++drafts;
        return u.starts_with("https://wa.me/?text=") && u.find("0.18")!=u.npos &&
            u.find("https%3A%2F%2Frelay.test%2Fjoin%2F"+invitation_id)!=u.npos;
    };
    check(!app::mac_relay::share_after_click(false,h->relay->state(),h->relay->invitation(),"version 0.18",opener)&&drafts==0,"actual decoded invitation not shared automatically");
    check(app::mac_relay::share_after_click(true,h->relay->state(),h->relay->invitation(),"version 0.18",opener)&&drafts==1,"actual decoded invitation produces one fake URL draft");

    auto g=app::mac_relay::guest_session(true,"https://relay.test","daytona-reborn://room/"+invitation_id);
    check(bool(g)&&g->relay,"explicit guest");
    wait_for([&]{h->hub->poll();},[&]{return g->relay->state()==B::State::Ready;},"guest bridge ready");
    g->hub=mismatch?H::join_loopback(g->relay->local_port(),"0.18-Mac"):app::mac_relay::local_guest(*g->relay);
    check(bool(g->hub),"guest joined only local bridge");
    auto tick=[&]{h->hub->poll();g->hub->poll();};
    if(mismatch){
        wait_for(tick,[&]{return g->hub->state()==S::Rejected;},"actual mismatch across both bridges");
        check(g->hub->host_version()=="0.18" && h->hub->players()==1,"mismatch leaves host alone");
        check(!app::mac_relay::ready_to_start(*h->hub,*h->relay),"mismatch cannot start");
        puts("PASS 0.18-Mac rejected end-to-end over private WSS; no guest admitted.");
    } else {
        wait_for(tick,[&]{return g->hub->state()==S::Lobby&&h->hub->players()==2;},"0.18 HELLO admitted through WSS");
        check(!app::mac_relay::ready_to_start(*h->hub,*h->relay),"await both players");
        auto round=[&](uint8_t marker){
            h->hub->set_ready(true);g->hub->set_ready(true);
            wait_for(tick,[&]{return app::mac_relay::ready_to_start(*h->hub,*h->relay);},"two players ready");
            check(h->hub->start(),"real host START");
            wait_for(tick,[&]{return g->hub->state()==S::Started;},"guest START relayed");
            h->relay->set_lobby_open(false);
            int from=0;std::vector<uint8_t> d; const uint8_t a[]={marker,1,3},b[]={marker,2,4};
            check(!h->hub->receive_state(from,d)&&!g->hub->receive_state(from,d),"new-round state queues empty");
            h->hub->send_state(2,a,sizeof a);
            bool got=false;wait_for([&]{tick();got=g->hub->receive_state(from,d);},[&]{return got;},"host state relayed");
            check(from==1&&d==std::vector<uint8_t>(a,a+sizeof a),"host state exact");
            g->hub->send_state(1,b,sizeof b);
            got=false;wait_for([&]{tick();got=h->hub->receive_state(from,d);},[&]{return got;},"guest state relayed");
            check(from==2&&d==std::vector<uint8_t>(b,b+sizeof b),"guest state exact");
            check(h->hub->regroup(),"host regroup");
            wait_for(tick,[&]{return g->hub->state()==S::Lobby;},"guest returns lobby");
            check(!h->hub->ready()&&!g->hub->ready()&&h->hub->ready_count()==0&&!h->hub->can_start(),"ready reset both");
            h->relay->set_lobby_open(true);
            wait_for(tick,[&]{return admits>=unsigned(marker)*2;},"close/open admission forwarded");
        };
        round(1);round(2);
        check(forwards>8,"worked over fake WSS both directions");
        puts("PASS two real HubLink rounds over both RelayBridge/WSS transports; state bytes in both directions, new readiness, lobby and admission.");
    }
    // Stop flag then cancel; keep the private ports reserved until bridge workers are gone.
    stop=true;h->request_cancel();g->request_cancel();
    auto t=std::chrono::steady_clock::now();
    check(h->relay->invitation().url.empty(),"canceled invite disappears");
    g.reset();h.reset();server.join();CurlRelayWebSocket::select_fixture=nullptr;
    check(std::chrono::steady_clock::now()-t<std::chrono::seconds(3),"bounded teardown");
}
}
int main(int argc,char** argv){
    check(argc==3,"local ephemeral certificate and key only");
    // OpenSSL fixture process (not the game). Test probe separately verifies
    // the transport preserves the process's SIGPIPE setting.
#ifdef __APPLE__
    // Pair has SO_NOSIGPIPE on each endpoint. Exercise real Darwin bridge
    // sockets with the default signal disposition instead of hiding failure.
    std::signal(SIGPIPE,SIG_DFL);
#else
    std::signal(SIGPIPE,SIG_IGN); // OpenSSL fixture on Linux only
#endif
    cancel_host_before_ready(argv[1]);
    trial(argv[1],argv[2],false);trial(argv[1],argv[2],true);
    puts("PASS no live relay: both TLS peers on AF_UNIX socketpairs; TCP listeners only private numeric loopback.");
}
