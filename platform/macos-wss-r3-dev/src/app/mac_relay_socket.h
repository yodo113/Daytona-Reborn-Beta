// Per-socket SIGPIPE handling. Include net_socket.h first.
#pragma once
#include "app/net_socket.h"
namespace app::mac_relay {
inline bool without_sigpipe(net::native_socket s){
    if(!net::valid(s)) return false;
#if defined(__APPLE__)
    const int yes=1;
    return setsockopt(s,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof yes)==0;
#else
    return true; // POSIX Linux uses MSG_NOSIGNAL; Windows uses Winsock.
#endif
}
inline bool for_select(net::native_socket s){
#ifdef _WIN32
    return without_sigpipe(s); // Windows fd_set is a SOCKET array.
#else
    return s>=0 && s<FD_SETSIZE && without_sigpipe(s);
#endif
}
}
