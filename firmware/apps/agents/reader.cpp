#include "reader.hpp"
#include "protocol.hpp"
#include "../../system/runtime.hpp"
#include "esp_http_client.h"
#include "lwip/inet.h"
#include <mutex>

namespace dial::agents {
namespace {
std::mutex lock;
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
uint64_t nextPoll=0;
bool probe=false;
void closeClient() {
    if (client) esp_http_client_cleanup(client);
    client=nullptr;
    nextPoll=0;
}

struct Reply { std::string body; bool overflow=false; };
Reply reply;
esp_err_t onEvent(esp_http_client_event_t* event) {
    if (event->event_id==HTTP_EVENT_ON_DATA) {
        if (reply.body.size()+event->data_len>2048) reply.overflow=true;
        else reply.body.append(static_cast<char*>(event->data),event->data_len);
    }
    return ESP_OK;
}

Snapshot fetch() {
    Snapshot failure{Feed::Unreachable,{},0};
    if (!client) {
        esp_http_client_config_t config{};
        config.url=endpoint.c_str();
        config.cert_pem=certificate.c_str();
        config.timeout_ms=2500;
        config.disable_auto_redirect=true;
        config.event_handler=onEvent;
        client=esp_http_client_init(&config);
    }
    reply={};
    if (!client || esp_http_client_set_header(client,"Authorization",authorization.c_str())!=ESP_OK ||
        esp_http_client_perform(client)!=ESP_OK) return failure;
    auto status=esp_http_client_get_status_code(client);
    if (status==401 || status==403) failure.feed=Feed::Denied;
    if (status!=200 || reply.overflow) return failure;
    return parse(reply.body,millis_now());
}
}

bool receive(Snapshot& snapshot) {
    std::lock_guard<std::mutex> guard(lock);
    if (!updated) return false;
    snapshot=std::move(pending);
    updated=false;
    return true;
}

bool pair(const std::string& packet) {
    if (packet=="CLEAR") {
        closeClient();
        endpoint.clear(); certificate.clear(); authorization.clear();
        probe=false;
        post({});
        return true;
    }
    // A temporary LAN reader. Never save the key to NVS or accept a URL from a hook.
    if (packet.size()>1024 || packet.find('\0')!=std::string::npos ||
        packet.find("\\u0000")!=std::string::npos || packet.find('[')!=std::string::npos ||
        std::count(packet.begin(),packet.end(),'{')!=1) return false;
    Json config(cJSON_ParseWithOpts(packet.c_str(),nullptr,true),cJSON_Delete);
    auto host=text(config.get(),"host"), key=text(config.get(),"reader"), cert=text(config.get(),"cert");
    in_addr addr{};
    if (inet_pton(AF_INET,host.c_str(),&addr)!=1 || !hexId(key,64) ||
        cert.rfind("-----BEGIN CERTIFICATE-----\n",0)!=0) return false;
    unsigned ip=ntohl(addr.s_addr);
    if (ip>>24!=10 && ip>>20!=0xac1 && ip>>16!=0xc0a8) return false;
    closeClient();
    endpoint="https://"+host+":8443/v1/state";
    authorization="Bearer "+key;
    certificate=cert;
    probe=true;
    post({Feed::Connecting,{},0});
    return true;
}

std::string service(unsigned generation,bool ready) {
    static unsigned seen=0;
    static unsigned failures=0;
    if (endpoint.empty()) return {};
    if (seen!=generation || !ready || (!foreground && !probe)) {
        seen=generation;
        closeClient();
        failures=0;
    }
    if (!ready || (!foreground && !probe) || millis_now()<nextPoll) return {};
    bool report=probe;
    probe=false;
    auto snapshot=fetch();
    bool success=snapshot.feed==Feed::Online;
    bool quiet=success && snapshot.rows.empty();
    if (!success) closeClient();
    failures=success?0:std::min(4U,failures+1);
    nextPoll=millis_now()+(success?(quiet?10000:2000):(2000U<<failures));
    auto count=snapshot.rows.size();
    post(std::move(snapshot));
    if (!report) return {};
    return success?"AGENTS ONLINE "+std::to_string(count)+"\n":"AGENTS FAILED\n";
}
}
