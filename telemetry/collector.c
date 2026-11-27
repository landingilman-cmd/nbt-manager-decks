/* Read fixed diagnostic signals from an explicitly configured ENET gateway.
 * Both this worker and the SDK report time using CLOCK_MONOTONIC. */
#include "internal.h"
#include "gateway.h"
#include <netinet/in.h>
#include "diagnostic_lease.h"
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

struct DeckCollector {
    DeckProfile profile;
    uint32_t gateway_address;
    pthread_t worker;
    pthread_mutex_t mutex;
    DeckStore store;
    int stopping, has_worker;
};
static uint64_t monotonic_ms(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000 + t.tv_nsec/1000000;
}
static int stopping(DeckCollector *c) {
    int stop;
    pthread_mutex_lock(&c->mutex);
    stop=c->stopping;
    pthread_mutex_unlock(&c->mutex);
    return stop;
}
/* Every wait, including reconnection backoff and incomplete HSFZ frames,
 * yields at least every 30 ms so Manager can reclaim its surface on exit. */
static void pause_ms(DeckCollector *c,unsigned ms) {
    uint64_t end=monotonic_ms()+ms, now;
    while (!stopping(c) && (now=monotonic_ms())<end) {
        poll(NULL,0,end-now>30 ? 30 : (int)(end-now));
    }
}
static int ready(DeckCollector *c,int fd,short events,uint64_t end) {
    struct pollfd p;
    uint64_t now;
    p.fd=fd;
    p.events=events;
    while (!stopping(c) && (now=monotonic_ms())<end) {
        int rc;
        p.revents=0;
        rc=poll(&p,1,end-now>30 ? 30 : (int)(end-now));
        if (rc<0 && errno==EINTR) continue;
        if (rc<0) return 0;
        if (rc>0) return (p.revents & events)!=0;
    }
    return 0;
}
static int open_gateway(DeckCollector *c) {
    struct sockaddr_in addr;
    int fd, error=0, nodelay=1;
    socklen_t len=sizeof error;
    memset(&addr,0,sizeof addr);
    addr.sin_family=AF_INET;
    addr.sin_port=htons(6801);
    addr.sin_addr.s_addr=htonl(c->gateway_address);
    fd=socket(AF_INET,SOCK_STREAM,0);
    if (fd<0) return -1;
    setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&nodelay,sizeof nodelay);
    if (fcntl(fd,F_SETFL,O_NONBLOCK)<0 ||
        (connect(fd,(struct sockaddr *)&addr,sizeof addr)<0 && errno!=EINPROGRESS) ||
        !ready(c,fd,POLLOUT,monotonic_ms()+650) ||
        getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&len)!=0 || error) {
        close(fd);
        return -1;
    }
    return fd;
}
static int transfer(DeckCollector *c,int fd,unsigned char *p,size_t bytes,int send_it,uint64_t end) {
    while (bytes) {
        ssize_t n;
        if (!ready(c,fd,send_it ? POLLOUT : POLLIN,end)) return 0;
        n=send_it ? send(fd,p,bytes,MSG_NOSIGNAL) : recv(fd,p,bytes,0);
        if (n<0 && (errno==EINTR || errno==EAGAIN || errno==EWOULDBLOCK)) continue;
        if (n<=0) return 0;
        p+=n;
        bytes-=(size_t)n;
    }
    return 1;
}
/* Only table entries from decoder.c can be sent. Return -1 for broken stream,
 * 0 for refused or malformed matching data, 1 for a validated measurement. */
