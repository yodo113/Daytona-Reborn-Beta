#pragma once
#ifndef M2_CURL_RELAY_TEST
#error fixture only
#endif
#include "app/relay_curl_websocket.h"
#include <openssl/ssl.h>
#include <openssl/sha.h>
#include <openssl/evp.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cassert>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <initializer_list>
using app::CurlRelayWebSocket;
static void check(bool b,const char*s){if(!b){std::fprintf(stderr,"FAIL %s\n",s);std::exit(1);}}
struct Pair {
    int fd[2]={-1,-1};curl_slist*resolve=nullptr;const char*ca=nullptr;
    Pair(){check(socketpair(AF_UNIX,SOCK_STREAM,0,fd)==0,"socketpair");check(app::mac_relay::without_sigpipe(fd[0])&&app::mac_relay::without_sigpipe(fd[1]),"fixture socket no SIGPIPE");timeval t{4,0};setsockopt(fd[1],SOL_SOCKET,SO_RCVTIMEO,&t,sizeof t);setsockopt(fd[1],SOL_SOCKET,SO_SNDTIMEO,&t,sizeof t);}
    ~Pair(){if(fd[0]>=0)close(fd[0]);if(fd[1]>=0)close(fd[1]);curl_slist_free_all(resolve);}
    static curl_socket_t open(void*p,curlsocktype,struct curl_sockaddr*){auto &s=*static_cast<Pair*>(p);int f=s.fd[0];s.fd[0]=-1;return f;}
    static int connected(void*,curl_socket_t,curlsocktype){return CURL_SOCKOPT_ALREADY_CONNECTED;}
    static bool configure(CURL*c,void*p){
        auto&s=*static_cast<Pair*>(p);s.resolve=curl_slist_append(s.resolve,"relay.test:443:127.0.0.1");
        s.resolve=curl_slist_append(s.resolve,"relay.test:80:127.0.0.1");
        s.resolve=curl_slist_append(s.resolve,"wrong.test:443:127.0.0.1");
        auto ok=[&](auto o,auto x){return curl_easy_setopt(c,o,x)==CURLE_OK;};
        return ok(CURLOPT_PROXY,"")&&ok(CURLOPT_RESOLVE,s.resolve)&&ok(CURLOPT_OPENSOCKETFUNCTION,&open)&&
            ok(CURLOPT_OPENSOCKETDATA,p)&&ok(CURLOPT_SOCKOPTFUNCTION,&connected)&&(!s.ca||ok(CURLOPT_CAINFO,s.ca));
    }
    void attach(CurlRelayWebSocket& w){w.fixture_ptr=this;w.fixture_options=&configure;}
};
struct Peer {
    int fd; SSL_CTX*ctx=nullptr;SSL*ssl=nullptr;Peer(int f):fd(f){}
    ~Peer(){if(ssl) SSL_free(ssl);if(ctx) SSL_CTX_free(ctx);}
    bool tls(const char*cert,const char*key){
        ctx=SSL_CTX_new(TLS_server_method());check(ctx,"TLS server ctx");
        check(SSL_CTX_use_certificate_file(ctx,cert,SSL_FILETYPE_PEM)==1&&SSL_CTX_use_PrivateKey_file(ctx,key,SSL_FILETYPE_PEM)==1,"fixture certificate");
        ssl=SSL_new(ctx);check(ssl,"tls creation");SSL_set_fd(ssl,fd);return SSL_accept(ssl)==1;
    }
    bool readn(void*b,size_t n){auto*p=static_cast<uint8_t*>(b);while(n){int r=ssl?SSL_read(ssl,p,int(n)):int(::read(fd,p,n));if(r<=0)return false;p+=r;n-=r;}return true;}
    bool sendn(const void*b,size_t n){auto*p=static_cast<const uint8_t*>(b);while(n){int r=ssl?SSL_write(ssl,p,int(n)):int(::write(fd,p,n));if(r<=0)return false;p+=r;n-=r;}return true;}
    std::string handshake(){
        std::string h;char ch=0;
        while(!h.ends_with("\r\n\r\n")&&h.size()<16384){check(readn(&ch,1),"http upgrade request");h+=ch;}
        const std::string tag="Sec-WebSocket-Key: ";auto at=h.find(tag);check(at!=std::string::npos,"key");
        at+=tag.size();std::string key=h.substr(at,h.find("\r\n",at)-at)+"258EAFA5-E914-47DA-95CA-C5AB0DC85B11";uint8_t digest[20],encoded[64];
        SHA1(reinterpret_cast<const uint8_t*>(key.data()),key.size(),digest);EVP_EncodeBlock(encoded,digest,20);
        std::string ans="HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: "+std::string(reinterpret_cast<char*>(encoded))+"\r\n\r\n";
        check(sendn(ans.data(),ans.size()),"upgrade response");
        return h;
    }
    void frame(unsigned op,std::initializer_list<uint8_t> data){uint8_t header[2]={uint8_t(op),uint8_t(data.size())};check(sendn(header,2)&&sendn(data.begin(),data.size()),"server frame");}
    bool read_packet(std::vector<uint8_t>& d) {
        uint8_t h[2],mask[4];if(!readn(h,2))return false;
        check((h[0]&0x8f)==0x82 && (h[1]&128),"fixture received final masked binary");
        uint64_t len=h[1]&127;
        if(len==126||len==127){int n=len==126?2:8;uint8_t b[8];check(readn(b,n),"extended size");len=0;for(int i=0;i<n;++i)len=len*256+b[i];}
        check(len<=65535,"small synthetic test message only");
        check(readn(mask,4),"fixture frame mask");d.resize(len);check(readn(d.data(),d.size()),"fixture frame bytes");
        for(size_t i=0;i<d.size();++i)d[i]^=mask[i%4];return true;
    }
    void packet(const std::vector<uint8_t>& d){
        check(d.size()<=65535,"fixture small output");
        std::vector<uint8_t> header{0x82};
        if(d.size()<126)header.push_back(uint8_t(d.size()));
        else {header.push_back(126);header.push_back(uint8_t(d.size()>>8));header.push_back(uint8_t(d.size()));}
        check(sendn(header.data(),header.size())&&sendn(d.data(),d.size()),"fixture sent frame");
    }
    bool read_frame(unsigned opcode,const std::vector<uint8_t>& expected){
        uint8_t h[2],mask[4];if(!readn(h,2))return false;
        check((h[0]&15)==opcode,"client opcode");check((h[1]&128)!=0,"client masking");
        uint64_t len=h[1]&127;
        if(len==126||len==127){int n=len==126?2:8;uint8_t b[8];check(readn(b,n),"extended size");len=0;for(int i=0;i<n;++i)len=len*256+b[i];}
        check(len==expected.size(),"client frame size");
        check(readn(mask,4),"client mask");std::vector<uint8_t> d(expected.size());check(readn(d.data(),d.size()),"client bytes");
        for(size_t i=0;i<d.size();++i)d[i]^=mask[i%4];
        check(d==expected,"exact bytes");return true;
    }
};
