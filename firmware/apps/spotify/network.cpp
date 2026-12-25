#include "network.hpp"
#include "../agents/reader.hpp"
#include "cover.hpp"
#include "driver/usb_serial_jtag.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "../../system/wifi.hpp"
#include "../../system/power.hpp"
#include "esp_system.h"
#include "nvs_flash.h"
#include "cJSON.h"
#include <cstring>
#include <ctime>
#include <chrono>
#include <memory>

namespace {
struct Event {
    uint64_t ms;
    const char* kind;
    int value, detail;
    uint32_t heap;
};
// Too large for scarce internal RAM: a block this size goes to PSRAM.
constexpr unsigned eventLimit=2048;
Event* events=nullptr;
unsigned written=0;
portMUX_TYPE logLock=portMUX_INITIALIZER_UNLOCKED;
}
void traceEvent(const char* event,int value,int detail) {
    // The first call is from app_main, before other tasks exist.
    if (!events) events=static_cast<Event*>(calloc(eventLimit,sizeof(Event)));
    if (!events) return;
    Event e{millis_now(),event,value,detail,esp_get_free_internal_heap_size()};
    portENTER_CRITICAL(&logLock);
    events[written++%eventLimit]=e;
    portEXIT_CRITICAL(&logLock);
}

namespace {
using namespace dial;
int number(cJSON* obj,const char* key,int fallback=0) {
    auto v=field(obj,key);
    return cJSON_IsNumber(v)?v->valueint:fallback;
}
Wifi wifi;
Player player;
unsigned completed=0;
string requestedImage;
CoverCooldown coverCooldown;
string bearer;
unsigned verifying=0;
string resumeTarget;
ResumeChecks checks;
unsigned failedResume=0;
uint64_t quotaUntil=0, authRetryAt=0, renewAt=0;
string authError;
nvs_handle_t store;
Json config(nullptr,cJSON_Delete);

template<class T> void post(QueueHandle_t queue,const T& value) {
    auto copy=new T(value);
    T* old;
    if (xQueueReceive(queue,&old,0)) delete old;
    if (!xQueueSend(queue,&copy,0)) delete copy;
}
bool usb(const string& s) {
    for (size_t pos=0;pos<s.size();) {
        // The driver rejects a write larger than its 1024-byte buffer.
        int n=usb_serial_jtag_write_bytes(s.data()+pos,std::min<size_t>(s.size()-pos,512),pdMS_TO_TICKS(40));
        if (n<=0) return false;
        pos+=n;
    }
    return true;
}
string memory() {
    constexpr auto internal=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    string out="MEMORY "+std::to_string(heap_caps_get_free_size(internal))+" "+
        std::to_string(heap_caps_get_minimum_free_size(internal))+" "+
        std::to_string(heap_caps_get_largest_free_block(internal))+" "+
        std::to_string(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    // Unused stack bytes, at the worst moment so far.
    for (auto name:{"main","spotify","art"}) {
        auto task=xTaskGetHandle(name);
        out+=" "+std::to_string(task?uxTaskGetStackHighWaterMark(task):0);
    }
    return out+"\n";
}
void dumpEvents() {
    portENTER_CRITICAL(&logLock);
    unsigned end=written;
    portEXIT_CRITICAL(&logLock);
    for (unsigned i=end>eventLimit?end-eventLimit:0;i<end;++i) {
        portENTER_CRITICAL(&logLock);
        auto e=events[i%eventLimit];
        portEXIT_CRITICAL(&logLock);
        char line[120];
        snprintf(line,sizeof line,"LOG %llu %s %d %d %lu\n",(unsigned long long)e.ms,
                 e.kind,e.value,e.detail,(unsigned long)e.heap);
        if (!usb(line)) return; // Never acknowledge a partial log.
    }
    usb("LOG END\n");
}
bool networkIssue(const string& msg) {
    return msg=="Spotify unreachable" || msg=="Request timed out";
}
void publish(const string& msg="") {
    player.verifying=verifying!=0;
    player.failedResume=failedResume;
    player.offline=msg=="Waiting for Wi-Fi" || networkIssue(msg) ||
        msg=="Connecting Wi-Fi" || msg=="Syncing clock";
    player.completed=completed;
    player.issue=msg;
    post(updates,player);
    // Only fixed messages cross the serial port.
    usb("REMOTE "+(msg.empty()?string(player.active?"Active":"Idle"):msg)+"\n");
}
bool save(cJSON* setup) {
    return writeSetup(setup,[](const char* data,size_t size) {
        return nvs_set_blob(store,"setup",data,size)==ESP_OK && nvs_commit(store)==ESP_OK;
    });
}
bool valid() {
    auto ssid=text(config.get(),"ssid"),key=text(config.get(),"key");
    return !ssid.empty() && ssid.size()<=32 && !key.empty() && key.size()<=63 &&
        text(config.get(),"client").size()==32 && !text(config.get(),"refresh").empty() &&
        number(config.get(),"authorized")>1700000000;
}
void loadSetup() {
    usb_serial_jtag_driver_config_t cfg{.tx_buffer_size=1024,.rx_buffer_size=8192};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&cfg));
    if (nvs_open("dial",NVS_READWRITE,&store)!=ESP_OK) {
        publish("Storage unavailable");
        for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }
    size_t size=0;
    if (nvs_get_blob(store,"setup",nullptr,&size)==ESP_OK && size>0 && size<8192) {
        std::vector<char> buf(size+1);
        if (nvs_get_blob(store,"setup",buf.data(),&size)==ESP_OK) config.reset(cJSON_Parse(buf.data()));
        if (valid()) return;
    }
    publish("USB setup required");
    string line;
    bool ready=false;
    for (;;) {
        char c;
        if (usb_serial_jtag_read_bytes(&c,1,pdMS_TO_TICKS(500))!=1) continue;
        if (c!='\n') { if (line.size()<8192) line+=c; continue; }
        if (line=="STATUS") { publish("USB setup required"); line.clear(); continue; }
        if (line=="WIFI?") { usb("WIFI NO SETUP\n"); line.clear(); continue; }
        if (line=="HELLO") { usb("SPOTIFY-REMOTE-2\n"); ready=true; line.clear(); continue; }
        if (!ready) { line.clear(); continue; }
        config.reset(cJSON_Parse(line.c_str()));
        line.clear();
        if (!valid()) continue;
        if (!save(config.get())) { publish("Cannot save setup"); continue; }
        usb("REMOTE Saved\n");
        return;
    }
}
string encode(const string& s) {
    string out;
    for (unsigned char c:s) {
        if (isalnum(c) || c=='-' || c=='_' || c=='.' || c=='~') out+=char(c);
        else { char buf[5]; snprintf(buf,sizeof buf,"%%%02X",c); out+=buf; }
    }
    return out;
}
struct Reply {
    std::string body;
    int wait = 0;
    size_t limit=262144;
    bool overflow=false, opened=false;
    uint64_t started=0;
    int firstHeader=-1, bytes=0;
};
// Only the Spotify worker owns this connection. The CDN and login use isolated clients.
esp_http_client_handle_t apiClient=nullptr;
uint64_t lastUse=0;
Reply apiReply;
void closeApi() {
    if (apiClient) esp_http_client_cleanup(apiClient);
    apiClient=nullptr;
}
int requestOnce(const std::string& path, esp_http_client_method_t method, Json& result,
         const char* body=nullptr, bool auth=false, bool image=false, bool diagnostic=false, Cover* target=nullptr) {
    bool api=!image && !auth;
    Reply local;
    Reply& reply=api?apiReply:local;
    reply=Reply{};
    if (image) reply.limit=196608;
    if (path=="/player/recently-played?limit=50" || path=="/player/queue") reply.limit=524288;
    if (!image && millis_now()<quotaUntil) return 429;
    string url=image?path:auth?"https://accounts.spotify.com/api/token":"https://api.spotify.com/v1"+(path.rfind("/albums/",0)==0 || path.rfind("/playlists/",0)==0?path:"/me"+path);
    esp_http_client_config_t conf{};
    conf.url = url.c_str();
    conf.method = method;
    conf.timeout_ms = image?timing::artworkTimeout:timing::httpTimeout;
    conf.crt_bundle_attach = esp_crt_bundle_attach;
    conf.disable_auto_redirect = true;
    conf.buffer_size = 4096;
    conf.buffer_size_tx = 4096;
    conf.user_data = &reply;
    conf.event_handler = [](esp_http_client_event_t* e) -> esp_err_t {
        auto& r = *static_cast<Reply*>(e->user_data);
        if (e->event_id == HTTP_EVENT_ON_CONNECTED) r.opened=true;
        if (e->event_id == HTTP_EVENT_ON_HEADER && r.firstHeader<0)
            r.firstHeader=int(millis_now()-r.started);
        if (e->event_id == HTTP_EVENT_ON_DATA) {
            r.bytes+=e->data_len;
            if (r.body.size()+e->data_len > r.limit) r.overflow = true;
            else r.body.append(static_cast<char*>(e->data), e->data_len);
        }
        if (e->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key, "Retry-After"))
            r.wait = atoi(e->header_value);
        return ESP_OK;
    };
    if (api && apiClient && (millis_now()-lastUse>timing::keepAlive ||
        esp_http_client_set_url(apiClient,url.c_str())!=ESP_OK ||
        esp_http_client_set_method(apiClient,method)!=ESP_OK)) closeApi();
    bool cached=api && apiClient;
    auto client=cached?apiClient:esp_http_client_init(&conf);
    if (!client) return -1;
    if (!auth && !image) esp_http_client_set_header(client, "Authorization", bearer.c_str());
    if (body) {
        esp_http_client_set_header(client, "Content-Type", auth?"application/x-www-form-urlencoded":"application/json");
        esp_http_client_set_post_field(client, body, strlen(body));
    }
    reply.started=millis_now();
    auto err = esp_http_client_perform(client);
    int socketError=err==ESP_OK?0:esp_http_client_get_errno(client);
    int status = err == ESP_OK ? esp_http_client_get_status_code(client) : -1;
    const char* kind=auth?"token":image?"art":method!=HTTP_METHOD_GET?"command":
        path=="/player"?"poll":path=="/player/devices"?"devices":path=="/player/queue"?"upcoming":"library";
    auto elapsed=millis_now()-reply.started;
    // A cached HTTP client can still establish a new TCP connection.
    // Routine reuse adds nothing to the poll line below.
    if (api && (!cached || reply.opened || err!=ESP_OK)) traceEvent(!cached?"fresh":reply.opened?"reconnected":"reused",reply.firstHeader,reply.bytes);
    if (err!=ESP_OK) traceEvent(image?"art-socket":"socket",socketError,int(err));
    traceEvent(kind,err==ESP_OK?status:-int(err),elapsed);
    if (api && err==ESP_OK && status>=200 && status<300) {
        apiClient=client;
        lastUse=millis_now();
        esp_http_client_set_post_field(client,nullptr,0);
        esp_http_client_delete_header(client,"Content-Length");
    } else {
        esp_http_client_cleanup(client);
        if (api) apiClient=nullptr;
    }
    if (reply.overflow) return -2;
    if (err==ESP_ERR_HTTP_EAGAIN || err==ESP_ERR_HTTP_READ_TIMEOUT) return timing::readTimeout;
    if (image) {
        if (status==200) {
            if (target) return decodeCover(reply.body,*target)?200:-3;
            auto cover=std::make_unique<Cover>();
            cover->url=path;
            if (artworkView && !diagnostic) cover->side=128;
            if (!decodeCover(reply.body,*cover)) return -3;
            if (!diagnostic) post(covers,*cover);
        }
        return status;
    }
    if (status == 429) quotaUntil = reply.wait > 0 ? millis_now()+1000ULL*reply.wait : UINT64_MAX;
    if (status==401) renewAt=0;
    if ((auth || method == HTTP_METHOD_GET) && status == 200) {
        result.reset(cJSON_Parse(reply.body.c_str()));
        if (!result) return -3;
    }
    return status;
}

