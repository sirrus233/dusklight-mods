"""Run in an x64 Visual Studio developer prompt. No game, disc or save needed."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve()
here = Path(__file__).resolve().parent
def read(path):
    return (root / path).read_text(encoding="utf-8")

def method(source, name):
    start = source.index("void dMeter2_c::" + name + "() {")
    return source[start:source.index("\n}", start)+2]

meter = read("src/d/d_meter2.cpp")
draw = read("include/d/d_meter2_draw.h")
game = read("include/d/d_com_inf_game.h")
horse = read("src/d/actor/d_a_alink_horse.inc")
assert "setDoStatus(BUTTON_STATUS_WHOOP)" in horse
assert meter.index("    moveButtonA();") < meter.index("    move2DContents();")
assert "mpMeterDraw->drawButtonA(mDoStatus" in method(meter,"moveButtonA")
ids = dict(re.findall(r"/\* 0x([0-9a-fA-F]+) \*/ (BUTTON_STATUS_\w+),", game))
constants = "\n".join(f"constexpr u8 {name}=0x{num};" for num,name in ids.items())
flags = "\n".join(re.findall(r"bool isEmphasis\w+\(\) \{[^}]+\}",draw))
# Compile the SDK's unmodified selection and allocation decisions with small
# stand-ins for the heap, message lookup, visibility timers and actual drawing.
source = r'''
#include <cassert>
#include <cstdio>
#include <vector>
#include <utility>
using u8=unsigned char;
struct JKRHeap {};
JKRHeap* dComIfGp_getSubHeap2D(int) {return nullptr;}
JKRHeap* mDoExt_setCurrentHeap(JKRHeap* p) {return p;}
int lockFlag=0;
bool floating=false;
bool dMeter2Info_isFloatingMessageVisible(){return floating;}
bool dMeter2Info_is2DActiveTouchArea(){return false;}
int dComIfGp_isHeapLockFlag(){return lockFlag;}
void dComIfGp_setHeapLockFlag(int v){lockFlag=v;}
void dComIfGp_offHeapLockFlag(int){lockFlag=0;}
#define JKR_NEW new
#define JKR_DELETE delete
struct Draw {
    u8 field_0x761{},field_0x762{},field_0x763{},field_0x764{},field_0x765{},field_0x766{},field_0x767{},field_0x768[3]{};
    int getActionString(int id,int,void*) {return id;}
''' + flags + r'''
};
struct dMeterButton_c {
    std::vector<std::pair<int,int>> labels;
    bool a=false,b=false,r=false,z=false,closed=false;
    bool isSetButton(int){return true;}
    bool isClose(){return closed;}
    void setString(int id,int button,int slot,int){
        assert(slot==labels.size());
        labels.emplace_back(button,id);
    }
    template<class... Rest> void _execute(int,bool A,bool B,bool R,bool Z,Rest...){
        a=A;b=B;r=R;z=Z;
    }
};
struct dMeter2_c {
    Draw* mpMeterDraw{};
    Draw* getMeterDrawPtr(){return mpMeterDraw;}
    dMeterButton_c* mpEmpButton{};
    JKRHeap* field_0x108{};
    u8 field_0x201{},mDoStatus{},mAStatus{},mRStatus{},mZStatus{},m3DStatus{},mCStickStatus{},mSButtonStatus{},mBottleStatus{},mItemStatus[4]{};
    unsigned mStatus{};
    void move2DContents();
    void check2DContents();
    ~dMeter2_c(){delete mpEmpButton;}
};
''' + constants + "\n" + method(meter,"move2DContents") + "\n" + method(meter,"check2DContents") + r'''
#include "center_filter.hpp"
void original(dMeter2_c* m){m->move2DContents();}
void run(dMeter2_c& m,bool a=true,bool r=true){
    auto& d=*m.mpMeterDraw;
    const auto oldA=d.field_0x761,oldR=d.field_0x768[2],action=m.mDoStatus;
    center_prompts::update(&m,a,r,original);
    assert(d.field_0x761==oldA && d.field_0x768[2]==oldR && action==m.mDoStatus);
}
int main(){
    static_assert(BUTTON_STATUS_WHOOP==0x28);
    for(int id=0;id<256;id++){
        Draw d{}; d.field_0x761=7;
        dMeter2_c m{};m.mpMeterDraw=&d;m.mDoStatus=u8(id);lockFlag=0;
        run(m);
        assert(!m.mpEmpButton && !m.field_0x201);
        run(m,false);
        auto* p=m.mpEmpButton;
        assert(p && p->a && p->labels.size()==1 && p->labels[0]==std::make_pair(0,id));
        p->labels.clear();
        run(m);
        assert(!p->a && p->labels.empty() && !m.field_0x201);
    }
    puts("All 256 A status bytes, including Whoop and dynamic 0x81, suppressed and restored.");
    for(int id=0;id<256;id++) for(bool suppressR:{false,true}){
        Draw d{};d.field_0x761=d.field_0x762=d.field_0x768[2]=7;
        dMeter2_c m{};m.mpMeterDraw=&d;m.mDoStatus=BUTTON_STATUS_WHOOP;
        m.mAStatus=BUTTON_STATUS_ATTACK;m.mRStatus=u8(id);lockFlag=0;
        run(m,true,suppressR);
        auto* p=m.mpEmpButton;
        const bool keep=!suppressR || (id!=BUTTON_STATUS_GRAB && id!=BUTTON_STATUS_PICK_UP);
        assert(p && !p->a && p->b && p->r==keep && p->labels.size()==1+keep);
        assert(p->labels[0].first==1 && (!keep || p->labels[1].first==2));
    }
    puts("B and R slot order and both R settings passed for all status bytes.");
    Draw d{}; d.field_0x761=7;
    dMeter2_c m{};m.mpMeterDraw=&d;lockFlag=0;floating=true;
    run(m);assert(m.mpEmpButton && !m.mpEmpButton->a);
    floating=false;d.field_0x764=7;run(m);assert(m.mpEmpButton->z);
    d.field_0x764=0;d.field_0x765=d.field_0x762=7;
    m.mAStatus=m.m3DStatus=42;m.mpEmpButton->labels.clear();run(m);
    assert(m.mpEmpButton->labels.size()==1 && m.mpEmpButton->labels[0].first==13);
    puts("Floating message allocation, Z and combined stick+B preserved.");
}
'''
# The closed-widget branch is unreachable in the fixture, but compile it too.
source = source.replace("struct JKRHeap {};", "struct JKRHeap {void freeAll(){}};")
with tempfile.TemporaryDirectory() as temp:
    cpp = Path(temp)/"check.cpp"
    cpp.write_text(source,encoding="utf-8")
    subprocess.run(["cl","/nologo","/EHsc","/std:c++20","/utf-8","/I"+str(here),str(cpp)],cwd=temp,check=True)
    subprocess.run([str(Path(temp)/"check.exe")],cwd=temp,check=True)
