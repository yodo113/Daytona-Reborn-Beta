// Dev façade only. Does not launch Daytona, join LAN, open an external app or map any port.
#pragma once
#include "app/hub_link.h"
#include "app/relay_bridge.h"
#include "app/share_link.h"
#include <random>
namespace app::mac_relay {
inline bool ready_to_start(const HubLink& hub,const RelayBridge& relay) {
    return hub.can_start() && relay.state()==RelayBridge::State::Ready && !relay.invitation().url.empty();
}
// Host and guest entry points never try a LAN endpoint if WSS fails.
// Destruction order matters: stop/destroy relay before releasing hub port.
// Destroy this owner OFF the UI thread after request_cancel() on that thread.
struct Session {
    std::unique_ptr<HubLink> hub;
    std::unique_ptr<RelayBridge> relay;
    void request_cancel(){ if(relay) relay->cancel(); }
};
inline std::unique_ptr<Session> host_session(bool explicitly_enabled,const std::string& base,uint8_t length=0,int frames=1) {
    if(!explicitly_enabled || !RelayBridge::can_use_relay(base)) return {};
    std::string room;
    try {
        constexpr char hex[]="0123456789ABCDEF"; std::random_device rd;
        for(int i=0;i<16;++i){const auto b=rd()&255u;room+=hex[b>>4];room+=hex[b&15];}
    } catch(...) {return {};}
    auto s=std::make_unique<Session>();
    s->hub=HubLink::host_loopback("0.18",length);
    if(!s->hub || s->hub->state()!=HubLink::State::Lobby) return {};
    s->relay=RelayBridge::host(base,room,s->hub->port(),frames);
    if(!s->relay || s->relay->state()==RelayBridge::State::Failed) return {};
    return s;
}
inline std::unique_ptr<Session> guest_session(bool explicitly_enabled,const std::string& base,const std::string& join_uri,int frames=1) {
    if(!explicitly_enabled || !RelayBridge::can_use_relay(base)||!join_uri.starts_with("daytona-reborn://room/"))return {};
    const auto id=RelayBridge::room_of(join_uri);
    if(id.size()!=96 || id.find_first_not_of("0123456789abcdef")!=id.npos) return {};
    auto s=std::make_unique<Session>(); s->relay=RelayBridge::guest(base,id,frames);
    return s->relay && s->relay->state()!=RelayBridge::State::Failed?std::move(s):nullptr;
}
inline std::unique_ptr<HubLink> local_guest(const RelayBridge& relay) {
    if(relay.state()!=RelayBridge::State::Ready || !relay.local_port()) return {};
    return HubLink::join_loopback(relay.local_port(),"0.18");
}
// A public invitation minted by the relay, never a code derived from a private IP.
inline bool public_invite(const RelayBridge::Invitation& invitation) {
    const auto& u=invitation.url;
    const auto j=u.find("/join/",8);
    return u.starts_with("https://") && j!=u.npos && j>8 &&
        u.substr(8,j-8).find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.:-")==u.npos &&
        u.size()-j==6+96 && u.find_first_not_of("0123456789abcdef",j+6)==u.npos;
}
template<class Open> bool share_after_click(bool clicked,RelayBridge::State state,const RelayBridge::Invitation& i,
                                           const std::string& msg,Open&& open) {
    if(!clicked || state!=RelayBridge::State::Ready || !public_invite(i)) return false;
    return open(whatsapp_url(msg,i.url,false)); // external draft, no recipient or send
}
}
