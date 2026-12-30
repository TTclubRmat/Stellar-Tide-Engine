// SPDX-License-Identifier: AGPL-3.0-only
StructuredBuffer<float> w:register(t0);
StructuredBuffer<uint> positions:register(t1);
RWStructuredBuffer<float> result:register(u0);
groupshared float values[128];
groupshared float4 policies[128];
float4 get4(uint i){return float4(w[i],w[i+1],w[i+2],w[i+3]);}
[numthreads(128,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    const uint base=group.x*(2*M+5);
    uint hole=positions[base];
    float v=0;
    float4 policy=0;
#if N==5
    for(uint t=lane;t<256;t+=128){
        float a=w[625*256+t];
        [unroll] for(uint p=0;p<25;p++)a+=w[256*positions[base+5+p]+t];
        a=saturate(a);a*=a;
        v+=a*w[626*256+t];
        [unroll]for(uint d=0;d<4;d++)policy[d]+=a*w[627*256+1+(4*hole+d)*256+t];
    }
    if(lane==0)v+=w[627*256];
#else
    for(uint i=lane;i<24*M;i+=128){
        bool goal=i>=16*M;
        uint j=goal?i-16*M:i;
        uint c=goal?32:64;
        uint q=goal?j/8:j/16;
        uint h=goal?(j%8)*4:(j%16)*4;
        uint row=base+5+(goal?M:0);
        uint lut=goal?M*M*9*64:0;
        uint layer=M*M*9*96+(goal?389:0);
        float4 a=get4(layer+h);
        [unroll]for(int k=0;k<9;k++){
            int y=int(q/N)+k/3-1,x=int(q%N)+k%3-1;
            if(x>=0&&y>=0&&x<N&&y<N){
                uint slot=positions[row+y*N+x];
                if(slot<M*M)a+=get4(lut+(slot*9+k)*c+h);
            }
        }
        a=max(a,0);
        v+=dot(a,get4(layer+c+h));
        if(h==0)v+=w[layer+6*c];
        [unroll]for(uint d=0;d<4;d++){
            uint dest=goal?positions[base+1+d]:hole;
            if(q==dest){
                policy[d]+=dot(a,get4(layer+(2+d)*c+h));
                if(h==0)policy[d]+=w[layer+6*c+1+d];
            }
        }
    }
#endif
    values[lane]=v;policies[lane]=policy;
    GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint gap=64;gap>0;gap>>=1){
        if(lane<gap){values[lane]+=values[lane+gap];policies[lane]+=policies[lane+gap];}
        GroupMemoryBarrierWithGroupSync();
    }
    if(lane==0){
        result[5*group.x]=values[0];
        [unroll]for(uint d=0;d<4;d++)result[5*group.x+d+1]=policies[0][d];
    }
}