static int observe(DeckCollector *c,int fd,DeckQueryId id,double *value) {
    const DeckQuery *q=&deck_queries[id];
    unsigned char msg[11]={0,0,0,0,0,1,0xf4,0};
    unsigned char header[6], body[4096];
    uint64_t end=monotonic_ms()+250;
    msg[3]=(unsigned char)(q->request_size+2);
    msg[7]=q->ecu;
    memcpy(msg+8,q->request,q->request_size);
    if (!transfer(c,fd,msg,8+q->request_size,1,end)) return -1;
    while (!stopping(c)) {
        uint32_t n;
        unsigned ctrl;
        if (!transfer(c,fd,header,sizeof header,0,end)) return -1;
        n=((uint32_t)header[0]<<24)|((uint32_t)header[1]<<16)|((unsigned)header[2]<<8)|header[3];
        ctrl=((unsigned)header[4]<<8)|header[5];
        if (n>sizeof body || !transfer(c,fd,body,n,0,end)) return -1;
        if (ctrl==0x12) {
            unsigned char alive[8]={0,0,0,2,0,0x13,0,0xf4};
            if (!transfer(c,fd,alive,sizeof alive,1,end)) return -1;
            continue;
        }
        if (ctrl!=1 || n<3 || body[0]!=q->ecu || body[1]!=0xf4) continue;
        if (n==5 && body[2]==0x7f && body[3]==q->request[0]) {
            if (body[4]==0x78) continue;
            return 0;
        }
        if (n-2<q->prefix_size || memcmp(body+2,q->prefix,q->prefix_size)) continue;
        return deck_decode(id,body+2,n-2,value);
    }
    return -1;
}

static void link_state(DeckCollector *c,int up,uint64_t now) {
    pthread_mutex_lock(&c->mutex);
    deck_store_link(&c->store,up,now);
    pthread_mutex_unlock(&c->mutex);
}
static void publish(DeckCollector *c,int source,DeckChannel ch,double value,int valid,uint64_t now,int gap) {
    pthread_mutex_lock(&c->mutex);
    deck_store_set(&c->store,source,ch,value,valid,now,gap);
    pthread_mutex_unlock(&c->mutex);
}
void deck_telemetry_cds(DeckCollector *c,DeckChannel ch,double value,int valid,uint64_t now,int gap) {
    if (c && (ch==CH_SPEED || ch==CH_RPM || ch==CH_OIL)) publish(c,DECK_LINK_CDS,ch,value,valid,now,gap);
}

