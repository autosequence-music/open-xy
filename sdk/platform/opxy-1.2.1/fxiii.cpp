#include "stock.hpp"

#include <opxy/q31.hpp>
using namespace opxy;
using namespace opxy::platform;
extern "C" {
void sdk_master_process(void*, i32*, i32*) __asm__("sdk_master_process");
extern volatile u32 receipt[12] __asm__("fxiii_receipt");
}
volatile u32 receipt[12];
namespace {

alignas(16) u32 storage[120];
alignas(16) i32 scratch[262144];
alignas(16) i32 block[2][64];
i32 params[58];
u32 process;
volatile u32 requested;
volatile i32 pendingValues[4];
volatile bool changed, enabled, reset;
u32 header, mask;
i32 staged[4];
u32 current, clearLeft;
bool initialized;
// Use the registered placement factory directly. Stock's dispatcher only
// knows sixteen objects. The delay takes its line pointer during init.
void start() {
    const u32 choice=requested;
    const NativeSend& entry=sends_catalog[choice];
    const u32 factory=word(0x8d4cc380+48*entry.id);
    if(!factory || !word(0x11b01d88+56)) return;
    for(u32 i=0;i<8;++i) params[i]=entry.defaults[i];
    for(u32 i=0;i<120;++i) storage[i]=0;
    if(stock<void*(void*)>(factory)(storage)!=storage) return;
    const u32 methods=storage[0];
    if(!methods) return;
    volatile u32* const line=at<volatile u32>(0x84a50b94);
    const u32 saved=*line;
    *line=reinterpret_cast<u32>(scratch);
    stock<void(void*,u32)>(word(methods+20))(storage,14);
    *line=saved;
    current=choice;
    initialized=true;
    process=word(methods+16);
    receipt[10]=reinterpret_cast<u32>(storage);
    receipt[11]=reinterpret_cast<u32>(scratch);
}
i32* pending;
inline void peak(u32 index, i32 x) {
    const u32 magnitude = x < 0 ? 0u - u32(x) : u32(x);
    if (magnitude > receipt[index]) receipt[index] = magnitude;
}
}
// The engine's third argument is a block-local, double-buffered aux output.
// Borrow once per block, after the instrument send loops. No work on GUI.
void fxiii_collect(u32 track, i32 level, const unsigned char* frame) {
    if (!enabled || track >= 8) return;
    i32* aux;
    __builtin_memcpy(&aux, frame - 0x7c, sizeof aux);
    const u32 address = reinterpret_cast<u32>(aux);
    if (address != 0x0803c400 && address != 0x0803d400) {
        ++receipt[9];
        return;
    }
    pending = aux;
    receipt[1] = address;
    peak(2,at<const i32>(0x84eab39c)[58*track+20]);
    peak(3,level);
}
// R3 already includes I and II. Use the same slot method and Q31
// send scaling for the third term before the stock dry ramp.
i32 fxiii_dry_reduction(u32 track,i32 level) {
    if(!enabled || reset || track>=8 || !process) return 0;
    const i32 send=at<const i32>(0x84eab39c)[58*track+20];
    if(!send) return 0;
    const i32 dry=stock<i32(void*,const i32*)>(word(storage[0]+28))(storage,params);
    return q31::multiply(q31::multiply(level,send),q31::subtract(q31::maximum,dry));
}
// The mixer left-shifts aux by 11. Reverse before processing and consume
// this block's external send. Preserve all stock dry and FX calculations.
void sdk_master_process(void* object, i32* left, i32* right) {
    ++receipt[0];
    i32* aux = pending;
    pending = nullptr;
    if(initialized && (reset || current!=requested || !enabled)) {
        process=0;
        initialized=false;
        clearLeft=sizeof scratch / sizeof scratch[0];
    }
    reset=false;
    if(!enabled) {
        receipt[10]=receipt[11]=0;
        stock_whole<void(void*,i32*,i32*),0x11a02c10>()(object,left,right);
        return;
    }
    // Clear a bounded slice each block before reusing the line for a new type.
    if(clearLeft) {
        clearLeft-=4096;
        __builtin_memset(scratch+clearLeft,0,4096*sizeof(i32));
    }
    if(!process && !clearLeft) start();
    if(process && changed) {
        for(u32 i=0;i<4;++i) params[i]=pendingValues[i];
        changed=false;
    }
    for(u32 i=0;i<64;++i) {
        for(u32 ch=0;ch<2;++ch) {
            const u32 n=2*i+ch;
            const i32 raw=aux ? aux[n] : 0;
            if(aux) aux[n]=0;
            block[ch][i]=raw/2048;
            peak(4,raw); peak(5,block[ch][i]);
            peak(7,stock_fx1_bus[n]); peak(8,stock_fx2_bus[n]);
        }
    }
    if(process) {
        stock<void(void*,i32*,i32*,const i32*)>(process)(storage,block[0],block[1],params);
        for(u32 i=0;i<64;++i) {
            peak(6,block[0][i]); peak(6,block[1][i]);
            left[i]=q31::add(left[i],block[0][i]);
            right[i]=q31::add(right[i],block[1][i]);
        }
    }
    stock_whole<void(void*,i32*,i32*),0x11a02c10>()(object,left,right);
}

extern "C" void sdk_master_receive(u32,u32,i32) __asm__("sdk_master_receive");
void sdk_master_receive(u32 base,u32 id,i32 value) {
    if(id==128) {
        header=u32(value);
        mask=0;
    } else if(id>=129 && id<133) {
        staged[id-129]=value;
        if(value>=0) mask |= 1u<<(id-129);
    } else if(id==137) {
        const u32 row=header & 255u;
        if(mask==15 && u32(value)==(header>>10) && row<sizeof sends_catalog/sizeof sends_catalog[0]) {
            for(u32 i=0;i<4;++i) pendingValues[i]=staged[i];
            requested=row;
            enabled=(header & 256u)!=0;
            if(header & 512u) reset=true;
            changed=true;
        }
        mask=0;
    } else stock<void(u32,u32,i32)>(0x8d50eb8c)(base,id,value);
}
