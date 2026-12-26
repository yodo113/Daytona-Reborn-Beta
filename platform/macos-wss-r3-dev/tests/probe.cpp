#include "app/mac_wss.h"
#include "app/mac_relay_socket.h"
#include "app/net_socket.h"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <chrono>
#ifdef M2_RELAY_CURL
#include <curl/curl.h>
#include <dlfcn.h>
#endif
static void ck(bool x,const char* why){if(!x){fprintf(stderr,"FAIL: %s\n",why); exit(1);}}
int main(){
    using namespace app;
    static_assert(HubLink::kProtocol==3);
#ifdef M2_RELAY_CURL
    ck(RelayBridge::internet_available(),"WSS and TLS at runtime");
    const auto* cv=curl_version_info(CURLVERSION_NOW); Dl_info di{};
    ck(dladdr(reinterpret_cast<const void*>(&curl_version_info),&di)!=0 && di.dli_fname,"libcurl loaded path");
    std::printf("CURL headers=%s runtime=%s TLS=%s loaded=%s\n",LIBCURL_VERSION,cv->version,cv->ssl_version,di.dli_fname);
#else
    ck(!RelayBridge::internet_available(),"compiled off");
#endif
    for(auto u:{"ws://relay.test","http://relay.test","file:///tmp/x","wss://a@b","wss://relay.test/other","wss://relay.test:443xxx","wss://relay.test?query=x"})
        ck(!RelayBridge::can_use_relay(u),"insecure or malformed refused");
    auto no=RelayBridge::guest("http://relay.test","TEST");ck(no->state()==RelayBridge::State::Failed&&!no->local_port(),"no socket on unavailable guest");
    ck(!mac_relay::local_guest(*no),"no guest to dead bridge");
    ck(!mac_relay::host_session(false,"https://relay.test"),"runtime opt-in off");
    ck(!mac_relay::guest_session(false,"https://relay.test","daytona-reborn://room/"+std::string(96,'a')),"runtime opt-in off guest");
    ck(!mac_relay::host_session(true,"ws://relay.test"),"host does not start on plaintext");
    ck(!mac_relay::guest_session(true,"https://relay.test","127.0.0.1:1234"),"no direct guest fallback");
#ifndef M2_RELAY_CURL
    ck(!mac_relay::host_session(true,"https://relay.test"),"compile opt out means no session");
    ck(!mac_relay::guest_session(true,"https://relay.test","daytona-reborn://room/"+std::string(96,'a')),"compile opt out means no guest");
#endif
    // Existing direct host/join entry points kept, forcibly local in fixture build ONLY.
    auto direct=HubLink::host(0,"0.18");ck(direct->state()==HubLink::State::Lobby,"legacy direct host not disabled");
    auto direct_peer=HubLink::join("127.0.0.1:"+std::to_string(direct->port()),"0.18");
    auto dlimit=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(direct_peer->state()!=HubLink::State::Lobby && std::chrono::steady_clock::now()<dlimit){direct->poll();direct_peer->poll();std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    ck(direct_peer->state()==HubLink::State::Lobby && direct->players()==2,"direct host/join still works on private test loopback");
    direct_peer.reset();direct.reset();
    auto host=HubLink::host_loopback("0.18");ck(host->state()==HubLink::State::Lobby && host->port() && host->code().empty(),"private listener");
    auto guest=HubLink::join_loopback(host->port(),"0.18");
    auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while((host->players()!=2 || guest->state()!=HubLink::State::Lobby) && std::chrono::steady_clock::now()<until){host->poll();guest->poll();std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    ck(host->players()==2 && guest->state()==HubLink::State::Lobby,"actual TCP loopback exact HELLO");
    ck(!mac_relay::ready_to_start(*host,*no),"no ready start on disabled or failed bridge");
    using B=RelayBridge;
    std::string id(96,'a');B::Record r{B::Invite,0,std::vector<uint8_t>(id.begin(),id.end())};
    auto inv=B::decode_invitation(true,"relay.test",443,r);
    auto open=[](const std::string& u){return u.starts_with("https://wa.me/?text=") && u.find("%2Fjoin%2F")!=u.npos;};
    ck(mac_relay::share_after_click(true,B::State::Ready,inv,"0.18",open),"draft fixture URL");
    ck(!mac_relay::share_after_click(false,B::State::Ready,inv,"0.18",open),"no automatic sharing");
    ck(!mac_relay::share_after_click(true,B::State::Closed,inv,"0.18",open),"no stale invite");
    ck(!mac_relay::share_after_click(true,B::State::Ready,B::decode_invitation(false,"relay.test",80,r),"0.18",open),"no plaintext invitation");
    int f[2];ck(!socketpair(AF_UNIX,SOCK_STREAM,0,f),"pair");
    // Probe process only: ensure a missing per-fd policy would actually fault.
    std::signal(SIGPIPE,SIG_DFL);
    struct sigaction sa{},sb{};sigaction(SIGPIPE,nullptr,&sa);
    ck(sa.sa_handler==SIG_DFL,"probe signal default");
    ck(mac_relay::without_sigpipe(f[0]),"per-fd signal suppression");
#ifdef __APPLE__
    int v=0;socklen_t n=sizeof v;
    ck(!getsockopt(f[0],SOL_SOCKET,SO_NOSIGPIPE,&v,&n)&&v,"Darwin per-fd socket option");
#endif
    close(f[1]);errno=0;ck(::send(f[0],"x",1,net::kNoSignal)<0&&errno==EPIPE,"peer closed cleanly");close(f[0]);
    sigaction(SIGPIPE,nullptr,&sb);ck(sa.sa_handler==sb.sa_handler,"process signal policy untouched");
    puts("PASS isolated HubLink pair, version/protocol, endpoint policy, invitation/click and EPIPE; no external app.");
}
