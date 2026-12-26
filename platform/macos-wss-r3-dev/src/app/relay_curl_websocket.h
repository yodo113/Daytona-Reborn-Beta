// Standalone Darwin/portable developer relay transport. Existing relay/HubLink wire bytes
// and Windows backend are unchanged. No public socket listener here.
#pragma once
#include "app/i18n.h"
#include <curl/curl.h>
#include "app/mac_relay_socket.h"
#if LIBCURL_VERSION_NUM < 0x080E01
#error libcurl_8_14_1_or_newer_required
#endif
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace app {
class CurlRelayWebSocket {
public:
    using Clock=std::chrono::steady_clock;
    static constexpr size_t max_message=8u*1024u*1024u;
    CurlRelayWebSocket()=default;
    ~CurlRelayWebSocket(){close();}
    CurlRelayWebSocket(const CurlRelayWebSocket&)=delete;
    CurlRelayWebSocket& operator=(const CurlRelayWebSocket&)=delete;
#ifdef M2_CURL_RELAY_TEST
    // Compiled ONLY in independent socketpair harness. Never in public app.
    using FixtureOptions=bool(*)(CURL*,void*);
    FixtureOptions fixture_options=nullptr;
    void* fixture_ptr=nullptr;
    using FixtureSelector=bool(*)(CurlRelayWebSocket&,const std::string&,const std::string&);
    // Entire bridge fixture target ONLY, configured before worker creation.
    inline static FixtureSelector select_fixture=nullptr;
#endif
    const std::string& error() const { return error_; } // setup error, published after connect returns
    int close_code() const { return code_.load(); }
    static bool supported(bool secure){
        static const bool init=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
        if(!init)return false;
        const auto*v=curl_version_info(CURLVERSION_NOW);
        if(!v || v->version_num<0x080E01 || !v->protocols || !(v->features&CURL_VERSION_ASYNCHDNS))return false;
        for(auto p=v->protocols;*p;++p)
            if(std::strcmp(*p,secure?"wss":"ws")==0)return !secure||(v->features&CURL_VERSION_SSL);
        return false;
    }
    static bool public_target(bool secure,const std::string& host,uint16_t port){
        return secure && port != 0 && safe_host(host) && supported(true);
    }
    bool connect(bool secure,const std::string& host,uint16_t port,const std::string& path){
        std::lock_guard<std::mutex> g(io_);
        if(stopping_||easy_||multi_)return false;
        error_.clear();code_=0;
#ifndef M2_CURL_RELAY_TEST
        // Explicit HTTPS/WSS required for Linux Internet play. ws is allowed
        // only in the isolated socketpair fixture. Never downgrade TLS.
        if(!secure)return fail(TX_KEY("Le relais Internet exige une adresse HTTPS/WSS."));
#endif
        if(!supported(secure))return fail(TX_KEY("Relais Internet non disponible sur ce système."));
        if(!safe_host(host)||!port||path.empty()||path[0]!='/'||
            path.find_first_of("\r\n\t #")!=std::string::npos)
            return fail(TX_KEY("Adresse du relais Internet illisible."));
        url_=(secure?"wss://":"ws://")+host+":"+std::to_string(port)+path;
        easy_=curl_easy_init();
        if(!easy_)return fail(TX_KEY("Relais Internet injoignable."));
        const bool opts=
            opt(CURLOPT_URL,url_.c_str())&&opt(CURLOPT_PROTOCOLS_STR,secure?"wss":"ws")&&
            opt(CURLOPT_FOLLOWLOCATION,0L)&&opt(CURLOPT_NOSIGNAL,1L)&&
            opt(CURLOPT_CONNECT_ONLY,2L)&&opt(CURLOPT_CONNECTTIMEOUT_MS,8000L)&&
            opt(CURLOPT_TIMEOUT_MS,8000L)&&opt(CURLOPT_SSL_VERIFYPEER,1L)&&opt(CURLOPT_SSL_VERIFYHOST,2L)&&
            opt(CURLOPT_SSLVERSION,long(CURL_SSLVERSION_TLSv1_2))&&
            opt(CURLOPT_HTTP_VERSION,long(CURL_HTTP_VERSION_1_1))&&opt(CURLOPT_USERAGENT,"DaytonaReborn")&&
            opt(CURLOPT_NOPROGRESS,0L)&&opt(CURLOPT_XFERINFOFUNCTION,&CurlRelayWebSocket::progress)&&
            opt(CURLOPT_XFERINFODATA,this);
        if(!opts)return fail(TX_KEY("Relais Internet injoignable."));
#ifdef __APPLE__
        if(!opt(CURLOPT_SOCKOPTFUNCTION,&CurlRelayWebSocket::socket_options))
            return fail(TX_KEY("Relais Internet injoignable."));
#endif
#ifdef M2_CURL_RELAY_TEST
        // Test binaries MUST use an injected anonymous socket, never network.
        if(select_fixture && !select_fixture(*this,host,path))return fail(TX_KEY("Relais Internet injoignable."));
        if(!fixture_options || !fixture_options(easy_,fixture_ptr))return fail(TX_KEY("Relais Internet injoignable."));
#endif
        // Easy's internal wait during a silent handshake need not observe XFERINFO
        // promptly on all libcurl/TLS versions. Drive one private multi with a
        // short polling quantum, observing the same atomic stop between calls.
        const CURLcode result=upgrade_locked();
        long http=0;curl_easy_getinfo(easy_,CURLINFO_RESPONSE_CODE,&http);
        if(result!=CURLE_OK||http!=101||stopping_)return fail(http&&http!=101?
            TX_KEY("Le relais Internet a refusé la connexion."):TX_KEY("Relais Internet injoignable."));
        // No idle receive timeout in the room. Individual send operations have
        // their own bounded deadline. No credentials or TLS opt-outs.
        return true;
    }
    bool send(const std::vector<uint8_t>& bytes){
        std::lock_guard<std::mutex> writer(send_);
        if(bytes.size()>max_message)return false;
        const auto until=Clock::now()+std::chrono::seconds(8);
        size_t at=0; bool begun=false;
        do {
            size_t n=0; CURLcode r=CURLE_ABORTED_BY_CALLBACK;
            {
                std::lock_guard<std::mutex> lk(io_);
                if(stopping_||!easy_)return false;
                const void* p=bytes.empty()?static_cast<const void*>(""):bytes.data()+at;
                r=curl_ws_send(easy_,p,bytes.size()-at,&n,begun?0:curl_off_t(bytes.size()),CURLWS_BINARY|CURLWS_OFFSET);
            }
            if(n>bytes.size()-at|| (r!=CURLE_OK&&r!=CURLE_AGAIN)){close();return false;}
            begun=begun||n>0||r==CURLE_OK; at+=n;
            if(r==CURLE_OK&&at==bytes.size())return true;
            if(Clock::now()>=until){close();return false;}
            if(!n||r==CURLE_AGAIN)wait();
        }while(!stopping_);
        return false;
    }
    bool receive(std::vector<uint8_t>& message){
        message.clear();std::vector<uint8_t> text_or_binary, close_payload;
        uint8_t bytes[16384];
        bool binary=false,kind=false;
        for(;;){
            size_t got=0;int flags=0;curl_off_t left=0,offset=0;CURLcode r;
            {
                std::lock_guard<std::mutex> lk(io_);
                if(stopping_||!easy_)return false;
                const curl_ws_frame* meta=nullptr;
                r=curl_ws_recv(easy_,bytes,sizeof bytes,&got,&meta);
                if(r==CURLE_OK&&meta){flags=meta->flags;left=meta->bytesleft;offset=meta->offset;}
                else if(r==CURLE_OK)r=CURLE_RECV_ERROR;
            }
            if(r==CURLE_AGAIN){wait();continue;}
            if(r!=CURLE_OK){close();return false;}
            if(left<0||offset<0||got>sizeof bytes){close();return false;}
            if(flags&CURLWS_CLOSE){
                if(got>125-close_payload.size()){close();return false;}
                close_payload.insert(close_payload.end(),bytes,bytes+got);
                if(left==0){if(close_payload.size()>=2)code_=int(close_payload[0])*256+close_payload[1];close();return false;}
                continue;
            }
            if(flags&(CURLWS_PING|CURLWS_PONG))continue;
            if(!kind){binary=(flags&CURLWS_BINARY)!=0;kind=true;}
            if(got>max_message-text_or_binary.size()||uint64_t(left)>max_message-text_or_binary.size()-got){
                close();return false;
            }
            text_or_binary.insert(text_or_binary.end(),bytes,bytes+got);
            if(left==0&&!(flags&CURLWS_CONT)){
                if(binary){message.swap(text_or_binary);return true;}
                kind=false;text_or_binary.clear(); // only binary gameplay messages
            }
        }
    }
    // Signal cancellation on the menu thread, cleanup remains on the worker.
    void request_stop(){stopping_=true; wake_.notify_all();}
    void close(){
        request_stop();
        std::lock_guard<std::mutex> lk(io_);
        cleanup_locked();
    }
private:
#ifdef __APPLE__
    static int socket_options(void*,curl_socket_t fd,curlsocktype) {
        return mac_relay::without_sigpipe(fd)?CURL_SOCKOPT_OK:CURL_SOCKOPT_ERROR;
    }
#endif
    static int progress(void* self,curl_off_t,curl_off_t,curl_off_t,curl_off_t){
        return static_cast<CurlRelayWebSocket*>(self)->stopping_ ? 1 : 0;
    }
    template<class T>bool opt(CURLoption o,T v){return curl_easy_setopt(easy_,o,v)==CURLE_OK;}
    // Called with io_ held. Do not share a multi between sessions. In
    // CONNECT_ONLY=2 the upgraded socket remains associated with the multi:
    // keep the easy attached until the last send/receive is done.
    CURLcode upgrade_locked(){
        if(stopping_)return CURLE_ABORTED_BY_CALLBACK;
        multi_=curl_multi_init();
        if(!multi_)return CURLE_OUT_OF_MEMORY;
        if(curl_multi_add_handle(multi_,easy_)!=CURLM_OK)return CURLE_FAILED_INIT;
        attached_=true;
        for(;;){
            if(stopping_)return CURLE_ABORTED_BY_CALLBACK;
            int running=0;
            if(curl_multi_perform(multi_,&running)!=CURLM_OK)return CURLE_RECV_ERROR;
            if(stopping_)return CURLE_ABORTED_BY_CALLBACK;
            int pending=0;
            while(auto* msg=curl_multi_info_read(multi_,&pending)){
                if(msg->msg==CURLMSG_DONE && msg->easy_handle==easy_)
                    return msg->data.result;
            }
            if(!running)return CURLE_RECV_ERROR;
            // Polling bound only; CURLOPT_CONNECTTIMEOUT_MS and TIMEOUT_MS
            // remain exactly 8000. No curl call from the menu thread.
            if(curl_multi_poll(multi_,nullptr,0,25,nullptr)!=CURLM_OK)
                return CURLE_RECV_ERROR;
        }
    }
    void cleanup_locked(){
        if(attached_){
            // We own both valid handles and call outside any curl callback.
            // If removal ever reports an error, destroy the multi before
            // releasing easy so there is no remaining reference to it.
            if(curl_multi_remove_handle(multi_,easy_)!=CURLM_OK){
                curl_multi_cleanup(multi_);multi_=nullptr;
            }
            attached_=false;
        }
        if(easy_){curl_easy_cleanup(easy_);easy_=nullptr;}
        if(multi_){curl_multi_cleanup(multi_);multi_=nullptr;}
    }
    bool fail(const char* why){error_=why;cleanup_locked();return false;}
    static bool safe_host(const std::string& h){
        if(h.empty()||h.size()>253)return false;
        for(unsigned char c:h)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
            (c>='0'&&c<='9')||c=='.'||c=='-'))return false;
        // Current relay config is a DNS name or IPv4. IPv6 authority parser
        // needs a separate compatibility test; fail closed rather than guess.
        return true;
    }
    void wait(){
        std::unique_lock<std::mutex> lk(wait_);
        wake_.wait_for(lk,std::chrono::milliseconds(2),[this]{return stopping_.load();});
    }
    CURL* easy_=nullptr; CURLM* multi_=nullptr; bool attached_=false;
    std::string url_,error_;
    std::mutex io_,send_,wait_;std::condition_variable wake_;
    std::atomic<bool> stopping_{false};std::atomic<int> code_{0};
};
}
