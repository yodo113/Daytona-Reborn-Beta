#define M2_CURL_RELAY_TEST 1
#include "private_tls_pair.h"
#include <future>
static void one(bool secure,const char*cert,const char*key) {
    Pair p;if(secure)p.ca=cert; CurlRelayWebSocket w;p.attach(w);
    std::thread server([&]{Peer peer(p.fd[1]);if(secure)check(peer.tls(cert,key),"TLS accept");peer.handshake();
        check(peer.read_frame(2,{0,1,2,255}),"binary client");peer.frame(0x81,{0x41}); // text ignored
        peer.frame(0x02,{1,2}); // fragmented binary
        peer.frame(0x89,{98}); // ping between fragments
        peer.frame(0x80,{3,4}); // final continuation
        // libcurl autonomously responds to ping: this checks correct mask
        check(peer.read_frame(10,{98}),"PONG");
        peer.frame(0x88,{0x0F,0xA3}); // close code 4003
    });
    check(w.connect(secure,"relay.test",secure?443:80,"/v1/fixture"),w.error().c_str());check(w.send({0,1,2,255}),"send");
    std::vector<uint8_t> msg;check(w.receive(msg),"binary fragment aggregate");check(msg==std::vector<uint8_t>({1,2,3,4}),"text/ping/fragment exact binary");
    check(!w.receive(msg)&&w.close_code()==4003,"close code");
    server.join();std::printf("PASS %s socketpair upgrade, binary masking, text/ping and fragments, close 4003\n",secure?"WSS":"WS");
}
static void backpressure(){
    Pair p;int sz=4096;check(setsockopt(p.fd[0],SOL_SOCKET,SO_SNDBUF,&sz,sizeof sz)==0,"small outgoing socket buffer");
    CurlRelayWebSocket w;p.attach(w);std::vector<uint8_t> huge(256*1024);for(size_t i=0;i<huge.size();++i)huge[i]=uint8_t(i*17);
    std::thread server([&]{Peer q(p.fd[1]);q.handshake();std::this_thread::sleep_for(std::chrono::milliseconds(80));check(q.read_frame(2,huge),"large frame through backpressure");
        const uint8_t header[]={0x82,127,0,0,0,0,0,4,0,0};
        check(q.sendn(header,sizeof header)&&q.sendn(huge.data(),huge.size()),"large server frame");
        q.frame(0x88,{0x03,0xE8});
    });
    check(w.connect(false,"relay.test",80,"/v1/fixture"),"backpressure connect");
    check(w.send(huge),"bounded partial sends");
    std::vector<uint8_t> recv;check(w.receive(recv)&&recv==huge,"large frame multiple recv chunks");
    check(!w.receive(recv)&&w.close_code()==1000,"close after large frame");server.join();
    puts("PASS 262144-byte masked frame under backpressure and multi-chunk receive; exact bytes.");
}
static void canceled(CurlRelayWebSocket& w,std::thread& worker,bool& connected,const char* stage){
    using namespace std::chrono;
    auto t=CurlRelayWebSocket::Clock::now();
    w.request_stop();
    auto request=duration_cast<microseconds>(CurlRelayWebSocket::Clock::now()-t).count();
    worker.join();
    w.close();
    auto joined=duration_cast<microseconds>(CurlRelayWebSocket::Clock::now()-t).count();
    std::printf("CANCEL stage=%s request_us=%lld joined_us=%lld connected=%d\n",
        stage,(long long)request,(long long)joined,int(connected));
    std::fflush(stdout);
    check(request<100000,"stop signal nonblocking <100ms");
    check(!connected,"canceled handshake must not connect");
    check(joined<3500000,"canceled TLS handshake bounded <3500ms");
    check(!w.connect(true,"relay.test",443,"/v1/fixture"),"canceled object cannot reconnect");
    w.close(); // idempotent cleanup on already closed session
}
static void stall_before_tls(const char* cert){
    Pair p;p.ca=cert;CurlRelayWebSocket w;p.attach(w);
    bool connected=true;std::atomic<bool> finished=false;
    std::thread worker([&]{connected=w.connect(true,"relay.test",443,"/v1/fixture");finished=true;});
    char byte;
    check(::read(p.fd[1],&byte,1)==1,"TLS ClientHello started on private socketpair");
    // Give the worker several polling quanta while the peer remains silent.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    check(!finished,"TLS transfer stayed stalled before cancellation");
    // Never close/rescue the peer before measuring worker completion.
    canceled(w,worker,connected,"clienthello");
}
static void stall_after_tls(const char* cert,const char* key){
    Pair p;p.ca=cert;CurlRelayWebSocket w;p.attach(w);
    std::promise<void> received;auto request=received.get_future();
    std::atomic<bool> release=false;
    std::thread peer([&]{
        Peer q(p.fd[1]);check(q.tls(cert,key),"TLS established before silent HTTP upgrade");
        std::string h;char b=0;
        while(!h.ends_with("\r\n\r\n")&&h.size()<16384){
            check(q.readn(&b,1),"HTTP upgrade request arrived");h+=b;
        }
        check(h.ends_with("\r\n\r\n")&&h.find("Sec-WebSocket-Key: ")!=h.npos,"full upgrade request received");
        received.set_value();
        // Keep TLS open and never send HTTP 101 or close while timing.
        while(!release)std::this_thread::sleep_for(std::chrono::milliseconds(2));
    });
    bool connected=true;std::atomic<bool> finished=false;
    std::thread worker([&]{connected=w.connect(true,"relay.test",443,"/v1/fixture");finished=true;});
    check(request.wait_for(std::chrono::seconds(5))==std::future_status::ready,"silent upgrade test synchronization");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    check(!finished,"HTTP upgrade stayed stalled before cancellation");
    canceled(w,worker,connected,"before_upgrade");
    release=true;peer.join();
}
static void retry_after_failure(const char* cert,const char* key){
    CurlRelayWebSocket w;
    {Pair p;p.ca=cert;p.attach(w);
        std::thread q([&]{Peer peer(p.fd[1]);peer.tls(cert,key);});
        check(!w.connect(true,"wrong.test",443,"/v1/fixture"),"failed hostname leaves no stale connection");
        q.join();}
    {Pair p;p.ca=cert;p.attach(w);
        std::thread q([&]{Peer peer(p.fd[1]);check(peer.tls(cert,key),"new verified TLS connection");peer.handshake();
            peer.frame(0x82,{17,18});peer.frame(0x88,{0x03,0xE8});});
        check(w.connect(true,"relay.test",443,"/v1/fixture"),"retry after error uses fresh private multi");
        check(w.error().empty(),"no stale error on retry");
        std::vector<uint8_t> v;
        check(w.receive(v)&&v==std::vector<uint8_t>({17,18}),"retry received exact data");
        check(!w.receive(v)&&w.close_code()==1000,"retry close");
        q.join();}
    w.close();w.close();
    puts("PASS cleanup of failed multi and independent fresh upgrade, idempotent close.");
}
int main(int argc,char**argv){
    check(argc==3,"fixture cert and key");std::signal(SIGPIPE,SIG_IGN);
    check(CurlRelayWebSocket::supported(false)&&CurlRelayWebSocket::supported(true),"libcurl ws/wss runtime");
    one(false,argv[1],argv[2]);one(true,argv[1],argv[2]);backpressure();
    for(bool mismatch:{false,true}){
        Pair p;p.ca=mismatch?argv[1]:nullptr;CurlRelayWebSocket w;p.attach(w);
        std::thread peer([&]{Peer q(p.fd[1]);q.tls(argv[1],argv[2]);});
        check(!w.connect(true,mismatch?"wrong.test":"relay.test",443,"/v1/fixture"),"reject untrusted CA or wrong hostname");peer.join();
    }
    {Pair p;CurlRelayWebSocket w;p.attach(w);
        std::thread peer([&]{Peer q(p.fd[1]);q.handshake();char byte; q.readn(&byte,1);});
        check(w.connect(false,"relay.test",80,"/v1/fixture"),"cancel connection");
        check(!w.send(std::vector<uint8_t>(CurlRelayWebSocket::max_message+1)),"oversize send rejected");
        bool got=true;std::thread reader([&]{std::vector<uint8_t> v;got=w.receive(v);});
        std::this_thread::sleep_for(std::chrono::milliseconds(30));auto t=CurlRelayWebSocket::Clock::now();w.request_stop();reader.join();w.close();peer.join();
        check(!got&&CurlRelayWebSocket::Clock::now()-t<std::chrono::milliseconds(500),"cancel unblocks idle reader");
    }
    for(int repeat=0;repeat<3;++repeat){
        stall_before_tls(argv[1]);stall_after_tls(argv[1],argv[2]);
    }
    retry_after_failure(argv[1],argv[2]);
    {CurlRelayWebSocket w;w.request_stop();check(!w.connect(true,"relay.test",443,"/v1/fixture"),"canceled before socket");}
    {CurlRelayWebSocket w;check(!w.connect(true,"a@b",443,"/v1/fixture"),"userinfo rejected before connection");}
    puts("PASS untrusted CA and hostname rejection, bounded close/unblock, stop before connection, canceled TLS handshake/HTTP upgrade, oversize and malformed host refused. No TCP listener and no remote DNS/network.");
}
