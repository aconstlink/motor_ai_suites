#pragma once
#include <vector>
#include <cstdint>

namespace sample {
struct scatter_vertex { motor::math::vec3f_t position, color; };
inline std::vector<scatter_vertex> scatter_near(motor::math::vec3f_t eye) {
    using V=motor::math::vec3f_t;
    constexpr double pi=3.141592653589793, radius=800000, reach=1150;
    constexpr int rows=74666;
    std::vector<scatter_vertex> verts;
    const double lat=std::asin(std::clamp(double(eye.y()),-1.,1.)), lon=std::atan2(eye.z(),eye.x());
    const int center=int((lat/pi+0.5)*rows), span=int(reach/radius*rows/pi)+2;
    for(int row=std::max(0,center-span);row<=std::min(rows-1,center+span);++row){
        const double a=((row+.5)/rows-.5)*pi;
        const int cols=std::max(1,int(2*rows*std::cos(a))), middle=int((lon/(2*pi)+.5)*cols);
        const int width=std::min(cols,int(2*reach/(pi*radius/rows))+5);
        for(int j=0;j<width;++j){
            int col=(middle+j-width/2+cols)%cols;
            uint32_t seed=uint32_t(row)*0x9e3779b9u+uint32_t(col)*0x85ebca6bu;
            auto rand01=[&](){seed^=seed>>16;seed*=0x7feb352du;seed^=seed>>15;seed*=0x846ca68bu;seed^=seed>>16;return float(seed>>8)/16777216.f;};
            const double la=((row+.12+.76*rand01())/rows-.5)*pi;
            const double lo=((col+.12+.76*rand01())/cols-.5)*2*pi;
            V n(float(std::cos(la)*std::cos(lo)),float(std::sin(la)),float(std::cos(la)*std::sin(lo)));
            if((n-eye).length()>reach/radius)continue;
            const float h=float(ground_metres(n.x(),n.y(),n.z()));
            if(h<5)continue;
            const bool tree=h<740 && rand01()<.55f+.32f*float(std::sin(n.x()*180)*std::sin(n.z()*154));
            if(!tree && rand01()>.18f)continue;
            V east(float(-std::sin(lo)),0,float(std::cos(lo))), north=n.crossed(east);
            V root=n*(800000.f+h-1.6f);
            const float yaw=rand01()*6.283f, scale=tree?10.f+13.f*rand01():2.8f+5.f*rand01();
            const float tint=.8f+.4f*rand01();
            auto tier=[&](float bottom,float top,float r0,float r1,V color,int sides){
                for(int k=0;k<sides;++k){
                    auto tangent=[&](int i){float angle=yaw+6.2831853f*i/sides;return east*std::cos(angle)+north*std::sin(angle);};
                    V d=tangent(k),e=tangent(k+1);
                    V a0=root+(n*bottom+d*r0)*scale,b0=root+(n*bottom+e*r0)*scale;
                    V a1=root+(n*top+d*r1)*scale,b1=root+(n*top+e*r1)*scale;
                    V c=color*(tint*(.8f+.24f*d.x()+.16f*d.z()));
                    verts.insert(verts.end(),{{a0,c},{b0,c},{a1,c}});
                    if(r1>0)verts.insert(verts.end(),{{a1,c},{b0,c},{b1,c}});
                }
            };
            if(tree){
                tier(-.05f,.43f,.052f,.035f,V(.23f,.13f,.069f),5);
                if((n-eye).length()*radius<420){
                    for(int layer=0;layer<6;++layer)for(int branch=0;branch<6;++branch){
                        float y=.17f+.132f*layer, r=(.29f-.036f*layer)*(.77f+.42f*rand01());
                        float angle=yaw+1.0472f*branch+2.39f*layer+.21f*rand01();
                        V d=east*std::cos(angle)+north*std::sin(angle), w=n.crossed(d);
                        V tip=root+(n*(y-.055f)+d*r)*scale, base=root+n*((y+.14f)*scale);
                        V mid=root+(n*y+d*(.69f*r))*scale;
                        V l=mid+w*(.39f*r*scale),right=mid-w*(.39f*r*scale);
                        V c=V(.07f,.19f,.087f)*(tint*(.85f+.18f*d.x()+.04f*layer));
                        verts.insert(verts.end(),{{base,c},{l,c},{tip,c},{base,c},{tip,c},{right,c}});
                    }
                }else{
                    tier(.18f,.72f,.24f,0,V(.065f,.18f,.081f),7);
                    tier(.42f,.87f,.21f,0,V(.086f,.23f,.10f),7);
                }
                tier(.66f,1.f,.145f,0,V(.12f,.29f,.126f),7);
            }else{
                tier(-.35f,.48f,1.f,.76f,V(.38f,.34f,.29f),6);
                tier(.48f,.78f,.76f,0,V(.52f,.49f,.43f),6);
            }
            if(h<670 && (n-eye).length()*radius<270){
                for(int blade=0;blade<16;++blade){
                    V foot=root+n*1.6f+east*((rand01()-.5f)*3.f)+north*((rand01()-.5f)*3.f);
                    V dir=east*std::cos(float(blade))+north*std::sin(float(blade));
                    V c=V(.22f,.31f,.10f)*(.7f+.55f*rand01());
                    verts.insert(verts.end(),{{foot-dir*.15f,c},{foot+dir*.15f,c},{foot+n*(.65f+.9f*rand01())+dir*.32f,c}});
                }
            }
        }
    }
    return verts;
}
inline const char* scatter_shader(){return R"(
config planet_scatter {
 vertex_shader { in vec3_t pos : position ; in vec3_t tint : color0 ; out vec4_t pos : position ; out vec3_t tint : texcoord0 ;
 vec4_t u_up ; vec4_t u_fwd ; vec4_t u_right ; vec4_t u_view ;
 void main(){
 vec3_t rel = in.pos - u_up.xyz*(800000.0+u_up.w) ;
 vec3_t look = u_fwd.xyz*cos(u_fwd.w)+u_up.xyz*sin(u_fwd.w) ;
 vec3_t vert = u_up.xyz*cos(u_fwd.w)-u_fwd.xyz*sin(u_fwd.w) ;
 float_t d = dot(rel,look) ; float_t nz = max(0.7,u_up.w*0.0002) ; float_t far_z = 4500000.0 ;
 out.pos = vec4_t(dot(rel,u_right.xyz)/(0.5463*u_view.x),dot(rel,vert)/0.5463,((far_z+nz)*d-2.0*far_z*nz)/(far_z-nz),d) ;
 out.tint = in.tint ;
 } }
 pixel_shader { in vec3_t tint : texcoord0 ; out vec4_t color : color ; vec4_t u_weather ; vec4_t u_up ;
 void main(){ vec3_t sun = normalize(vec3_t(cos(u_weather.x),0.57,sin(u_weather.x))) ;
 out.color = vec4_t(in.tint*(0.2+3.2*max(0.0,dot(u_up.xyz,sun))),1.0) ; } }
})";}
}