int http(const string& path,esp_http_client_method_t method,Json& result,
         const char* body=nullptr,bool auth=false,uint64_t deadline=0) {
    auto epoch=generation.load();
    if (!deadline) deadline=millis_now()+timing::browse;
    int status=requestOnce(path,method,result,body,auth);
    // One fresh attempt for transport failures only. Never replay a write.
    if (online() && epoch==generation.load() && !sleeping &&
        timing::retryRead(method==HTTP_METHOD_GET,status,millis_now(),deadline,jobsWaiting)) {
        closeApi();
        traceEvent("retry-get",status);
        status=requestOnce(path,method,result);
    }
    return status;
}

string failure(int code) {
    if (code==timing::readTimeout) return online()?"Request timed out":"Waiting for Wi-Fi";
    if (code==401) return "Login needs refresh";
    if (code==429) return quotaUntil==UINT64_MAX?"Spotify quota exhausted":"Spotify rate limit";
    if (code==403) return "Spotify denied access";
    if (code==404) return "Output unavailable";
    if (code==-2) return "Response too large";
    if (code==-3) return "Invalid response";
    if (code<0) return online()?"Spotify unreachable":"Waiting for Wi-Fi";
    return "Spotify error "+std::to_string(code);
}
// Keep CDN downloads off the Spotify control task. The UI permits only
// one outstanding metadata request, so its reply must never be dropped.
void artwork(void*) {
    std::deque<std::shared_ptr<Cover>> cache;
    for (;;) {
        Row* raw=nullptr;
        xQueueReceive(images,&raw,portMAX_DELAY);
        std::unique_ptr<Row> row(raw);
        Json ignored(nullptr,cJSON_Delete);
        if (row->key.empty()) {
            if (hidden || !online() || requestOnce(row->image,HTTP_METHOD_GET,ignored,nullptr,false,true)!=200)
                post(imagesFailed,row->image);
            continue;
        }
        auto hit=std::find_if(cache.begin(),cache.end(),[&](const auto& c){return c->url==row->image;});
        if (hit!=cache.end()) row->art=*hit;
        else if (!hidden && online()) {
            auto art=std::make_shared<Cover>();
            art->url=row->image;
            if (requestOnce(row->image,HTTP_METHOD_GET,ignored,nullptr,false,true,false,art.get())==200) {
                row->art=art;
                if (cache.size()>=12) cache.pop_front();
                cache.push_back(art);
            }
        }
        raw=row.release();
        xQueueSend(metadataResults,&raw,portMAX_DELAY);
    }
}
void stopVerification() {
    if (!verifying) return;
    verifying=0;
    traceEvent("resume-unknown");
}
bool authFailure(const string& message,uint64_t retry) {
    stopVerification();
    authRetryAt=retry;
    authError=message;
    publish(message);
    return false;
}
bool refreshToken() {
    string form="grant_type=refresh_token&client_id="+encode(text(config.get(),"client"))+
                "&refresh_token="+encode(text(config.get(),"refresh"));
    Json response(nullptr,cJSON_Delete);
    int status=http("",HTTP_METHOD_POST,response,form.c_str(),true);
    if (status!=200 || text(response.get(),"access_token").empty()) {
        if (status==400 || status==401) {
            player.days=0;
            return authFailure("Login expired - USB setup",UINT64_MAX);
        }
        return authFailure(failure(status),millis_now()+timing::authRetry);
    }
    authRetryAt=0;
    authError.clear();
    auto replacement=text(response.get(),"refresh_token");
    if (!replacement.empty()) {
        if (!replaceString(config.get(),"refresh",replacement) || !save(config.get())) return authFailure("Cannot save login",UINT64_MAX);
    }
    bearer="Bearer "+text(response.get(),"access_token");
    renewAt=millis_now()+1000ULL*std::max(1,number(response.get(),"expires_in",3600)-90);
    return true;
}
string artistNames(cJSON* track) {
    string names;
    cJSON* artist=nullptr;
    cJSON_ArrayForEach(artist,field(track,"artists")) {
        if (!names.empty()) names+=", ";
        names+=text(artist,"name");
    }
    return names;
}
bool usable(cJSON* d) {
    return spotifyID(text(d,"id")) && cJSON_IsFalse(field(d,"is_restricted"));
}
string thumbnail(cJSON* item,bool large=false) {
    int best=10000; string selected;
    cJSON* image=nullptr;
    const string prefix="https://i.scdn.co/image/";
    cJSON_ArrayForEach(image,field(field(item,"album"),"images")) {
        auto url=text(image,"url");
        int width=number(image,"width");
        if (width<64 || width>1024 || width!=number(image,"height") ||
            url.rfind(prefix,0)!=0 || !spotifyID(url.substr(prefix.size()))) continue;
        int score=width+(large && width<128?2000:0);
        if (score<best) { best=score; selected=url; }
    }
    return selected;
}
void poll() {
    Json data(nullptr,cJSON_Delete);
    int code=http("/player",HTTP_METHOD_GET,data,nullptr,false,verifying?checks.deadline:0);
    if (verifying && checks.interrupted(millis_now(),!online() || sleeping || code==429 || code==401))
        stopVerification();
    if (code!=200 && code!=204) {
        // An unsuccessful read cannot confirm that a write failed.
        if (verifying && checks.observe(false,false,false)==ResumeChecks::Unknown) stopVerification();
        publish(failure(code)); return;
    }
    auto dev=field(data.get(),"device");
    Player p;

    p.days=std::clamp(180-int((time(nullptr)-number(config.get(),"authorized"))/86400),0,180);
    bool changed=false;
    bool playing=cJSON_IsTrue(field(data.get(),"is_playing"));
    static const char* lastState="";
    auto state=code==204?"idle":playing?"playing":"paused";
    if (state!=lastState) traceEvent(state,number(data.get(),"progress_ms",-1));
    lastState=state;
    if (verifying) {
        changed=usable(dev) && text(dev,"id")!=resumeTarget;
        auto outcome=checks.observe(true,changed,playing);
        if (outcome==ResumeChecks::Changed || outcome==ResumeChecks::Playing) {
            traceEvent(changed?"output-changed":"resumed");
            verifying=0;
        } else if (outcome==ResumeChecks::Inactive) {
            traceEvent("no-resume");
            failedResume=verifying; verifying=0;
        }
    }
    if (code==204 || !field(data.get(),"device")) {
        player=p; publish(); return;
    }
    if (!usable(dev)) { player=p; publish("Choose playback device"); return; }
    if (!cJSON_IsTrue(field(data.get(),"is_playing")) && text(field(data.get(),"item"),"name").empty()) {
        player=p; publish(); return;
    }
    p.id=text(dev,"id"); p.name=text(dev,"name"); p.active=true;
    p.playing=cJSON_IsTrue(field(data.get(),"is_playing"));
    if (cJSON_IsTrue(field(dev,"supports_volume"))) p.volume=number(dev,"volume_percent",-1);
    p.progress=number(data.get(),"progress_ms"); p.sampled=millis_now();
    p.shuffle=cJSON_IsTrue(field(data.get(),"shuffle_state")); p.repeat=text(data.get(),"repeat_state");
    p.context=text(field(data.get(),"context"),"type");
    auto item=field(data.get(),"item");
    if (text(item,"type")=="track" && spotifyID(text(item,"id"))) p.trackID=text(item,"id");
    p.image=thumbnail(item,artworkView);
    p.title=text(item,"name"); p.artist=artistNames(item);
    p.album=text(field(item,"album"),"name"); p.track=number(item,"track_number");
    p.duration=std::max(0,number(item,"duration_ms")); p.explicitTrack=cJSON_IsTrue(field(item,"explicit"));
    player=std::move(p); publish(changed?"Output changed":"");
}

