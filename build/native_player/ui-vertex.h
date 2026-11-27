// Unity 2019 VertexHelper.AddVert appends to eight List<T> instances, one
// per vertex attribute. Only the initialized, allocation-free path runs here.
namespace ui_vertex {
extern "C" Memory *sub_853c7cb8(State &,addr_t,Memory *);
constexpr addr_t addVert = 0x853c7cb8;

template<class T> static T load(addr_t address) {
    T value;
    std::memcpy(&value,reinterpret_cast<const void *>(address),sizeof(value));
    return value;
}

struct AttributeList {
    addr_t list, destination;
    uint32_t version;
};

static bool appendInitialized(State &state,addr_t helper) {
    // Position, Color32, UV0 through UV3, normal and tangent in field order.
    constexpr unsigned components[]{3,1,2,2,2,2,3,4};
    AttributeList attributes[8];
    uint32_t index=0;
    for(unsigned i=0;i<8;++i) {
        const addr_t list=load<addr_t>(helper+0x10+i*sizeof(addr_t));
        if(!list)return false;
        const addr_t array=load<addr_t>(list+0x10);
        const uint32_t size=load<uint32_t>(list+0x18);
        if(!array || size>=INT32_MAX || size>=load<uint32_t>(array+0x18))return false;
        if(i && size!=index)return false;
        for(unsigned previous=0;previous<i;++previous)
            if(attributes[previous].list==list)return false;
        index=size;
        attributes[i]={list,array+0x20+addr_t(size)*components[i]*4,load<uint32_t>(list+0x1c)};
    }

    // Preserve the raw component bits. AAPCS64 puts position and UV0/UV1
    // in SIMD registers, color in X1, and pads the stack before tangent.
    uint32_t vertex[19];
    for(unsigned i=0;i<3;++i)std::memcpy(vertex+i,&state.simd.v[i],4);
    vertex[3]=state.gpr.x1.dword;
    for(unsigned i=3;i<7;++i)std::memcpy(vertex+i+1,&state.simd.v[i],4);
    const addr_t stack=state.gpr.sp.qword;
    std::memcpy(vertex+8,reinterpret_cast<const void *>(stack),7*4);
    std::memcpy(vertex+15,reinterpret_cast<const void *>(stack+32),4*4);

    // Match List<T>.Add's size, value and version writes after every list
    // has passed validation. These value types contain no managed references.
    const auto newSize=index+1;
    const uint32_t *value=vertex;
    for(unsigned i=0;i<8;++i) {
        const auto &attribute=attributes[i];
        const auto newVersion=attribute.version+1;
        recomp::WriteGuestMemory(attribute.list+0x18,&newSize,sizeof(newSize));
        recomp::WriteGuestMemory(attribute.destination,value,components[i]*4);
        recomp::WriteGuestMemory(attribute.list+0x1c,&newVersion,sizeof(newVersion));
        value+=components[i];
    }
    return true;
}

static Memory *append(State &state,addr_t pc,Memory *memory) {
    const addr_t helper=state.gpr.x0.qword;
    // Let both pinned IL2CPP methods initialize their metadata normally.
    if(GetCurrentThreadId()!=owner || !helper || !(load<uint8_t>(0x879a4281)&1) ||
       !(load<uint8_t>(0x879a427a)&1) || !load<uint8_t>(helper+0x58) ||
       !appendInitialized(state,helper))
        return sub_853c7cb8(state,pc,memory);
    state.gpr.pc.qword=state.gpr.x30.qword;
    return memory;
}
}
