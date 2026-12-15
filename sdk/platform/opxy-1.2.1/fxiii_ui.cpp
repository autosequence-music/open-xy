#include "fxiii_project.hpp"
#include <opxy/q31.hpp>
#include "input_monitor_popup.hpp"
#include "stock_browser.hpp"


using namespace opxy;
using namespace opxy::platform;

extern "C" {
u32 sdk_extensions_key_queue(const u32*) __asm__("sdk_extensions_key_queue");
extern volatile u32 gui[12] __asm__("fxiii_gui");
}
volatile u32 gui[12];
namespace {
bool armed,active,down,choosing;
constexpr u32 count=sizeof sends_catalog/sizeof sends_catalog[0];
stock_browser::StockSelector<count> selector;
u32 choice;
input_monitor_popup::Popup badge;
bool badgeStarted;
void draw_badge() {
    if(!badgeStarted) {
        stock<void(void*,u32,const char*)>(0x8d520844)(&badge,0,"fxiii.svg");
        badgeStarted=true;
    }
    if(!badge.svg) stock<void(void*)>(0x8d520ce0)(&badge);
    if(badge.svg) stock<void(void*,u32)>(0x8d51fe1c)(&badge,0);
}
u32 consumed;
i32 values[4];
bool ready, enabled;
u32 serial;
void publish(bool reset) {
    serial = (serial+1) & 0x1fffff;
    const u32 header = (serial<<10) | (reset ? 512 : 0) | (enabled ? 256 : 0) | choice;
    stock<void(u32,i32)>(0x8d4dc84c)(128,header);
    for (u32 i=0;i<4;++i)
        stock<void(u32,i32)>(0x8d4dc84c)(129+i,values[i]);
    stock<void(u32,i32)>(0x8d4dc84c)(137,serial);
    gui[7]=enabled ? sends_catalog[choice].id : 0xffffffffu;
    ++gui[11];
}
void change_routing(bool on) {
    if (!ready) {
        choice=0;
        for (u32 i=0;i<4;++i) values[i]=sends_catalog[0].defaults[i];
        ready=true;
    }
    enabled=on;
    publish(true);
    stock<void()>(0x8d585ee8)();
}
void select_send(void*,u32 row) {
    choosing=false;
    if(row>=count || (ready && choice==row)) return;
    choice=row;
    for(u32 i=0;i<4;++i) values[i]=sends_catalog[row].defaults[i];
    gui[7]=sends_catalog[row].id;
    ready=true;
    publish(true);
    stock<void()>(0x8d585ee8)();
}
void cancel(void*) { choosing=false; }
void pick() {
    const char* names[count];
    for(u32 i=0;i<count;++i)
        names[i]=at<const char>(0x8d4cc380+48*sends_catalog[i].id+16);
    choosing=selector.open(at<const char>(0x8400b4b4),names,count,choice,
                           {nullptr,select_send,cancel,nullptr},15);
}
bool aux8() { return word(kScreen)==1 && byte(kSelectedTrack)==15; }
bool editing() { return active && aux8(); }
bool sends() { return enabled && word(kScreen)==3 && byte(kSelectedTrack)<8 &&
                     word(0x080238bc)==2 && shift_held(); }
bool plain() {
    if (shift_held()) return false;
    for (u32 k=0;k<56;++k) if(k!=21 && stock<u32(u32)>(0x8d5b7d7c)(k)) return false;
    return true;
}
using input_monitor_popup::Popup;
Popup popup;
bool constructed, bound;
u32 shown;
void number(char* p,u32 x) {
    if (x>=100) *p++=char('0'+x/100);
    if (x>=10) *p++=char('0'+(x/10)%10);
    *p++=char('0'+x%10);
    *p=0;
}
void row(u32 i,const char* name,const char* value) {
    if(!popup.rows[i] || !popup.values[i]) return;
    if(popup.icons[i]) popup.icons[i]->visible=0;
    popup.rows[i]->visible=1;
    const i32 identity[9]={1024,0,0,0,1024,0,0,0,1024};
    stock<void(void*,const i32*)>(0x8d5f06a6)(popup.rows[i],identity);
    char caption[32];
    u32 n=0;
    while(*name && n<15) caption[n++]=*name++;
    for(u32 k=0;k<3;++k) caption[n++]=' ';
    while(*value && n<31) caption[n++]=*value++;
    caption[n]=0;
    const i32 matrix[9]={930,0,0,0,930,0,154*1024,static_cast<i32>(57+40*i)*1024,1024};
    stock<void(void*,const i32*)>(0x8d5f06a6)(popup.values[i],matrix);
    set_text(popup.values[i],caption);
}
void draw(u32 view) {
    if(!constructed) {
        stock<void(Popup*,u32,const char*)>(0x8d520844)(&popup,0,"fx_send.svg");
        constructed=true;
    }
    if(!popup.svg) stock<void(Popup*)>(0x8d520ce0)(&popup);
    if(!popup.svg) return;
    if(!bound) { stock<void(Popup*)>(0x8d53b04c)(&popup); bound=true; }
    if(shown!=view) stock<void(Popup*)>(0x8d53adc4)(&popup);
    shown=view;
    const void* doc=popup.svg;
    popup.svg=nullptr;
    stock<void(Popup*,i32)>(0x8d53ae00)(&popup,0);
    popup.svg=doc;
    char val[12];
    {
        const u32 base=stock<u32(u32)>(0x8d587708)(byte(kSelectedTrack));
        if(!base) return;
        const char* const labels[4]={"tape","FX I  ","FX II ","FX III"};
        for(u32 i=0;i<4;++i) {
            const u32 x=word(base+0x3864+4*(20+((i+1)&3)));
            number(val,((x>>8)*100)>>23);
            row(i,labels[i],x ? val : "no send");
        }
    }
    stock<void(Popup*,u32)>(0x8d51fe1c)(&popup,0);
}
}
fxiii::State fxiii::snapshot() {
    State state = {};
    if (ready) {
        state.effect = sends_catalog[choice].name;
        state.enabled = enabled;
        for (u32 i=0;i<4;++i) state.values[i]=values[i];
    }
    return state;
}
extern "C" {
u32 sdk_master_project() __asm__("sdk_master_project");
void sdk_project_new() __asm__("sdk_project_new");
void sdk_project_stock_new() __asm__("sdk_project_stock_new");
}
void sdk_project_new() {
    fxiii::pendingProject=nullptr;
    sdk_project_stock_new();
}
// The loader fills the inactive buffer. Only consume it once published.
u32 sdk_master_project() {
    const u32 project=stock<u32()>(0x8d584210)();
    ready=enabled=armed=active=choosing=false;
    choice=0;
    for(u32 i=0;i<4;++i) values[i]=0;
    if(project && fxiii::pendingProject==at<void>(project)) {
        const auto& state=fxiii::pendingState;
        for(u32 row=0;row<count;++row) {
            const char* a=state.effect;
            const char* b=sends_catalog[row].name;
            while(*a && *a==*b) { ++a; ++b; }
            if(*a || *b) continue;
            choice=row;
            ready=true;
            enabled=state.enabled;
            for(u32 i=0;i<4;++i) values[i]=state.values[i];
            break;
        }
    }
    fxiii::pendingProject=nullptr;
    publish(true);
    return project;
}
u32 sdk_extensions_key_queue(const u32* event) {
    const u32 key=event[0];
    const bool pressed=event[1]!=0;
    // Consume both edges so the underlying FX II never gets the click.
    const u32 bit=key<32 ? 1u<<key : 0;
    if(consumed & bit) {
        if(!pressed) consumed &= ~bit;
        return 0x08023c78;
    }
    if(editing() && pressed && key==9 && shift_held() && byte(0x08023c48)) {
        consumed |= bit;
        active=false;
        change_routing(false);
        return 0x08023c78;
    }
    if(editing() && pressed && byte(0x08023c48) && (key==6 || (key>=10 && key<=13))) {
        consumed |= bit;
        if(key==6 && shift_held()) pick();
        return 0x08023c78;
    }
    if(choosing || (active && word(kScreen)==9)) {
        stock<void(const u32*)>(0x8c0b5d58)(event);
        return 0x08023c78;
    }
    const bool eight=key==21 && pressed && !down && byte(0x08023c48) && plain();
    if(key==21) down=pressed;
    if(pressed && ((key>=2 && key<=5) || (key>=14 && key<21) || (key>=6 && key<=9)))
        active=armed=false;
    stock<void(const u32*)>(0x8c0b5d58)(event);
    if(!aux8() && !choosing) active=armed=false;
    else if(eight) {
        active=armed && !active;
        armed=true;
        if(active && !enabled) change_routing(true);
        // All four knobs reach the send editor only on the engine tab.
        if(active && word(0x0801eae4)!=0)
            stock<void(u32,u32)>(0x8c08f74c)(0x08014db4,0);
    }

    gui[0]=armed; gui[1]=active; gui[2]=key;
    return 0x08023c78;
}
bool fxiii_skip_popup() { return sends(); }
void fxiii_frame(u32 selected) {
    gui[3]=selected; gui[4]=word(0x080238bc); gui[5]=word(0x0801eae4);
    if(!aux8() && !choosing) active=armed=false;
    const u32 view=sends() ? 1 : editing() ? 2 : 0;
    gui[6]=view;
    if(view==1) draw(view);
    else shown=0;
    if(view==2 && selected==21) draw_badge();
}
// Scope the shadow values to the stock send page render only.
void fxiii_page(u32 page) {
    static u32 pattern, saved[5];
    if(pattern) {
        *at<u32>(pattern+24)=saved[4];
        for(u32 i=0;i<4;++i) *at<u32>(pattern+0x3864+4*i)=saved[i];
        pattern=0;
    }
    if(page!=21 || !editing()) return;
    if(!ready) return;
    pattern=stock<u32(u32)>(0x8d587708)(15);
    if(!pattern) return;
    saved[4]=word(pattern+24);
    *at<u32>(pattern+24)=sends_catalog[choice].id;
    for(u32 i=0;i<4;++i) {
        saved[i]=word(pattern+0x3864+4*i);
        *at<i32>(pattern+0x3864+4*i)=values[i];
    }
}
u32 fxiii_row(u32 index) {

    return sends() && index>=20 && index<=23 ? 20+((index+1)&3) : index;
}
bool fxiii_turn(u32 index,u32 event) {
    gui[8]=index;
    if(!editing()) return false;
    if(event && index<4) {
        const i32 delta=*at<const i32>(event);
        gui[9]=delta;
        if(ready) {
            const i32 before=values[index];
            values[index]=opxy::q31::add(values[index],delta);
            if(values[index]<0) values[index]=0;
            gui[10]=values[index];
            if(before!=values[index]) {
                publish(false);
                stock<void()>(0x8d585ee8)();
            }
        }
    }
    return true;
}

extern "C" {
u32 sdk_fxiii_send(u32,u32,u32,u32) __asm__("sdk_fxiii_send");
u32 sdk_fxiii_turn(u32,u32,u32,u32) __asm__("sdk_fxiii_turn");
u32 sdk_effect_turn(u32,u32,u32,u32) __asm__("sdk_effect_turn");
}
u32 sdk_fxiii_send(u32 project,u32 track,u32 index,u32 event) {
    return stock<u32(u32,u32,u32,u32)>(0x8d5ad5bc)(project,track,fxiii_row(index),event);
}
u32 sdk_fxiii_turn(u32 project,u32 track,u32 index,u32 event) {
    if(track==15 && fxiii_turn(index,event)) return 1;
    return sdk_effect_turn(project,track,index,event);
}