Listing browse(const Job& job,string* sample=nullptr) {
    Listing out{job.serial,{},{},{}};
    bool devices=job.page==Page::Devices, playlists=job.page==Page::Playlists;
    bool collections=job.page==Page::Collections;
    bool recent=job.page==Page::History || collections;
    string path=job.page==Page::Queue?"/player/queue":devices?"/player/devices":playlists?"/playlists?limit=8":
        collections?"/player/recently-played?limit=50":recent?"/player/recently-played?limit=8":"/tracks?limit=8";
    if (!job.content.empty()) path+=(recent?"&before=":"&offset=")+encode(job.content);
    Json data(nullptr,cJSON_Delete);
    int code=http(path,HTTP_METHOD_GET,data,nullptr,false,job.deadline);
    if (code!=200) {
        out.error=code==timing::readTimeout && online() && job.page==Page::Queue
            ?"Queue request timed out":failure(code);
        return out;
    }
    if (job.page==Page::Queue) {
        auto upcoming=field(data.get(),"queue");
        if (!cJSON_IsArray(upcoming)) { out.error="Invalid queue"; return out; }
        auto append=[&](cJSON* item,bool current) {
            auto title=text(item,"name");
            auto artists=artistNames(item);
            if (title.empty()) title="Unavailable";
            if (!artists.empty()) title+="   /   "+artists;
            auto uri=text(item,"uri");
            bool playable=musicURI(uri,false) && !cJSON_IsFalse(field(item,"is_playable"));
            out.rows.emplace_back(title,current?":current":uri,current || playable);
        };
        auto current=field(data.get(),"currently_playing");
        if (cJSON_IsObject(current)) append(current,true);
        cJSON* item=nullptr;
        cJSON_ArrayForEach(item,upcoming) append(item,false);
        return out;
    }
    auto items=field(data.get(),devices?"devices":"items");
    if (!cJSON_IsArray(items)) { out.error="Invalid Spotify response"; return out; }
    if (playlists && job.content.empty()) {
        cJSON* pin=nullptr;
        cJSON_ArrayForEach(pin,field(config.get(),"favorites")) {
            auto uri=text(pin,"uri");
            if (musicURI(uri,true)) out.rows.push_back({"• "+text(pin,"name"),uri});
        }
    }
    cJSON* entry=nullptr;
    cJSON_ArrayForEach(entry,items) {
        if (devices) {
            auto id=text(entry,"id");
            string label=text(entry,"name");
            if (!usable(entry)) label+=" (locked)";
            else if (cJSON_IsTrue(field(entry,"is_active"))) label+=" •";
            out.rows.push_back({label,id,usable(entry)});
        } else {
            auto music=playlists?entry:field(entry,"track");
            if (sample && sample->empty()) *sample=thumbnail(music);
            auto uri=text(music,"uri"), label=text(music,"name");
            if (!musicURI(uri,playlists) || label.empty()) continue;
            if (recent) {
                Row row;
                row.title=label; row.artist=artistNames(music); row.track=uri;
                row.context=text(field(entry,"context"),"uri");
                row.album=text(field(music,"album"),"name");
                row.image=thumbnail(music);
                auto stamp=text(entry,"played_at");
                struct tm t{};
                if (strptime(stamp.c_str(),"%Y-%m-%dT%H:%M:%S",&t)) {
                    using namespace std::chrono;
                    auto date=sys_days{year{1900+t.tm_year}/(t.tm_mon+1)/t.tm_mday};
                    time_t epoch=duration_cast<seconds>(date.time_since_epoch()).count()
                                 +3600*t.tm_hour+60*t.tm_min+t.tm_sec;
                    localtime_r(&epoch,&t);
                    char buf[32]; strftime(buf,sizeof buf,"%d %b %Y  %H:%M",&t);
                    row.played=buf;
                } else row.played=stamp;
                if (collections) {
                    if (!collectionURI(row.context) || std::any_of(out.rows.begin(),out.rows.end(),
                        [&](const Row& x){return x.context==row.context;})) continue;
                    row.key=row.context; row.enabled=false;
                    row.label="Loading...";
                    if (musicURI(row.context,true)) row.image.clear();
                } else {
                    if (!out.rows.empty() && out.rows.back().track==uri && out.rows.back().context==row.context) continue;
                    row.key=uri; row.enabled=!cJSON_IsFalse(field(music,"is_playable"));
                    row.label=label+"   /   "+row.artist;
                }
                out.rows.push_back(std::move(row)); continue;
            }
            if (!playlists) label+="   /   "+artistNames(music);
            out.rows.push_back({label,uri,!cJSON_IsFalse(field(music,"is_playable"))});
        }
    }
    if (devices) {
        for (auto& row:out.rows) {
            int matches=0;
            for (auto& other:out.rows) if (other.label==row.label) ++matches;
            if (matches>1) row.enabled=false;
        }
    } else if (!collections && !text(data.get(),"next").empty()) {
        out.next=recent?text(field(data.get(),"cursors"),"before"):
            std::to_string(number(data.get(),"offset")+cJSON_GetArraySize(items));
        if (out.next==job.content) out.next.clear();
    }
    return out;
}
// Resolve only visible collections. Cache descriptive data, never the last track.
void resolveRow(Row& row) {
    static std::deque<Row> cache;
    auto hit=std::find_if(cache.begin(),cache.end(),[&](const Row& r){return r.key==row.key;});
    if (hit!=cache.end()) { row=*hit; return; }
    if (collectionURI(row.context)) {
        bool playlist=musicURI(row.context,true);
        auto path=playlist?"/playlists/"+row.context.substr(17)+"?fields=name,images":
                           "/albums/"+row.context.substr(14);
        Json data(nullptr,cJSON_Delete);
        int status=http(path,HTTP_METHOD_GET,data);
        auto name=text(data.get(),"name");
        if (status!=200 || name.empty()) {
            row.label="Unavailable"; row.enabled=false; return;
        }
        row.label=name; row.enabled=true;
        cJSON* image=nullptr;
        int smallest=10000;
        cJSON_ArrayForEach(image,field(data.get(),"images")) {
            auto url=text(image,"url");
            int width=number(image,"width",640);
            if (width>=64 && width<smallest && url.rfind("https://i.scdn.co/image/",0)==0 &&
                spotifyID(url.substr(24))) { row.image=url; smallest=width; }
        }
    }
    if (cache.size()>=12) cache.pop_front();
    Row entry{row.label,row.key,row.enabled};
    entry.image=row.image;
    cache.push_back(std::move(entry));
}

