#include "reader.hpp"
#include "../systems/protocol.hpp"
#include "protocol.hpp"
#include "../../system/runtime.hpp"
#include "../../system/link.hpp"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "lwip/inet.h"
#include <mutex>
#include "mbedtls/base64.h"
#include "mbedtls/gcm.h"

namespace dial::agents {
namespace {
std::mutex lock;
systems::Data machines;
bool newData=false;
void postMachines(systems::Data value) {
    std::lock_guard<std::mutex> guard(lock);
    machines=value;
    newData=true;
}
Snapshot pending;
bool updated=false;
void post(Snapshot value) {
    std::lock_guard<std::mutex> guard(lock);
    pending=std::move(value);
    updated=true;
}

// Only the existing network task touches the client, credentials and polling state.
std::string endpoint, authorization, certificate;
esp_http_client_handle_t client=nullptr;
Schedule schedule;
bool probe=false;
nvs_handle_t storage;
std::string candidate;
uint64_t deadline=0;
constexpr size_t storedSize=384;
void closeClient() {
    if (client) esp_http_client_cleanup(client);
    client=nullptr;
    schedule.next=0;
}

int lastStatus=0;
struct Reply { std::string body; bool overflow=false; };
Reply reply;
esp_err_t onEvent(esp_http_client_event_t* event) {
    if (event->event_id==HTTP_EVENT_ON_DATA) {
        if (reply.body.size()+event->data_len>snapshotLimit) reply.overflow=true;
        else reply.body.append(static_cast<char*>(event->data),event->data_len);
    }
    return ESP_OK;
}

std::string displayKey;
bool decrypt(Session& row,const std::string& box,const std::string& aad) {
    unsigned char packet[210],plain[183],key[32];
    size_t size=0;
    if (box.size()>280 || mbedtls_base64_decode(packet,sizeof(packet),&size,
        reinterpret_cast<const unsigned char*>(box.data()),box.size()) || size<32) return false;
    for (size_t i=0;i<sizeof(key);++i)
        key[i]=strtoul(displayKey.substr(i*2,2).c_str(),nullptr,16);
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    size_t length=size-28;
    bool ok=mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256)==0 &&
        mbedtls_gcm_auth_decrypt(&ctx,length,packet,12,
            reinterpret_cast<const unsigned char*>(aad.data()),aad.size(),
            packet+size-16,16,packet+12,plain)==0;
    mbedtls_gcm_free(&ctx);
    if (!ok) return false;
    std::string fields(reinterpret_cast<char*>(plain),length);
    for (auto dest:{&row.title,&row.project,&row.model}) {
        auto end=fields.find('\n');
        if (end==std::string::npos) return false;
        *dest=fields.substr(0,end);
        fields.erase(0,end+1);
    }
    if (fields.empty() || fields.size()>9 || fields.find_first_not_of("0123456789")!=std::string::npos)
        return false;
    row.minutes=atoi(fields.c_str())/60;
    return true;
}

Feed request(bool system) {
    if (!client) {
        esp_http_client_config_t config{};
        auto url=system?endpoint.substr(0,endpoint.rfind('/'))+"/systems":endpoint;
        config.url=url.c_str();
        if (certificate.empty()) config.crt_bundle_attach=esp_crt_bundle_attach;
        else config.cert_pem=certificate.c_str();
        // The relay's TLS handshake alone needs about 2.5 s of CPU time.
        config.timeout_ms=!certificate.empty()?2500:probe?4500:8000;
        config.disable_auto_redirect=true;
        config.event_handler=onEvent;
        client=esp_http_client_init(&config);
    }
    reply={};
    auto started=millis_now();
    esp_err_t error=client?esp_http_client_set_header(client,"Authorization",authorization.c_str()):ESP_ERR_NO_MEM;
    if (error==ESP_OK) error=esp_http_client_perform(client);
    int status=error==ESP_OK?esp_http_client_get_status_code(client):-int(error);
    lastStatus=status;
    // Log failures and the first success after them. Routine polls would flush the log.
    static bool failed=true;
    if (status!=200 || failed) {
        traceEvent("relay",status,int(millis_now()-started));
        traceEvent("rssi",linkSignal);
        if (status<0) traceEvent("largest-block",heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    }
    failed=status!=200;
    if (error!=ESP_OK) return Feed::Unreachable;
    if (status==401 || status==403) return Feed::Denied;
    if (status!=200 || reply.overflow) return Feed::Unreachable;
    return Feed::Online;
}
}

bool receive(systems::Data& data) {
    std::lock_guard<std::mutex> guard(lock);
    if (!newData) return false;
    data=machines;
    newData=false;
    return true;
}

bool receive(Snapshot& snapshot) {
    std::lock_guard<std::mutex> guard(lock);
    if (!updated) return false;
    snapshot=std::move(pending);
    updated=false;
    return true;
}

static bool configure(const std::string& packet,bool saved) {
    if (packet.size()>1024 || packet.find('\0')!=std::string::npos ||
        packet.find("\\u0000")!=std::string::npos || packet.find('[')!=std::string::npos ||
        std::count(packet.begin(),packet.end(),'{')!=1) return false;
    Json config(cJSON_ParseWithOpts(packet.c_str(),nullptr,true),cJSON_Delete);
    auto host=text(config.get(),"host"), key=text(config.get(),"reader"), cert=text(config.get(),"cert");
    if (!hexId(key,64)) return false;
    auto display=text(config.get(),"display");
    bool cloud=cloudHost(host);
    if (cloud) {
        if (!cert.empty() || packet.size()>=storedSize) return false;
        if (field(config.get(),"display") ? (!hexId(display,64) || cJSON_GetArraySize(config.get())!=3)
                                          : cJSON_GetArraySize(config.get())!=2) return false;
    } else {
        in_addr addr{};
        if (saved || inet_pton(AF_INET,host.c_str(),&addr)!=1 ||
            cert.rfind("-----BEGIN CERTIFICATE-----\n",0)!=0) return false;
        unsigned ip=ntohl(addr.s_addr);
        if (ip>>24!=10 && ip>>20!=0xac1 && ip>>16!=0xc0a8) return false;
    }
    closeClient();
    endpoint="https://"+host+(cloud?"/v1/state":":8443/v1/state");
    authorization="Bearer "+key;
    displayKey=cloud?display:"";
    certificate=cert;
    candidate=cloud && !saved?packet:"";
    probe=!saved;
    deadline=millis_now()+12000;
    postMachines({cloud?Feed::Connecting:Feed::Unpaired});
    post({Feed::Connecting,{},0});
    return true;
}

void restore(nvs_handle_t store) {
    storage=store;
    closeClient();
    displayKey.clear();
    endpoint.clear(); certificate.clear(); authorization.clear(); candidate.clear();
    probe=false;
    postMachines({});
    char packet[storedSize];
    size_t size=sizeof(packet);
    if (nvs_get_str(store,"agents",packet,&size)!=ESP_OK || !configure(packet,true)) post({});
}

bool pair(const std::string& packet) {
    if (packet=="FORGET") {
        auto result=nvs_erase_key(storage,"agents");
        if ((result!=ESP_OK && result!=ESP_ERR_NVS_NOT_FOUND) || nvs_commit(storage)!=ESP_OK) return false;
    } else if (packet!="CLEAR") return configure(packet,false);
    restore(storage);
    return true;
}

std::string check() {
    if (endpoint.empty()) return "RELAY 0 0 0 0 0\n";
    constexpr auto internal=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    closeClient();
    auto before=heap_caps_get_free_size(internal);
    auto block=heap_caps_get_largest_free_block(internal);
    request(false);
    auto during=heap_caps_get_free_size(internal);
    closeClient();
    return "RELAY "+std::to_string(lastStatus)+" "+std::to_string(before)+" "+std::to_string(block)+" "+
        std::to_string(during)+" "+std::to_string(heap_caps_get_free_size(internal))+"\n";
}

std::string service(unsigned generation,bool ready) {
    static unsigned seen=0;
    static unsigned seenOpen=0;
    unsigned open=opened;
    if (endpoint.empty()) return {};
    if (probe && millis_now()>=deadline) {
        restore(storage);
        return "AGENTS FAILED\n";
    }
    static bool lastSystem=false;
    bool system=systemsVisible && !probe && certificate.empty();
    bool active=system || foreground || probe;
    if (seen!=generation || !ready || !active || lastSystem!=system || seenOpen!=open) {
        seenOpen=open;
        lastSystem=system;
        seen=generation;
        closeClient();
        schedule={};
    }
    if (!ready || !active || millis_now()<schedule.next) return {};
    auto feed=request(system);
    if (system) {
        auto data=feed==Feed::Online?systems::parse(reply.body,millis_now()):systems::Data{feed};
        if (data.feed!=Feed::Online) closeClient();
        postMachines(data);
        schedule.next=millis_now()+15000;
        return {};
    }
    bool report=probe;
    probe=false;
    auto snapshot=feed==Feed::Online?parse(reply.body,millis_now(),displayKey.empty()?nullptr:decrypt)
                                    :Snapshot{feed,{},0};
    bool success=snapshot.feed==Feed::Online;
    // A bad replacement must leave the previous working reader intact.
    if (!candidate.empty()) {
        if (!success || nvs_set_str(storage,"agents",candidate.c_str())!=ESP_OK || nvs_commit(storage)!=ESP_OK) {
            restore(storage);
            return "AGENTS FAILED\n";
        }
        candidate.clear();
    }
    bool quiet=success && snapshot.rows.empty();
    if (!success) closeClient();
    schedule.finish(success,quiet,millis_now());
    auto count=snapshot.rows.size();
    post(std::move(snapshot));
    if (!report) return {};
    return success?"AGENTS ONLINE "+std::to_string(count)+"\n":"AGENTS FAILED\n";
}
}
