string metric(int value,const string& unit="") {
    return value<0?"--":std::to_string(value)+unit;
}
string elapsed(int sec) {
    return sec<60?metric(sec,"s"):sec<3600?metric(sec/60,"m"):
           sec<86400?metric(sec/3600,"h")+" "+metric(sec/60%60,"m"):
                     metric(sec/86400,"d")+" "+metric(sec/3600%24,"h");
}
string powerState(int flags) {
    if (flags<0) return "Power unknown";
    if (flags&1) return "Low voltage";
    if (flags&14) return "Limited now";
    if (flags&0x10000) return "Past low voltage";
    return flags&0xe0000?"Past limit":"Power OK";
}
void drawSystems(const Shell& shell,const string& status,uint64_t now,bool changed) {
    using agents::Feed;
    static lv_obj_t *head,*info,*focus,*name[2],*state[2],*values[2][3],*lines[4],*foot;
    static bool detail=false;
    auto& data=shell.machines;
    int index=shell.machine;
    if (changed || detail!=shell.detail) {
        detail=shell.detail;
        logicalText.clear();
        lv_obj_clean(lv_screen_active());
        lv_obj_remove_flag(lv_screen_active(),LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(lv_screen_active(),lv_color_hex(paper),0);
        head=label(13,10,186,&dial_13);
        info=statusBar();
        box(13,31,294,1,line);
        if (!detail) {
            const char* columns[]={"CPU","RAM","TEMP"};
            for (int j=0;j<3;j++)
                put(label(137+57*j,37,53,&dial_13,grey,LV_TEXT_ALIGN_RIGHT),columns[j]);
            focus=box(9,56,302,40,accent,4);
            for (int i=0;i<2;i++) {
                int y=56+i*44;
                name[i]=label(16,y,119,&dial_19);
                state[i]=label(16,y+22,122,&dial_13);
                for (int j=0;j<3;j++)
                    values[i][j]=label(136+57*j,y+8,54,&dial_19,ink,LV_TEXT_ALIGN_RIGHT);
            }
        } else {
            for (int j=0;j<4;j++) lines[j]=label(13,40+25*j,294,j?&dial_13:&dial_19,j==3?accent:ink);
            box(13,136,294,1,line);
        }
        foot=label(13,147,294,&dial_13,grey);
    }
    put(head,!detail?"SYSTEMS":index?"SYSTEMS  /  PI":"SYSTEMS  /  PC");
    putStatus(info,status,shell);
    const char* problem=shell.network!=Link::Online?"Wi-Fi offline":
        data.feed==Feed::Unpaired?"Pair Agents over USB":data.feed==Feed::Denied?"Access denied":
        data.feed==Feed::Connecting?"Connecting":data.feed==Feed::Invalid?"Invalid data":
        data.feed!=Feed::Online?"Relay unreachable":"";
    bool relay=shell.network==Link::Online && data.feed==Feed::Unreachable;
    if (!detail) lv_obj_set_y(focus,56+index*44);
    const char* bots[]={"Unknown","Stopped","Healthy","Unhealthy","Starting"};
    for (int i=0;i<2;i++) {
        auto& m=data.hosts[i];
        int age=data.age(i,now);
        bool live=!*problem && !m.shutdown && age>=0 && age<90;
        string stateText=*problem?"--":age<0?"No data":m.shutdown?"Shutdown":
                         !live?"Stale  "+elapsed(age):
                         m.up>=0 && m.up<300?"Boot  "+elapsed(m.up):"Online  "+elapsed(age);
        if (!detail) {
            auto color=lv_color_hex(i==index?paper:ink);
            lv_obj_set_style_text_color(name[i],color,0);
            lv_obj_set_style_text_color(state[i],lv_color_hex(i==index?paper:live?grey:accent),0);
            put(name[i],i?"Raspberry Pi":"PC");
            put(state[i],stateText);
            for (int j=0;j<3;j++) {
                lv_obj_set_style_text_color(values[i][j],color,0);
                put(values[i][j],!live?"--":j==2?metric(m.temp,"C"):metric(j?m.ram:m.cpu,"%"));
            }
            if (i==1) put(foot,*problem?string(problem)+(relay?"  /  Wi-Fi "+string(signalLabel(shell.signal)):""):"VINTED-BOT   /   "+string(live?bots[m.bot+1]:"Unknown"));
        } else if (i==index) {
            put(lines[0],*problem?problem:live?"Up  "+elapsed(m.up):stateText);
            put(lines[1],!live?"":"Disk free   "+(m.freeMiB<1024?metric(m.freeMiB," MiB"):metric(m.freeMiB/1024," GiB")));
            put(lines[2],!live?"":"Down  "+metric(m.rx)+"   Up  "+metric(m.tx)+"   KiB/s");
            put(lines[3],!live?"":i?"Vinted-bot   "+string(bots[m.bot+1]):
                "Battery   "+metric(m.battery,"%")+(m.charging==1?"   Charging":""));
            put(foot,*problem?"BTN   Back":live && i?powerState(m.power)+"   /   "+elapsed(age)+" ago":age<0?"Waiting for first report":"Last report   "+elapsed(age)+" ago");
        }
    }
}
