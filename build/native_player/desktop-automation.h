// Test only (REINCOMP_AUTOMATION=file): drive the game's own UI from a script, with no mouse, pad or
// window focus. The file holds one command, "<number> <verb> [arguments]"; when the number changes the
// command runs on Unity's main thread and the answer goes to "<file>.out" as "<number> ok|fail ..." and
// any lines of detail. build/native_player/automate.py is the client. It uses what the native controller
// focus knows (desktop-focus.h): the controls a finger could press now, each pressed through its own
// handler.
//
//   list [words]             the controls on screen: index, kind, name, place, parents and the text on them
//   tap TARGET [x,y]         press one (TARGET: #index from the last list, a name, or text:words on it;
//                            x,y in Unity pixels picks the nearest of several)
//   hold TARGET [x,y]        a long tap (DarkButton only)
//   scroll TARGET up|down|left|right   scroll the list TARGET sits in by most of a page
//   back                     the page's back arrow
//   touch X Y                a touch at shares of the screen from the top left (the field, a story)
//   shot PATH                save a screenshot (PNG), taken at the end of the frame
//   open SCREEN              one step toward Gacha, Organization, Enhance, Quest, Map, Library or Menu
//   state                    screen size, open dialogs, time scale
// Reading the screen:
//   text [words]             every text shown, with its place (Unity pixels from the bottom left)
//   where [words]            the screens, dialogs and scenes that are up (or any live script class matching words)
//   inspect TARGET | at X Y  a control (or the frontmost object at a pixel) and its parents, with their components
//   objects CLASS [words]    the live objects of a class (Namespace.Class), numbered for the REFs below
// Touching it:
//   tapat X Y                press whatever takes a tap at a pixel (list cells and others list does not show)
//   drag X1 Y1 X2 Y2 [ms]    a touch moved across the screen (shares from the top left); answers when done
//   wheel X Y NOTCHES        the mouse wheel at a point (shares)
//   key NAME|CODE            a key: enter, escape, space, tab, up, down, left, right, a letter, or a VK code
//   type [#n] TEXT           fill the n-th text field on screen
//   slider TARGET 0..1       set a slider
//   scrollto TARGET top|bottom|left|right|0..1   move the list TARGET sits in
//   speed N                  Time.timeScale (a fast-forward for stories and battles)
// The game's own objects (REF: Namespace.Class[#n], static:Namespace.Class, or #index of a control;
// then /field, /Method() or /index steps, as in Dark.Foo#0/_model/get_Items()/2):
//   get REF                  the value there
//   fields REF [words]       its fields and their values
//   methods REF [words]      its methods
//   call REF METHOD [args]   call one: numbers, true/false, "text", null, x,y for a Vector2, ref:REF for an object
//   set REF VALUE            write a field (the REF ends in /field)
//
// The Windows player runs it from its frame hook (native-frame-log.h) and the Linux player from its
// controller frame (pad_native.cpp, through pad-native-game.h, which includes the standard headers
// below before its namespace). touch, drag, wheel and key go through the player's own input
// (Touches), which the game takes only while its window is in front.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <sstream>
#include <string>
#include <vector>
namespace desktop_automation {
using namespace desktop_focus;

static std::string utf8(P text,size_t limit=96){
    std::string out;
    if(!text)return out;
    const int length=*reinterpret_cast<int32_t *>(static_cast<char *>(text)+0x10);
    auto chars=reinterpret_cast<const uint16_t *>(static_cast<char *>(text)+0x14);
    for(int i=0;i<length && out.size()<limit;++i){
        const unsigned c=chars[i];
        if(c=='\n' || c=='\r' || c=='\t')out+=' ';
        else if(c<0x80)out+=char(c);
        else if(c<0x800){out+=char(0xc0|c>>6);out+=char(0x80|(c&0x3f));}
        else{out+=char(0xe0|c>>12);out+=char(0x80|((c>>6)&0x3f));out+=char(0x80|(c&0x3f));}
    }
    return out;
}
// The text shown on a control: its own and its children's Text and TextMeshPro components, in tree
// order. Walked by hand (GetComponentsInChildren has generic namesakes a lookup by name could pick).
static void gatherText(P transform,std::string &out,int depth,int &budget){
    static P kinds[2]={};
    static bool ready=false;
    if(!ready){
        P a=type("UnityEngine.UI","Text"),b=type("TMPro","TMP_Text");
        kinds[0]=a?il2cpp_type_get_object(il2cpp_class_get_type(a)):nullptr;
        kinds[1]=b?il2cpp_type_get_object(il2cpp_class_get_type(b)):nullptr;
        ready=true;
    }
    if(!transform || depth>6 || budget<=0)return;
    --budget;
    P object=get(transform,"get_gameObject");
    bool shown=false;
    if(!object || !value(get(object,"get_activeInHierarchy"),shown) || !shown)return;
    for(P kind:kinds){
        P label=kind?componentOf(object,kind):nullptr;
        const std::string text=label?utf8(get(label,"get_text")):std::string();
        if(!text.empty() && out.size()<160){
            if(!out.empty())out+=" | ";
            out+=text;
        }
    }
    int children=0;
    value(get(transform,"get_childCount"),children);
    for(int i=0;i<children && budget>0;++i)gatherText(get(transform,"GetChild",{&i}),out,depth+1,budget);
}
static std::string textOf(P control){
    std::string out;
    int budget=60;
    gatherText(get(control,"get_transform"),out,0,budget);
    return out;
}
static std::string parentsOf(P control){
    std::string out;
    P node=get(get(control,"get_transform"),"get_parent");
    for(int depth=0;node && depth<3;++depth,node=get(node,"get_parent"))out=nameOf(node)+(out.empty()?"":"/")+out;
    return out;
}
static const char *kindName(Kind kind){
    static constexpr const char *names[]={"button","click","slider","gesture","screen","backdrop"};
    return names[kind];
}
static bool contains(const std::string &text,const std::string &words){
    auto lower=[](std::string s){for(char &c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;};
    return lower(text).find(lower(words))!=std::string::npos;
}
static std::string describe(size_t index){
    const Item &item=items[index];
    char line[96];
    std::snprintf(line,sizeof line,"#%zu %s %s @%.0f,%.0f",index,kindName(item.kind),nameOf(item.object).c_str(),item.x,item.y);
    return std::string(line)+" in "+parentsOf(item.object)+" text: "+textOf(item.object);
}
// TARGET [x,y]: the control meant, or -1 with why.
static int find(const std::string &target,const std::string &place,std::string &why){
    scan();
    if(!scanning.done){why="the controls on screen could not be read";return -1;}
    if(target.size()>1 && target[0]=='#'){
        const int index=std::atoi(target.c_str()+1);
        if(index>=0 && size_t(index)<items.size())return index;
        why="no control "+target+" ("+std::to_string(items.size())+" on screen)";
        return -1;
    }
    float want[2]{};
    const bool placed=std::sscanf(place.c_str(),"%f,%f",&want[0],&want[1])==2;
    const bool byText=target.rfind("text:",0)==0;
    int best=-1,matches=0;
    float bestDistance=1e30f;
    for(size_t i=0;i<items.size();++i){
        const bool match=byText?contains(textOf(items[i].object),target.substr(5)):nameOf(items[i].object)==target;
        if(!match)continue;
        ++matches;
        const float distance=placed?std::hypot(items[i].x-want[0],items[i].y-want[1]):float(matches);
        if(distance<bestDistance){bestDistance=distance;best=int(i);}
    }
    if(best<0)why="nothing on screen matches "+target+" ("+std::to_string(items.size())+" controls)";
    return best;
}
// Where a UI object's centre is on screen (Unity pixels from the bottom left).
static bool screenPos(P component,float (&position)[2]){
    P transform=get(component,"get_transform");
    float rect[4],world[3];
    if(!transform || !value(get(transform,"get_rect"),rect))return false;
    float centre[]={rect[0]+rect[2]*.5f,rect[1]+rect[3]*.5f,0.f};
    if(!value(get(transform,"TransformPoint",{centre}),world))return false;
    static P casterClass=type("UnityEngine.UI","GraphicRaycaster");
    static P casterType=casterClass?il2cpp_type_get_object(il2cpp_class_get_type(casterClass)):nullptr;
    P caster=casterType?get(component,"GetComponentInParent",{casterType}):nullptr;
    P camera=caster?get(caster,"get_eventCamera"):nullptr,box=nullptr;
    static P utility=type("UnityEngine","RectTransformUtility");
    return call(utility,nullptr,"WorldToScreenPoint",{camera,world},&box) && value(box,position);
}
static std::string className(P cls){
    if(!cls)return "?";
    const std::string ns=il2cpp_class_get_namespace(cls);
    return (ns.empty()?"":ns+".")+il2cpp_class_get_name(cls);
}
static bool endsWith(const std::string &text,const char *tail){
    const size_t n=std::strlen(tail);
    return text.size()>=n && text.compare(text.size()-n,n,tail)==0;
}
static void splitName(const std::string &name,std::string &ns,std::string &leaf){
    const auto dot=name.rfind('.');
    ns=dot==std::string::npos?"":name.substr(0,dot);
    leaf=dot==std::string::npos?name:name.substr(dot+1);
}
static P classNamed(const std::string &name){
    std::string ns,leaf;
    splitName(name,ns,leaf);
    return type(ns.c_str(),leaf.c_str());
}
static P liveOf(const std::string &name){
    std::string ns,leaf;
    splitName(name,ns,leaf);
    return all(ns.c_str(),leaf.c_str());
}
static std::string showObject(P object){
    if(!object)return "null";
    P cls=classOf(object);
    if(className(cls)=="System.String")return "\""+utf8(object,400)+"\"";
    std::string out=className(cls);
    static P unityObject=type("UnityEngine","Object");
    if(unityObject && il2cpp_class_is_subclass_of(cls,unityObject,false))out+=" '"+nameOf(object)+"'";
    else if(endsWith(out,"[]"))out+=" length "+std::to_string(length(object));
    else if(il2cpp_class_get_method_from_name(cls,"get_Count",0)){
        int n=0;
        if(value(get(object,"get_Count"),n))out+=" count "+std::to_string(n);
    }
    return out;
}
// Whether a type's storage is the value itself (a number, an enum, a struct) and not a reference.
static bool isValue(P t){
    const int kind=il2cpp_type_get_type(t);
    return (kind>=2 && kind<=13) || kind==17 || kind==24 || kind==25 ||
           (kind==21 && il2cpp_class_is_valuetype(il2cpp_class_from_type(t)));
}
// A struct shown or typed as numbers: how many floats, or 0.
static int floatsOf(P t){
    const int kind=il2cpp_type_get_type(t);
    if(kind!=17)return 0;
    const std::string name=className(il2cpp_class_from_type(t));
    return name=="UnityEngine.Vector2"?2:name=="UnityEngine.Vector3"?3:0;
}
static bool isEnum(P t){
    return il2cpp_type_get_type(t)==17 && il2cpp_class_is_enum(il2cpp_class_from_type(t));
}
static std::string showValue(P t,const void *data){
    const int kind=il2cpp_type_get_type(t);
    auto as=[&](auto sample){std::memcpy(&sample,data,sizeof sample);return sample;};
    char line[96]="";
    switch(kind){
    case 2:return as(uint8_t())?"true":"false";
    case 3:case 7:return std::to_string(as(uint16_t()));
    case 4:return std::to_string(as(int8_t()));
    case 5:return std::to_string(as(uint8_t()));
    case 6:return std::to_string(as(int16_t()));
    case 8:return std::to_string(as(int32_t()));
    case 9:return std::to_string(as(uint32_t()));
    case 10:case 24:return std::to_string(as(int64_t()));
    case 11:case 25:return std::to_string(as(uint64_t()));
    case 12:std::snprintf(line,sizeof line,"%g",as(float()));return line;
    case 13:std::snprintf(line,sizeof line,"%g",as(double()));return line;
    }
    if(!isValue(t))return showObject(as(P()));
    const std::string name=className(il2cpp_class_from_type(t));
    if(isEnum(t))return std::to_string(as(int32_t()))+" ("+name+")";
    if(const int count=floatsOf(t)){
        float v[3]{};
        std::memcpy(v,data,size_t(count)*4);
        std::snprintf(line,sizeof line,count==2?"%g,%g":"%g,%g,%g",v[0],v[1],v[2]);
        return line;
    }
    return "struct "+name;
}
static std::string showField(P holder,P field){
    P t=il2cpp_field_get_type(field);
    const int flags=il2cpp_field_get_flags(field);
    if(flags&0x40)return "(constant)";
    if(!(flags&0x10))
        return holder?showValue(t,static_cast<const char *>(holder)+il2cpp_field_get_offset(field)):"(needs an object)";
    // A static: read into a buffer, so only what surely fits in it.
    if(isValue(t) && !isEnum(t) && il2cpp_type_get_type(t)>13)return "struct "+className(il2cpp_class_from_type(t));
    unsigned char raw[16]{};
    invoke("il2cpp_field_static_get_value",field,raw);
    return showValue(t,raw);
}
// A place in the game's objects (see the top of the file).
struct Ref {
    P cls{},object{};
    bool fixed=false;     // static: no object, the class's static members
    bool plain=false;     // a number, an enum or a struct: text only
    std::string text;
};
// Call a method; the answer lands in to (an object, or text for a value). False with why when it threw.
static bool invokeMethod(P method,P instance,P *args,Ref &to,std::string &why){
    P error=nullptr;
    P result=reinterpret_cast<P>(invoke("il2cpp_runtime_invoke",method,instance,args,&error));
    if(error){why=std::string(il2cpp_method_get_name(method))+" threw "+className(classOf(error));return false;}
    P t=il2cpp_method_get_return_type(method);
    to={};
    if(il2cpp_type_get_type(t)==1){to.plain=true;to.text="done";return true;}
    if(isValue(t)){
        to.plain=true;
        to.text=result?showValue(t,reinterpret_cast<P>(invoke("il2cpp_object_unbox",result))):"null";
        return true;
    }
    to.object=result;
    to.cls=classOf(result);
    to.text=showObject(result);
    return true;
}
static bool resolve(const std::string &ref,Ref &r,std::string &why){
    std::vector<std::string> steps;
    std::istringstream parts(ref);
    for(std::string step;std::getline(parts,step,'/');)steps.push_back(step);
    if(steps.empty() || steps[0].empty()){why="no object named";return false;}
    std::string head=steps[0];
    r={};
    if(head[0]=='#'){
        const int index=std::atoi(head.c_str()+1);
        if(index<0 || size_t(index)>=items.size()){why="no control "+head+" in the last list";return false;}
        r.object=items[size_t(index)].object;
    }else{
        if(head.rfind("static:",0)==0){r.fixed=true;head=head.substr(7);}
        int index=0;
        if(const auto mark=head.find('#');mark!=std::string::npos){index=std::atoi(head.c_str()+mark+1);head=head.substr(0,mark);}
        r.cls=classNamed(head);
        if(!r.cls){why="no class "+head;return false;}
        if(!r.fixed){
            P live=liveOf(head);
            if(index<0 || index>=length(live)){why="no live "+head+" #"+std::to_string(index)+" ("+std::to_string(length(live))+" live)";return false;}
            r.object=at(live,index);
        }
    }
    if(r.object)r.cls=classOf(r.object);
    for(size_t i=1;i<steps.size();++i){
        const std::string &step=steps[i];
        if(step.empty())continue;
        if(r.plain || (!r.object && !r.fixed)){why="nothing to look into at /"+step+" ("+r.text+")";return false;}
        P holder=r.object,cls=r.cls;
        if(endsWith(step,"()")){
            const std::string name=step.substr(0,step.size()-2);
            P method=il2cpp_class_get_method_from_name(cls,name.c_str(),0);
            if(!method){why="no "+name+"() in "+className(cls);return false;}
            if(!invokeMethod(method,holder,nullptr,r,why))return false;
        }else if(std::isdigit(static_cast<unsigned char>(step[0]))){
            int index=std::atoi(step.c_str());
            const std::string name=className(cls);
            if(endsWith(name,"[]")){
                if(index>=length(holder)){why="index "+step+" past the end ("+std::to_string(length(holder))+")";return false;}
                // Arrays of objects only: an array of values has no object to hand on.
                r={};
                r.object=at(holder,index);
                r.cls=classOf(r.object);
            }else{
                P method=il2cpp_class_get_method_from_name(cls,"get_Item",1);
                if(!method){why=name+" has no index";return false;}
                P args[]={&index};
                if(!invokeMethod(method,holder,args,r,why))return false;
            }
        }else{
            P field=il2cpp_class_get_field_from_name(cls,step.c_str());
            if(!field){why="no field "+step+" in "+className(cls);return false;}
            P t=il2cpp_field_get_type(field);
            const bool shared=il2cpp_field_get_flags(field)&0x10;
            if(!shared && !holder){why=step+" needs an object";return false;}
            r={};
            if(isValue(t)){
                r.plain=true;
                r.text=showField(holder,field);
            }else if(shared)invoke("il2cpp_field_static_get_value",field,&r.object);
            else std::memcpy(&r.object,static_cast<const char *>(holder)+il2cpp_field_get_offset(field),sizeof(P));
            r.cls=classOf(r.object);
        }
    }
    if(!r.plain)r.text=r.object?showObject(r.object):r.fixed?"class "+className(r.cls):"null";
    return true;
}
// Words split at spaces; "a quoted one" keeps its spaces.
static std::vector<std::string> wordsOf(std::istringstream &rest){
    std::vector<std::string> out;
    std::string line,word;
    std::getline(rest>>std::ws,line);
    bool quoted=false,any=false;
    for(char c:line){
        if(c=='"'){quoted=!quoted;any=true;}
        else if(c==' ' && !quoted){if(any)out.push_back(word);word.clear();any=false;}
        else if(c!='\r' && c!='\n'){word+=c;any=true;}
    }
    if(any)out.push_back(word);
    return out;
}
// A value typed in a command, stored as a type wants it. False when it does not fit.
static bool parseValue(P t,const std::string &text,std::array<unsigned char,16> &raw){
    const int kind=il2cpp_type_get_type(t);
    raw={};
    auto put=[&](auto v){std::memcpy(raw.data(),&v,sizeof v);return true;};
    char *end=nullptr;
    if(kind==2)return put(uint8_t(text=="true" || text=="1"));
    if(kind==12 || kind==13){
        const double v=std::strtod(text.c_str(),&end);
        return end!=text.c_str() && (kind==12?put(float(v)):put(v));
    }
    if(floatsOf(t)){
        float v[3]{};
        if(std::sscanf(text.c_str(),"%f,%f,%f",&v[0],&v[1],&v[2])<2)return false;
        std::memcpy(raw.data(),v,sizeof v);
        return true;
    }
    if(!isEnum(t) && !(kind>=3 && kind<=11) && kind!=24 && kind!=25)return false;
    const long long v=std::strtoll(text.c_str(),&end,0);
    return end!=text.c_str() && put(v);
}
static P componentsOf(P gameObject){
    static P componentClass=type("UnityEngine","Component");
    static P componentType=componentClass?il2cpp_type_get_object(il2cpp_class_get_type(componentClass)):nullptr;
    return gameObject && componentType?get(gameObject,"GetComponents",{componentType}):nullptr;
}
// A game object and its parents, nearest first, with what sits on each.
static std::string lineage(P gameObject){
    std::string out;
    P node=gameObject?get(gameObject,"get_transform"):nullptr;
    for(int depth=0;node && depth<6;++depth,node=get(node,"get_parent")){
        out+="\n"+std::string(size_t(depth)*2,' ')+nameOf(node)+":";
        P list=componentsOf(get(node,"get_gameObject"));
        for(int i=0;i<length(list);++i)out+=(i?", ":" ")+className(classOf(at(list,i)));
    }
    return out;
}
// Press what takes a tap at a pixel: the nearest of the frontmost object and its parents that has the
// game's OnTap(Vector2) or Unity's OnPointerClick.
static std::string tapAt(float x,float y){
    P hit=frontAt(x,y);
    if(!hit)return "fail nothing there";
    float pos[2]={x,y};
    P node=get(hit,"get_transform");
    for(int depth=0;node && depth<10;++depth,node=get(node,"get_parent")){
        P list=componentsOf(get(node,"get_gameObject"));
        for(int pass=0;pass<2;++pass)for(int i=0;i<length(list);++i){
            P part=at(list,i),cls=classOf(part);
            bool ok=false;
            if(!pass){
                P method=il2cpp_class_get_method_from_name(cls,"OnTap",1);
                if(!method || std::strcmp(il2cpp_type_get_name(il2cpp_method_get_param(method,0)),"UnityEngine.Vector2"))continue;
                ok=call(cls,part,"OnTap",{pos});
            }else{
                if(!il2cpp_class_get_method_from_name(cls,"OnPointerClick",1))continue;
                desktop_skip::HitTest test;
                int left=0;
                if(!test.init())return "fail no event system";
                call(classOf(test.pointer),test.pointer,"set_position",{pos});
                call(classOf(test.pointer),test.pointer,"set_button",{&left});
                ok=call(cls,part,"OnPointerClick",{test.pointer});
            }
            ++changes;
            return (ok?"ok pressed ":"fail it threw: ")+nameOf(node)+" ("+className(cls)+") under "+nameOf(hit);
        }
    }
    return "fail nothing takes a tap at "+nameOf(hit)+lineage(hit);
}
// The player's own input, for the commands that are a touch or a key and not a handler called.
// Points are shares of the screen from the top left. Windows: EngineCalls.dll's entries
// (desktop-input.h). Linux: pad_native.cpp sets them.
struct Touches {
    void (*edge)(bool down,float x,float y)=nullptr;
    void (*drag)(float x,float y)=nullptr;
    void (*wheel)(float x,float y,int delta)=nullptr;
    void (*key)(unsigned code)=nullptr;
};
static Touches &touches(){
    static Touches entries=[]{
        Touches out;
#ifdef _WIN32
        const HMODULE engine=GetModuleHandleW(L"EngineCalls.dll");
        out.edge=reinterpret_cast<decltype(out.edge)>(GetProcAddress(engine,"DesktopMouseEdge"));
        out.drag=reinterpret_cast<decltype(out.drag)>(GetProcAddress(engine,"DesktopMouseDrag"));
        out.wheel=reinterpret_cast<decltype(out.wheel)>(GetProcAddress(engine,"DesktopMouseWheel"));
        out.key=reinterpret_cast<decltype(out.key)>(GetProcAddress(engine,"DesktopKeyPress"));
#endif
        return out;
    }();
    return entries;
}
// The first live object of a class, or null.
static P firstOf(const char *ns,const char *name){
    P list=all(ns,name);
    return length(list)?at(list,0):nullptr;
}
// A touch moving across the screen over some frames; run() starts it and tick() finishes it.
struct Drag {
    bool on=false;
    float from[2]{},to[2]{};
    ULONGLONG start=0,ms=0;
};
static Drag dragging;
static std::string runMore(const std::string &verb,std::istringstream &rest);
static std::string run(const std::string &verb,std::istringstream &rest){
    std::string a,b;
    if(verb=="list"){
        std::getline(rest>>std::ws,a);
        scan();
        if(!scanning.done)return "fail the controls on screen could not be read";
        std::string out;
        size_t shown=0;
        for(size_t i=0;i<items.size();++i){
            const std::string line=describe(i);
            if(!a.empty() && !contains(line,a))continue;
            out+="\n"+line;
            ++shown;
        }
        return "ok "+std::to_string(shown)+" of "+std::to_string(items.size())+" controls"+out;
    }
    if(verb=="tap" || verb=="hold" || verb=="scroll"){
        // A target with spaces (text:two words) runs to the last word that is a place or a direction.
        std::vector<std::string> words;
        for(std::string word;rest>>word;)words.push_back(word);
        float probe[2];
        if(verb=="scroll"){
            if(words.size()<2)return "fail scroll TARGET up|down|left|right";
            b=words.back();words.pop_back();
        }else if(words.size()>1 && std::sscanf(words.back().c_str(),"%f,%f",&probe[0],&probe[1])==2){
            b=words.back();words.pop_back();
        }
        for(auto &word:words)a+=(a.empty()?"":" ")+word;
        if(a.empty())return "fail no target";
        std::string why;
        const int index=find(a,verb=="scroll"?std::string():b,why);
        if(index<0)return "fail "+why;
        const Item item=items[size_t(index)];
        const std::string what=describe(size_t(index));
        if(verb=="scroll"){
            const int direction=b=="up"?1:b=="down"?2:b=="left"?3:b=="right"?4:0;
            P scroller=scrollerOf(item.object);
            if(!direction || !scroller)return std::string("fail ")+(direction?"no list around ":"no such direction for ")+what;
            const bool moved=scrollBy(scroller,direction);
            ++changes;
            return (moved?"ok scrolled ":"ok at the end ")+what;
        }
        bool ok=false;
        if(verb=="hold"){
            ok=item.kind==Tap && press(item,"OnLongTap");
            if(ok)press(item,"OnEndLongTap");
        }else{
            if(item.kind==Gesture || item.kind==Backdrop)press(item,"down");
            ok=item.kind!=Slide && press(item,"OnTap");
        }
        ++changes;
        return (ok?"ok ":"fail not pressed: ")+what;
    }
    if(verb=="back"){
        scan();
        for(auto &item:items)if(item.kind!=Slide && nameOf(item.object)=="back_button"){
            const bool ok=press(item,"OnTap");
            ++changes;
            return ok?"ok back":"fail the back arrow did not take the press";
        }
        return "fail no back arrow on screen";
    }
    if(verb=="touch"){
        float x=0,y=0;
        if(!(rest>>x>>y))return "fail touch X Y (shares of the screen from the top left)";
        const auto edge=touches().edge;
        if(!edge)return "fail this player has no touch entry";
        edge(true,x,y);
        edge(false,x,y);
        ++changes;
        return "ok touched";
    }
    if(verb=="shot"){
        std::getline(rest>>std::ws,a);
        if(a.empty())return "fail shot PATH";
        static auto capture=reinterpret_cast<void(*)(P,int,int)>(registry.at("UnityEngine.ScreenCapture::CaptureScreenshot"));
        if(!capture)return "fail this player cannot take a screenshot";
        capture(reinterpret_cast<P>(invoke("il2cpp_string_new",a.c_str())),1,1);
        return "ok saving "+a;
    }
    if(verb=="open"){
        // One step toward a main screen, as -OpenScreen takes them (screen-route.h): the field's Mama
        // button, then the icon in Mama's room, or the footer's tab from another screen. The answer says
        // which step was taken; "arrived" once the screen is up. automate.py repeats it.
        struct Destination {const char *key,*ns,*name;};
        static constexpr Destination screens[]={
            {"Gacha","Dark.View.UserInterface","GachaTopScreenView"},
            {"Organization","Dark.View.UserInterface","OrganizationTopScreenView"},
            {"Enhance","Dark.View.UserInterface","EnhanceTopScreenView"},
            {"Quest","Dark.View.UserInterface.Outgame.Quest","QuestTopScreenView"},
            {"Map","Dark.View.UserInterface.Outgame.Quest","WorldMapScreenView"},
            {"Library","Dark.View.UserInterface.OutGame","LibraryTopScreenView"},
            {"Menu","Dark.View.UserInterface.OutGame","MenuTopScreenView"}
        };
        rest>>a;
        const Destination *to=nullptr;
        for(auto &screen:screens)if(a==screen.key)to=&screen;
        if(!to)return "fail open Gacha|Organization|Enhance|Quest|Map|Library|Menu";
        P object=nullptr;
        if(firstOf(to->ns,to->name))return "ok arrived";
        std::string method="OnTap",step;
        if(P room=firstOf("Dark.View.UserInterface","MomMenuController")){
            std::string field="_"+a+"Icon";
            field[1]=char(std::tolower(static_cast<unsigned char>(field[1])));
            object=screenObjectField(room,field.c_str());
            step="icon";
        }else if((object=firstOf("Dark.View.HeadUpDisplay.Footer","FooterButton"))){
            method+=a;
            step="footer";
        }else if((object=firstOf("Dark.View.HeadUpDisplay.Menu","MomMenuButtonAction"))){
            method="OnTapMomMenuButton";
            step="menu";
        }
        if(!object)return "fail no Mama button, room or footer on screen";
        P callback=il2cpp_class_get_method_from_name(classOf(object),method.c_str(),0),error=nullptr;
        if(!callback)return "fail no "+method;
        invoke("il2cpp_runtime_invoke",callback,object,nullptr,&error);
        ++changes;
        return error?"fail "+method+" threw":"ok step "+step;
    }
    if(verb=="state"){
        int w=0,h=0;
        screenSize(w,h);
        static P time=type("UnityEngine","Time");
        P box=nullptr;
        float scale=1;
        if(time && call(time,nullptr,"get_timeScale",{},&box))value(box,scale);
        char line[96];
        std::snprintf(line,sizeof line,"ok screen %dx%d dialogs %d timeScale %.2f",w,h,desktop_skip::openDialogs(),scale);
        return line;
    }
    return runMore(verb,rest);
}
// Reading the screen and the game's objects.
static std::string runMore(const std::string &verb,std::istringstream &rest){
    std::string a,b;
    if(verb=="text"){
        std::getline(rest>>std::ws,a);
        int w=0,h=0;
        screenSize(w,h);
        std::string out;
        int shown=0;
        static constexpr const char *kinds[][2]={{"UnityEngine.UI","Text"},{"TMPro","TMP_Text"}};
        for(auto &kind:kinds){
            P list=all(kind[0],kind[1]);
            for(int i=0;i<length(list) && shown<300;++i){
                P label=at(list,i);
                const std::string words=utf8(get(label,"get_text"),200);
                float spot[2]{};
                if(words.empty() || !screenPos(label,spot) || spot[0]<0 || spot[1]<0 || spot[0]>w || spot[1]>h)continue;
                char place[48];
                std::snprintf(place,sizeof place,"@%.0f,%.0f ",spot[0],spot[1]);
                const std::string line=place+nameOf(label)+": "+words;
                if(!a.empty() && !contains(line,a))continue;
                out+="\n"+line;
                ++shown;
            }
        }
        return "ok "+std::to_string(shown)+" texts"+out;
    }
    if(verb=="where"){
        std::getline(rest>>std::ws,a);
        std::map<std::string,int> seen;
        P list=all("UnityEngine","MonoBehaviour");
        for(int i=0;i<length(list);++i){
            const std::string name=className(classOf(at(list,i)));
            const bool wanted=a.empty()
                ?(contains(name,"Screen") || contains(name,"Dialog") || contains(name,"Scene")) && !contains(name,"Button") && !contains(name,"Cell")
                :contains(name,a);
            if(wanted)++seen[name];
        }
        std::string out;
        for(auto &[name,count]:seen)out+="\n"+name+(count>1?" x"+std::to_string(count):"");
        return "ok "+std::to_string(seen.size())+" kinds"+out;
    }
    if(verb=="inspect"){
        std::getline(rest>>std::ws,a);
        float x=0,y=0;
        if(std::sscanf(a.c_str(),"at %f %f",&x,&y)==2){
            P hit=frontAt(x,y);
            return hit?"ok frontmost"+lineage(hit):"fail nothing there";
        }
        std::string why;
        const int index=find(a,"",why);
        if(index<0)return "fail "+why;
        return "ok "+describe(size_t(index))+lineage(get(items[size_t(index)].object,"get_gameObject"));
    }
    if(verb=="objects"){
        rest>>a;
        std::getline(rest>>std::ws,b);
        if(a.empty() || !classNamed(a))return "fail objects Namespace.Class [words]: no class "+a;
        P list=liveOf(a);
        std::string out;
        int shown=0;
        for(int i=0;i<length(list) && shown<80;++i){
            P object=at(list,i);
            const std::string line="#"+std::to_string(i)+" "+className(classOf(object))+" '"+nameOf(object)+"' in "+parentsOf(object);
            if(!b.empty() && !contains(line,b))continue;
            out+="\n"+line;
            ++shown;
        }
        return "ok "+std::to_string(length(list))+" live"+out;
    }
    if(verb=="get" || verb=="fields" || verb=="methods"){
        rest>>a;
        std::getline(rest>>std::ws,b);
        Ref r;
        std::string why;
        if(!resolve(a,r,why)){
            // The methods of a class need no live object.
            if(verb!="methods" || a.find('/')!=std::string::npos || !(r.cls=classNamed(a.substr(0,a.find('#')))))return "fail "+why;
            r.object=nullptr;
            r.text="class "+className(r.cls);
        }
        if(verb=="get")return "ok "+r.text;
        if(r.plain || !r.cls)return "fail "+a+" is "+r.text;
        std::string out;
        int shown=0;
        for(P cls=r.cls;cls && shown<400;cls=il2cpp_class_get_parent(cls)){
            const std::string ns=il2cpp_class_get_namespace(cls);
            if(cls!=r.cls && (ns.rfind("UnityEngine",0)==0 || ns=="System"))break;
            P it=nullptr;
            if(verb=="fields")while(P field=il2cpp_class_get_fields(cls,&it)){
                const std::string line=std::string(il2cpp_field_get_flags(field)&0x10?"static ":"")+
                    il2cpp_type_get_name(il2cpp_field_get_type(field))+" "+il2cpp_field_get_name(field)+" = "+showField(r.object,field);
                if(!b.empty() && !contains(line,b))continue;
                out+="\n"+line;
                ++shown;
            }
            else while(P method=il2cpp_class_get_methods(cls,&it)){
                std::string line=std::string(il2cpp_type_get_name(il2cpp_method_get_return_type(method)))+" "+il2cpp_method_get_name(method)+"(";
                for(uint32_t p=0;p<il2cpp_method_get_param_count(method);++p)
                    line+=std::string(p?", ":"")+il2cpp_type_get_name(il2cpp_method_get_param(method,p));
                line+=")";
                if(!b.empty() && !contains(line,b))continue;
                out+="\n"+line;
                ++shown;
            }
            out+="\n-- "+className(cls);
        }
        return "ok "+r.text+out;
    }
    if(verb=="call"){
        auto words=wordsOf(rest);
        if(words.size()<2)return "fail call REF METHOD [arguments]";
        Ref r;
        std::string why;
        if(!resolve(words[0],r,why))return "fail "+why;
        if(r.plain || (!r.object && !r.fixed))return "fail "+words[0]+" is "+r.text;
        const size_t count=words.size()-2;
        P method=il2cpp_class_get_method_from_name(r.cls,words[1].c_str(),int(count));
        if(!method)return "fail no "+words[1]+" with "+std::to_string(count)+" arguments in "+className(r.cls);
        std::vector<std::array<unsigned char,16>> stored(count);
        std::vector<P> args(count);
        for(size_t i=0;i<count;++i){
            const std::string &word=words[i+2];
            P t=il2cpp_method_get_param(method,uint32_t(i));
            if(isValue(t)){
                if(!parseValue(t,word,stored[i]))return "fail argument "+std::to_string(i+1)+" is a "+il2cpp_type_get_name(t);
                args[i]=stored[i].data();
            }else if(word=="null")args[i]=nullptr;
            else if(word.rfind("ref:",0)==0){
                Ref other;
                if(!resolve(word.substr(4),other,why) || other.plain)return "fail argument "+std::to_string(i+1)+": "+why;
                args[i]=other.object;
            }else if(il2cpp_type_get_type(t)==14)args[i]=reinterpret_cast<P>(invoke("il2cpp_string_new",word.c_str()));
            else return "fail argument "+std::to_string(i+1)+" is a "+il2cpp_type_get_name(t)+": pass null or ref:REF";
        }
        Ref result;
        if(!invokeMethod(method,r.object,args.data(),result,why))return "fail "+why;
        ++changes;
        return "ok "+result.text;
    }
    if(verb=="set"){
        auto words=wordsOf(rest);
        const auto cut=words.empty()?std::string::npos:words[0].rfind('/');
        if(words.size()!=2 || cut==std::string::npos)return "fail set REF/field VALUE";
        Ref r;
        std::string why;
        if(!resolve(words[0].substr(0,cut),r,why))return "fail "+why;
        if(r.plain || (!r.object && !r.fixed))return "fail "+words[0].substr(0,cut)+" is "+r.text;
        P field=il2cpp_class_get_field_from_name(r.cls,words[0].substr(cut+1).c_str());
        if(!field)return "fail no field "+words[0].substr(cut+1)+" in "+className(r.cls);
        P t=il2cpp_field_get_type(field);
        const int flags=il2cpp_field_get_flags(field),kind=il2cpp_type_get_type(t);
        if(flags&0x40 || (!(flags&0x10) && !r.object))return "fail that field cannot be written here";
        std::array<unsigned char,16> raw{};
        if(isValue(t)){
            if(!parseValue(t,words[1],raw))return std::string("fail the field is a ")+il2cpp_type_get_name(t);
            if(flags&0x10)invoke("il2cpp_field_static_set_value",field,raw.data());
            else{
                const size_t size=floatsOf(t)?size_t(floatsOf(t))*4:kind==2 || kind==4 || kind==5?1:kind==3 || kind==6 || kind==7?2:
                                  kind==10 || kind==11 || kind==13 || kind==24 || kind==25?8:4;
                std::memcpy(static_cast<char *>(r.object)+il2cpp_field_get_offset(field),raw.data(),size);
            }
        }else{
            P object=nullptr;
            if(kind==14 && words[1]!="null")object=reinterpret_cast<P>(invoke("il2cpp_string_new",words[1].c_str()));
            else if(words[1]!="null")return std::string("fail the field is a ")+il2cpp_type_get_name(t)+": only null fits";
            if(flags&0x10)invoke("il2cpp_field_static_set_value",field,object);
            else invoke("il2cpp_field_set_value",r.object,field,object);
        }
        ++changes;
        return "ok "+words[0]+" = "+showField(r.object,field);
    }
    if(verb=="tapat"){
        float x=0,y=0;
        if(!(rest>>x>>y))return "fail tapat X Y (Unity pixels from the bottom left, as list and text give them)";
        return tapAt(x,y);
    }
    if(verb=="drag"){
        Drag next;
        double ms=400;
        if(!(rest>>next.from[0]>>next.from[1]>>next.to[0]>>next.to[1]))return "fail drag X1 Y1 X2 Y2 [ms] (shares of the screen from the top left)";
        rest>>ms;
        const auto edge=touches().edge;
        if(!edge || !touches().drag)return "fail this player has no touch entry";
        next.on=true;
        next.start=GetTickCount64();
        next.ms=ULONGLONG(std::clamp(ms,50.,20000.));
        edge(true,next.from[0],next.from[1]);
        dragging=next;
        return "";      // tick() answers when the touch is lifted
    }
    if(verb=="wheel"){
        float x=0,y=0;
        int notches=0;
        if(!(rest>>x>>y>>notches))return "fail wheel X Y NOTCHES (shares of the screen from the top left; up is positive)";
        const auto wheel=touches().wheel;
        if(!wheel)return "fail this player has no wheel entry";
        wheel(x,y,notches*120);
        ++changes;
        return "ok wheel";
    }
    if(verb=="key"){
        rest>>a;
        static constexpr struct {const char *name;unsigned code;} keys[]={
            {"enter",13},{"escape",27},{"space",32},{"tab",9},{"back",8},{"left",37},{"up",38},{"right",39},{"down",40}};
        unsigned code=0;
        for(auto &key:keys)if(a==key.name)code=key.code;
        if(!code && a.size()==1)code=unsigned(std::toupper(static_cast<unsigned char>(a[0])));
        if(!code)code=unsigned(std::strtoul(a.c_str(),nullptr,0));
        const auto press=touches().key;
        if(!press)return "fail this player has no key entry";
        if(!code || code>255)return "fail key NAME|CODE";
        press(code);
        ++changes;
        return "ok key "+std::to_string(code)+" (the game takes keys only while its window is in front)";
    }
    if(verb=="type"){
        int index=0;
        rest>>std::ws;
        if(rest.peek()=='#'){rest.get();rest>>index;}
        std::getline(rest>>std::ws,a);
        while(!a.empty() && (a.back()=='\n' || a.back()=='\r'))a.pop_back();
        std::vector<P> fields;
        static constexpr const char *kinds[][2]={{"UnityEngine.UI","InputField"},{"TMPro","TMP_InputField"}};
        for(auto &kind:kinds){
            P list=all(kind[0],kind[1]);
            for(int i=0;i<length(list);++i)fields.push_back(at(list,i));
        }
        if(index<0 || size_t(index)>=fields.size())return "fail no text field #"+std::to_string(index)+" ("+std::to_string(fields.size())+" on screen)";
        P field=fields[size_t(index)];
        const bool ok=call(classOf(field),field,"set_text",{reinterpret_cast<P>(invoke("il2cpp_string_new",a.c_str()))});
        ++changes;
        return (ok?"ok typed into ":"fail not typed into ")+nameOf(field);
    }
    if(verb=="slider" || verb=="scrollto"){
        std::vector<std::string> words;
        for(std::string word;rest>>word;)words.push_back(word);
        if(words.size()<2)return verb=="slider"?"fail slider TARGET 0..1":"fail scrollto TARGET top|bottom|left|right|0..1";
        b=words.back();words.pop_back();
        for(auto &word:words)a+=(a.empty()?"":" ")+word;
        std::string why;
        const int index=find(a,"",why);
        if(index<0)return "fail "+why;
        const Item item=items[size_t(index)];
        float share=std::clamp(float(std::atof(b.c_str())),0.f,1.f);
        ++changes;
        if(verb=="slider"){
            if(item.kind!=Slide)return "fail not a slider: "+describe(size_t(index));
            return call(classOf(item.object),item.object,"set_normalizedValue",{&share})?"ok set "+describe(size_t(index)):"fail the slider did not move";
        }
        P scroller=scrollerOf(item.object);
        float pos[2]{};
        if(!scroller || !value(get(scroller,"get_normalizedPosition"),pos))return "fail no list around "+describe(size_t(index));
        // Unity counts up from the bottom; the game's DarkScrollRect counts down from the top.
        static P dark=type("Dark.View.UserInterface.ScrollView","DarkScrollRect");
        const bool down=classOf(scroller)==dark;
        if(b=="top")pos[1]=down?0.f:1.f;
        else if(b=="bottom")pos[1]=down?1.f:0.f;
        else if(b=="left")pos[0]=0;
        else if(b=="right")pos[0]=1;
        else pos[1]=down?share:1-share;
        return call(classOf(scroller),scroller,"set_normalizedPosition",{pos})?"ok moved the list":"fail the list did not move";
    }
    if(verb=="speed"){
        float scale=1;
        if(!(rest>>scale) || scale<0 || scale>100)return "fail speed N (1 is normal)";
        static P time=type("UnityEngine","Time");
        return call(time,nullptr,"set_timeScale",{&scale})?"ok speed set":"fail speed not set";
    }
    return "fail unknown command "+verb;
}
static void answer(const char *path,long long number,const std::string &text){
    const std::string line=std::to_string(number)+" "+text+"\n";
    const std::string out=std::string(path)+".out",temp=out+".tmp";
    if(FILE *result=std::fopen(temp.c_str(),"wb")){
        std::fwrite(line.data(),1,line.size(),result);
        std::fclose(result);
#ifdef _WIN32
        MoveFileExA(temp.c_str(),out.c_str(),MOVEFILE_REPLACE_EXISTING);
#else
        std::rename(temp.c_str(),out.c_str());
#endif
    }
}
// Once a frame.
static void tick(){
    static const char *path=std::getenv("REINCOMP_AUTOMATION");
    if(!path || !*path)return;
    static ULONGLONG next=0;
    static long long last=-1;
    const auto now=GetTickCount64();
    if(dragging.on){
        const float t=std::min(1.f,float(now-dragging.start)/float(dragging.ms));
        const float x=dragging.from[0]+(dragging.to[0]-dragging.from[0])*t,y=dragging.from[1]+(dragging.to[1]-dragging.from[1])*t;
        touches().drag(x,y);
        if(t<1)return;
        touches().edge(false,x,y);
        dragging.on=false;
        ++changes;
        answer(path,last,"ok dragged");
        return;
    }
    if(now<next)return;
    next=now+50;
    FILE *file=std::fopen(path,"rb");
    if(!file)return;
    char text[2048]{};
    const size_t read=std::fread(text,1,sizeof text-1,file);
    std::fclose(file);
    size_t end=read;
    while(end && std::isspace(static_cast<unsigned char>(text[end-1])))text[--end]=0;
    if(!end)return;
    std::istringstream line(text);
    long long number=-1;
    std::string verb;
    if(!(line>>number>>verb) || number==last)return;
    last=number;
    const std::string result=run(verb,line);
    if(!result.empty())answer(path,number,result);
}
}  // namespace desktop_automation