void execute(const Job& job) {
    if (!spotifyID(job.id)) { publish("Missing output"); return; }
    Json data(nullptr,cJSON_Delete);
    if (job.action==Action::Transfer) {
        int code=http("/player/devices",HTTP_METHOD_GET,data,nullptr,false,job.deadline);
        if (code!=200) { publish(failure(code)); return; }
        cJSON* dev=nullptr;
        string name;
        bool current=false,active=false;
        cJSON_ArrayForEach(dev,field(data.get(),"devices")) {
            bool on=cJSON_IsTrue(field(dev,"is_active"));
            active|=on;
            if (usable(dev) && text(dev,"id")==job.id) {
                name=text(dev,"name"); current=on;
            }
        }
        if (name.empty()) { publish("Output unavailable"); return; }
        if (active && !current) {
            if (millis_now()>job.deadline) { publish("Press expired"); return; }
            auto body="{\"device_ids\":[\""+job.id+"\"],\"play\":false}";
            traceEvent("transfer-send");
            code=http("/player",HTTP_METHOD_PUT,data,body.c_str());
            if (code<200 || code>=300) { publish(failure(code)); return; }
        }
        player={}; player.id=job.id; player.name=name;
        publish("Output selected");
        return;
    }
    if (job.action==Action::Start || job.action==Action::Resume) {
        if (player.active && player.id!=job.id) { publish("Output changed"); return; }
        traceEvent(job.action==Action::Resume?"resume-send":"start-send");
        int status=http("/player/play?device_id="+job.id,HTTP_METHOD_PUT,data,
                        job.action==Action::Resume?nullptr:job.content.c_str());
        if (job.action==Action::Resume) {
            if (status==403 || status==404 || status==400) failedResume=job.serial;
            else if (status<0 || (status>=200 && status<300)) {
                resumeTarget=job.id; verifying=job.serial; checks.begin(millis_now());
            }
        }
        publish(status<0?"Result unknown":status>=300?failure(status):"Checking playback");
        return;
    }
    if (job.id!=player.id) { publish("Output changed"); return; }
    if (job.action!=Action::Play && !player.active) { publish("Nothing playing"); return; }
    string path="/player/";
    auto method=HTTP_METHOD_PUT;
    switch (job.action) {
    case Action::Next: path+="next"; method=HTTP_METHOD_POST; break;
    case Action::Previous: path+="previous"; method=HTTP_METHOD_POST; break;
    case Action::Pause: path+="pause"; break;
    case Action::Play: path+="play"; break;
    case Action::Volume:
        if (player.volume<0 || job.value<0 || job.value>100) { publish("Volume unavailable"); return; }
        path+="volume"; break;
    default: return;
    }
    path+="?device_id="+job.id;
    if (job.action==Action::Volume) path+="&volume_percent="+std::to_string(job.value);
    traceEvent(job.action==Action::Pause?"pause-send":job.action==Action::Play?"play-send":
               job.action==Action::Volume?"volume-send":job.action==Action::Next?"next-send":"prev-send");
    int status=http(path,method,data,job.content.empty()?nullptr:job.content.c_str());
    if (status<0) publish("Result unknown");
    else if (status<200 || status>=300) publish(failure(status));
    else {
        if (job.action==Action::Volume) player.volume=job.value;
        if (job.action==Action::Play || job.action==Action::Pause)
            player.setPlaying(job.action==Action::Play,millis_now());
        publish();
    }
}

