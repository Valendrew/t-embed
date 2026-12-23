#include "../firmware/apps/agents/protocol.hpp"
#include "../firmware/system/setup.hpp"
#include "../firmware/apps/systems/protocol.hpp"
#include <cassert>
using namespace dial;

int main() {
    {
        std::string pi=R"({"pi":{"cpu":5,"ram":32,"temp":48,"freeMiB":50000,"up":6200,"rxKiB":45,"txKiB":10,"shutdown":0,"bot":1,"power":0,"age":89}})";
        auto data=systems::parse(pi,100);
        assert(data.feed==agents::Feed::Online && data.hosts[1].bot==1);
        assert(data.age(0,200)==-1 && data.age(1,99)==89 && data.age(1,1100)==90);
        assert(systems::parse("{}",0).feed==agents::Feed::Online);
        assert(systems::parse(R"({"pc":{}})",0).feed==agents::Feed::Invalid);
        pi.replace(pi.find("bot")+5,1,"4");
        assert(systems::parse(pi,0).feed==agents::Feed::Invalid);
    }
    {
        using namespace agents;
        assert(cloudHost("t-embed-agents.example.workers.dev"));
        for (auto host:{"example.org","a.b.workers.dev.evil","a.b.workers.dev:443",
                        "a.b.workers.dev/path","x@y.b.workers.dev","a..workers.dev","-.b.workers.dev"})
            assert(!cloudHost(host));
        auto read=[](std::string rows) {
            return parse(R"({"ageMs":50,"status":"online","sessions":[)"+rows+"]}",100);
        };
        std::string first=R"({"id":"0123456789abcdef","agent":"codex","state":"working"})";
        auto data=read(first+R"(,{"id":"0123456789abcdee","agent":"claude","state":"attention"})");
        assert(data.feed==Feed::Online && data.expires==90050 && data.rows.size()==2);
        assert(data.rows[1].claude && data.rows[1].state==State::Attention);
        assert(read(first+","+first).feed==Feed::Invalid);
        assert(read("{}").feed==Feed::Invalid);
        assert(read(std::string(snapshotLimit,' ')).feed==Feed::Invalid);
        assert(parse(R"({"status":"online","sessions":[]})",0).feed==Feed::Invalid);
        assert(parse(R"({"status":"online","ageMs":90000,"sessions":[]})",0).feed==Feed::Stale);
        assert(parse(R"({"status":"unknown","sessions":[]})",0).feed==Feed::Unknown);
        assert(parse("invalid",0).feed==Feed::Invalid);
    }

    std::string disk=R"({"ssid":"old","key":"previous","refresh":"first","client":"demo","authorized":1750000000,"favorites":[{"name":"mix"}],"future":{"flag":true}})";
    const std::string packet=R"({"ssid":"new","key":"candidate"})";
    Json setup(nullptr,cJSON_Delete);
    int attempts=0, writes=0;
    bool available=false, writable=true;
    std::string active;
    auto join=[&](const Credentials& next) {
        ++attempts;
        if (next.ssid=="new" && !available) return false;
        active=next.ssid;
        return true;
    };
    auto save=[&](cJSON* obj) {
        return writeSetup(obj,[&](const char* data,size_t n) {
            ++writes;
            if (!writable) return false;
            disk.assign(data,n-1);
            return true;
        });
    };
    auto update=[&](std::string value) -> std::string {
        return changeWifi(setup,value,join,save);
    };
    auto reboot=[&]{setup.reset(cJSON_Parse(disk.c_str()));};
    assert(update(packet)=="NO SETUP");
    reboot();
    assert(update(R"({"ssid":"new","key":"short"})")=="INVALID");
    assert(update(R"({"ssid":"new","key":"candidate","refresh":"bad"})")=="INVALID");
    assert(update(packet+"junk")=="INVALID");
    assert(attempts==0 && writes==0);
    assert(update(packet)=="JOIN FAILED" && active=="old" && writes==0);
    assert(replaceString(setup.get(),"refresh","second") && save(setup.get()));
    available=true;
    writable=false;
    assert(update(packet)=="SAVE FAILED" && active=="old");
    assert(text(setup.get(),"key")=="previous");
    reboot();
    assert(text(setup.get(),"ssid")=="old");
    writable=true;
    assert(update(packet)=="SAVED" && active=="new");
    reboot();
    assert(text(setup.get(),"refresh")=="second");
    assert(replaceString(setup.get(),"refresh","third") && save(setup.get()));
    reboot();
    assert(text(setup.get(),"refresh")=="third" && text(setup.get(),"client")=="demo");
    assert(text(setup.get(),"ssid")=="new" && text(setup.get(),"key")=="candidate");
    assert(text(cJSON_GetArrayItem(field(setup.get(),"favorites"),0),"name")=="mix");
    assert(cJSON_IsTrue(field(field(setup.get(),"future"),"flag")));
    assert(replaceString(setup.get(),"refresh",std::string(8192,'x')));
    assert(!save(setup.get()));
}
