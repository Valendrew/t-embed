// Shared LVGL drawing primitives live in screen.cpp.
void drawAgents(const Shell& shell,const string& status,uint64_t now,bool changed) {
    using namespace agents;
    auto& m=shell.monitor;
    auto& rows=m.data.rows;
    auto feed=m.status(shell.network==Link::Online,now);
    bool live=feed==Feed::Online;
    auto view=live?m.view:View::Face;
    static View previous=View::Face;
    static lv_obj_t *info,*head,*focus,*foot,*hint,*title,*sub,*led,*mouth;
    static lv_obj_t *eyes[2],*names[3],*states[3],*ids[3],*dots[3];
    if (changed || previous!=view) {
        previous=view;
        logicalText.clear();
        lv_obj_clean(lv_screen_active());
        lv_obj_remove_flag(lv_screen_active(),LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(lv_screen_active(),lv_color_hex(paper),0);
        head=label(13,10,186,&dial_13);
        info=label(199,10,108,&dial_13,ink,LV_TEXT_ALIGN_RIGHT);
        box(13,31,294,1,line);
        if (view==View::List) {
            focus=box(9,39,302,38,accent,4);
            for (int i=0;i<3;i++) {
                names[i]=label(17,46+i*42,87,&dial_19);
                ids[i]=label(105,51+i*42,46,&dial_13);
                states[i]=label(151,51+i*42,150,&dial_13,ink,LV_TEXT_ALIGN_RIGHT);
            }
        } else {
            box(13,133,294,1,line);
            foot=label(13,143,210,&dial_13);
            hint=label(224,143,83,&dial_13,grey,LV_TEXT_ALIGN_RIGHT);
            // A small orange bench robot. Only the eyes, beacon and grille move.
            box(57,49,4,13,grey);
            led=box(54,42,10,10,ink,5);
            box(13,76,96,23,grey,5);
            box(33,111,17,9,line,3); box(72,111,17,9,line,3);
            box(19,58,84,56,accent,11);
            box(25,65,72,37,paper,8);
            for (int i=0;i<2;i++) eyes[i]=box(39+i*33,73,10,16,ink,4);
            mouth=box(55,92,12,3,ink,1);
            for (int i=0;i<3;i++) dots[i]=box(49+i*9,106,6,3,paper,1);
            sub=label(125,53,182,&dial_13,grey);
            title=label(125,75,182,&dial_19);
        }
    }
    const char* labels[]={"Needs attention","Working","Finished","Disconnected","No sessions"};
    put(info,status);
    if (view==View::List) {
        put(head,"SESSIONS  /  "+number(m.index+1)+" OF "+number(rows.size()));
        int start=std::max(0,std::min(m.index-1,int(rows.size())-3));
        lv_obj_set_y(focus,39+(m.index-start)*42);
        for (int i=0;i<3;i++) {
            int k=start+i;
            bool exists=k<int(rows.size());
            bool selected=k==m.index;
            for (auto obj:{names[i],ids[i],states[i]})
                lv_obj_set_style_text_color(obj,lv_color_hex(selected?paper:obj==ids[i]?grey:ink),0);
            put(names[i],exists?rows[k].name():"");
            put(ids[i],exists?rows[k].id.substr(0,4):"");
            put(states[i],exists?labels[int(rows[k].state)]:"");
        }
        return;
    }
    bool detail=view==View::Detail;
    auto state=!live?State::Disconnected:detail?rows[m.index].state:m.summary();
    put(head,detail?"AGENTS  /  SESSION":"AGENTS");
    if (live) {
        int claude=0;
        for (auto& row:rows) claude+=row.claude;
        put(sub,detail?string(rows[m.index].name())+"  /  "+rows[m.index].id.substr(0,8):
            "CODEX "+number(rows.size()-claude)+"  CLAUDE "+number(claude));
        put(title,labels[int(state)]);
    } else {
        const char* messages[]={"Pair over USB","Connecting","No updates","Online",
                                "Status stale","Relay offline","Access denied","Invalid update"};
        put(sub,feed==Feed::Unpaired?"SETUP":"COMPANION");
        put(title,shell.network!=Link::Online?"Wi-Fi offline":messages[int(feed)]);
    }
    put(foot,detail?"ID  "+rows[m.index].id:live?(rows.empty()?"Waiting for activity":"DIAL   Sessions"):
        feed==Feed::Stale?"No update for 90s":"HOLD   Apps");
    put(hint,detail?"BTN Back":"BTN Apps");
    bool off=state==State::Disconnected, busy=state==State::Working;
    bool alert=state==State::Attention, done=state==State::Finished;
    bool blink=now%4400>=4170;
    int look=busy?int(now/800%3)*4-4:0;
    for (int i=0;i<2;i++) {
        int h=off||blink||done?4:alert?19:14;
        lv_obj_set_size(eyes[i],done||off?15:10,h);
        lv_obj_set_pos(eyes[i],39+i*33+look-(done||off?2:0),81-h/2-(done?3:0));
        lv_obj_set_style_bg_color(eyes[i],lv_color_hex(off?line:ink),0);
    }
    lv_obj_set_size(mouth,alert?6:done?20:12,alert?6:3);
    lv_obj_set_pos(mouth,alert?58:done?51:55,alert?91:92);
    lv_obj_set_style_bg_color(mouth,lv_color_hex(off?line:ink),0);
    lv_obj_set_style_bg_color(led,lv_color_hex(off?grey:alert && now/500%2?ink:accent),0);
    for (int i=0;i<3;i++)
        lv_obj_set_style_bg_color(dots[i],lv_color_hex(busy && int(now/400%3)==i?ink:paper),0);
}