void reject(const Job& job,const string& reason) {
    if (job.action==Action::Browse) post(listings,Listing{job.serial,{},{},reason});
    else publish(reason);
}
} // namespace

void network(void*) {
    using namespace dial;
    loadSetup();
    agents::restore(store);
    publish("Connecting Wi-Fi");
    wifi.init();
    wifi.start(Credentials(config.get()));
    xTaskCreate(artwork,"art",12288,nullptr,2,nullptr);
    unsigned seen=generation.load();
    int failures=0;
    uint64_t nextPoll=0;
    bool wasOff=false, large=false;
    string command, sample;
    constexpr int queueCheck=6;
    int check=0;
    const Page pages[]={Page::Devices,Page::Playlists,Page::Liked,Page::History};
    for (;;) {
        char c;
        wifi.service(usb_serial_jtag_is_connected() && !sleeping);
        if (apiClient && millis_now()-lastUse>timing::keepAlive) closeApi();
        while (usb_serial_jtag_read_bytes(&c,1,0)==1) {
            if (c=='\n') {
                if (command=="AGENTS?") usb("AGENTS READY\n");
                if (command.rfind("AGENTS ",0)==0)
                    usb(agents::pair(command.substr(7))?"AGENTS OK\n":"AGENTS INVALID\n");
                if (command=="WIFI?") usb("WIFI READY\n");
                if (command.rfind("WIFI ",0)==0) {
                    closeApi();
                    auto result=changeWifi(config,command.substr(5),
                        [](const Credentials& next){return wifi.join(next);},save);
                    usb(string("WIFI ")+result+"\n");
                }
                if (command=="CHECK" && !check) { sample.clear(); check=1; }
                if (!check && (command=="QUEUE" || command=="QUEUE-FRESH")) {
                    if (command=="QUEUE-FRESH") closeApi();
                    check=queueCheck;
                }
                if (command=="LOG") dumpEvents();
                if (command=="RELAY") usb(online()?agents::check():"RELAY 0 0 0 0 0\n");
                if (command=="MEMORY") usb(memory());
                if (command=="SLEEP") usb(power::report());
                if (command=="NAP") { usb("NAP OK\n"); power::requestTest(); }
                if (command=="STATUS") publish(player.issue);
                command.clear();
            } else if (command.size()<1032) command+=c;
        }
        Job* raw=nullptr;
        // Keep waiting jobs in App so the dial can replace unsent volume changes.
        readyForJob=true;
        if (!xQueueReceive(requests,&raw,pdMS_TO_TICKS(40)) && !readyForJob.exchange(false))
            xQueueReceive(requests,&raw,portMAX_DELAY);
        std::unique_ptr<Job> job(raw);
        if (job && job->action==Action::Erase) {
            if (nvs_erase_key(store,"setup")==ESP_OK && nvs_commit(store)==ESP_OK) esp_restart();
            publish("Erase failed");
            continue;
        }
        if (seen!=generation.load()) {
            seen=generation.load();
            stopVerification();
            closeApi();
            nextPoll=0;
            failures=0;
            requestedImage.clear();
            player={};
            if (!online()) publish("Waiting for Wi-Fi");
        }
        if (job) {
            traceEvent("queue",int(job->action),int(millis_now()+job->lifetime()-job->deadline));
            if (job->action!=Action::Browse) completed=job->serial;
        }
        if (!job && !verifying && !check) {
            auto result=agents::service(seen,online() && time(nullptr)>=1700000000 && !sleeping);
            if (!result.empty()) usb(result);
        }
        if (sleeping && !job && !verifying && !check) {
            closeApi();
            // Wait for the main task. The timeout only retries lost Wi-Fi.
            while (sleeping) {
                wifi.service(false);
                ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(timing::asleepReconnect));
            }
            continue;
        }
        auto now=millis_now();
        bool blocked=now<quotaUntil || now<authRetryAt;
        if (verifying && checks.interrupted(now,blocked || !online() || sleeping || time(nullptr)<1700000000)) {
            stopVerification();
            publish("Resume unconfirmed");
            nextPoll=0;
        }
        if (!online() || time(nullptr)<1700000000) {
            string msg=online()?"Syncing clock":"Waiting for Wi-Fi";
            if (player.issue!=msg) { player={}; publish(msg); }
            if (job) reject(*job,msg);
            nextPoll=0;
            continue;
        }
        if (blocked) {
            nextPoll=0;
            auto reason=now<quotaUntil?failure(429):authError;
            if (player.issue!=reason) publish(reason);
            if (job) reject(*job,reason);
            if (check) { usb("CHECK 0 Unavailable\n"); check=0; }
            continue;
        }
        if (millis_now()>=renewAt && !refreshToken()) {
            if (job) reject(*job,player.issue);
            continue;
        }
        if (job) {
            if (millis_now()>job->deadline) {
                traceEvent("expired",int(job->action));
                reject(*job,job->action==Action::Browse?"Request timed out":"Press expired");
            }
            else if (job->action==Action::Browse) {
                auto list=browse(*job);
                if (list.error.empty() && networkIssue(player.issue)) nextPoll=0;
                post(listings,list);
            }
            else if (job->action==Action::Refresh) nextPoll=0;
            else if (verifying) reject(*job,"Checking playback");
            else { execute(*job); nextPoll=millis_now()+timing::afterWrite; }
            continue;
        }
        if (check) {
            // Diagnostics use the same parsers as the UI and never write to Spotify.
            if (check==5) {
                Json ignored(nullptr,cJSON_Delete);
                int status=sample.empty()?0:requestOnce(sample,HTTP_METHOD_GET,ignored,nullptr,false,true,true);
                usb(status==200?"CHECK 5 1\n":sample.empty()?"CHECK 5 0\n":"CHECK 5 Thumbnail failed\n");
                check=0;
                continue;
            }
            auto page=check==queueCheck?Page::Queue:pages[check-1];
            auto result=browse({Action::Browse,{},0,{},page},&sample);
            auto count=std::count_if(result.rows.begin(),result.rows.end(),[](auto& r){return r.enabled;});
            usb("CHECK "+std::to_string(check)+" "+(result.error.empty()?std::to_string(count):result.error)+"\n");
            check=check==queueCheck?0:check+1;
            continue;
        }
        if (large!=artworkView.load()) {
            large=artworkView.load(); requestedImage.clear(); nextPoll=0;
        }
        if (hidden && !verifying) { wasOff=true; continue; }
        if (refreshPlayback.exchange(false)) nextPoll=0;
        Row* meta=nullptr;
        if (!hidden && !wasOff && millis_now()<nextPoll && xQueueReceive(metadataRequests,&meta,0)) {
            resolveRow(*meta);
            if (hidden || meta->image.empty() || !xQueueSend(images,&meta,0))
                xQueueSend(metadataResults,&meta,portMAX_DELAY);
            continue;
        }
        if (wasOff || millis_now()>=nextPoll) {
            wasOff=false;
            wifi_ap_record_t ap{};
            if (esp_wifi_sta_get_ap_info(&ap)==ESP_OK) traceEvent("rssi",ap.rssi);
            auto startedAt=millis_now();
            poll();
            if (networkIssue(player.issue)) {
                failures=std::min(failures+1,4);
                nextPoll=millis_now()+(1000ULL<<failures);
            } else {
                failures=0;
                auto finished=millis_now();
                nextPoll=verifying?finished+timing::verify:nextPlaybackPoll(startedAt,finished);
            }
        }
        string* failed=nullptr;
        if (xQueueReceive(imagesFailed,&failed,0)) {
            if (*failed==requestedImage) {
                requestedImage.clear();
                coverCooldown={*failed,millis_now()+timing::artworkRetry};
            }
            delete failed;
        }
        if (player.image.empty()) requestedImage.clear();
        else if (!hidden && player.image!=requestedImage && coverCooldown.allows(player.image,millis_now())) {
            auto image=new Row;
            image->image=player.image;
            if (xQueueSend(images,&image,0)) requestedImage=player.image;
            else delete image;
        }
    }
}