typedef struct PollState {
    uint64_t next[Q_COUNT];
    DeckReading ambient,charge,coolant;
} PollState;
static DeckQueryId due(DeckProfile profile,const PollState *s,uint64_t now) {
    uint64_t earliest=UINT64_MAX;
    DeckQueryId best=Q_COUNT;
    unsigned i;
    for (i=0;i<Q_COUNT;++i) {
        if (!deck_interval(profile,(DeckQueryId)i) || s->next[i]>now || s->next[i]>=earliest) continue;
        best=(DeckQueryId)i;
        earliest=s->next[i];
    }
    return best;
}
static void observation(DeckCollector *c,PollState *s,DeckQueryId id,double value,int valid,uint64_t now) {
    static const DeckChannel channels[Q_COUNT]={CH_SPEED,CH_RPM,CH_BOOST,CH_BOOST,CH_OIL,CH_COOLANT,CH_COOLANT,CH_TRANS};
    DeckReading reading={value,now,valid,DECK_LINK_HSFZ};
    if (id==Q_AMBIENT || id==Q_CHARGE) {
        if (id==Q_AMBIENT) {
            s->ambient=reading;
            /* A new barometric value alone cannot advance the age of boost. */
            if (valid) return;
        } else s->charge=reading;
        valid=deck_boost(&s->ambient,&s->charge,now,&value);
    } else if (id==Q_COOLANT) {
        s->coolant=reading;
        if (!valid) {
            /* Let the standard PID replace a refused manufacturer DID immediately. */
            s->next[Q_OBD_COOLANT]=0;
            return;
        }
    }
    publish(c,DECK_LINK_HSFZ,channels[id],value,valid,now,0);
}
static unsigned delay_for(DeckProfile profile,DeckQueryId q,int valid) {
    unsigned normal=deck_interval(profile,q);
    if (valid) return normal;
    if (q==Q_SPEED || q==Q_RPM) return 250;
    return normal<1000 ? 1000 : normal;
}
static void *collect(void *arg) {
    DeckCollector *c=(DeckCollector *)arg;
    PollState state;
    memset(&state,0,sizeof state);
    while (!stopping(c)) {
        int fd=-1, lock;
        uint64_t until;
        /* Slow temperature channels leave the shared diagnostic lease free
         * between reads. No polling session is opened just to sit idle. */
        if (due(c->profile,&state,monotonic_ms())==Q_COUNT) {
            pause_ms(c,25);
            continue;
        }
        lock=reserve_gateway();
        if (lock<0) { pause_ms(c,DIAGNOSTIC_RETRY_MS); continue; }
        fd=open_gateway(c);
        if (fd<0) {
            release_gateway(&fd,&lock);
            link_state(c,0,monotonic_ms());
            state.ambient.valid=state.charge.valid=state.coolant.valid=0;
            pause_ms(c,1250);
            continue;
        }
        until=monotonic_ms()+DIAGNOSTIC_LEASE_MS;
        while (!stopping(c)) {
            uint64_t now=monotonic_ms();
            DeckQueryId q;
            double value=0;
            int rc;
            if (gateway_should_yield(lock,now,until)) break;
            q=due(c->profile,&state,now);
            if (q==Q_COUNT) {
                if (due(c->profile,&state,now+DIAGNOSTIC_YIELD_MS)==Q_COUNT) break;
                pause_ms(c,10);
                continue;
            }
            if (q==Q_OBD_COOLANT && deck_reading_fresh(&state.coolant,now,3500)) {
                state.next[q]=now+deck_interval(c->profile,q);
                continue;
            }
            rc=observe(c,fd,q,&value);
            now=monotonic_ms();
            if (stopping(c)) break;
            if (rc>=0) link_state(c,1,now);
            observation(c,&state,q,value,rc==1,now);
            state.next[q]=now+delay_for(c->profile,q,rc==1);
            if (rc<0) {
                /* Abort this TCP stream after a timeout/partial frame. Other
                 * measured channels keep their individual age until actual link loss. */
                state.ambient.valid=state.charge.valid=0;
                break;
            }
        }
        release_gateway(&fd,&lock);
        pause_ms(c,DIAGNOSTIC_YIELD_MS);
    }
    return NULL;
}
DeckCollector *deck_telemetry_start(DeckProfile profile, const char *files_dir) {
    DeckCollector *c;
    if ((unsigned)profile>DECK_SHIFT) return NULL;
    c=(DeckCollector *)calloc(1,sizeof *c);
    if (!c) return NULL;
    c->profile=profile;
    if (pthread_mutex_init(&c->mutex,NULL)!=0) { free(c); return NULL; }
    /* CDS remains available with no gateway file or if the worker cannot start. */
    c->gateway_address=deck_read_gateway(files_dir);
    if (c->gateway_address)
        c->has_worker=pthread_create(&c->worker,NULL,collect,c)==0;
    return c;
}
void deck_telemetry_snapshot(DeckCollector *c,DeckTelemetry *out) {
    if (!out) return;
    if (!c) { memset(out,0,sizeof *out); return; }
    pthread_mutex_lock(&c->mutex);
    deck_store_snapshot(&c->store,monotonic_ms(),out);
    pthread_mutex_unlock(&c->mutex);
}
size_t deck_telemetry_drain(DeckCollector *c,DeckTelemetry *out,size_t capacity) {
    size_t n;
    if (!c || !out) return 0;
    pthread_mutex_lock(&c->mutex);
    n=deck_store_drain(&c->store,out,capacity);
    pthread_mutex_unlock(&c->mutex);
    return n;
}
void deck_telemetry_stop(DeckCollector *c) {
    if (!c) return;
    pthread_mutex_lock(&c->mutex);
    c->stopping=1;
    pthread_mutex_unlock(&c->mutex);
    if (c->has_worker) pthread_join(c->worker,NULL);
    pthread_mutex_destroy(&c->mutex);
    free(c);
}
