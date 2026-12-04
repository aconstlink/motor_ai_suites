#pragma once

#include <motor/graphics/object/geometry_object.h>
#include <motor/noise/method/gradient_noise.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <vector>

namespace sample
{
    class alpine_basin
    {
        static constexpr int tiles=12, edge=64, cells=tiles*edge ;
        static constexpr float radius = 4800.0f, step = 2*radius/cells ;
        struct vertex { float x,y,z,nx,ny,nz,kind,tint ; } ;
        std::vector<float> heights ;
        std::array<float,4> shore_anchor{580.f,4.f,760.f,4.f};

        struct range { size_t first=0, count=0 ; } ;
        struct patch { std::array<range,4> spans{}, woods{} ; std::array<float,4> error{} ; int terrain=0, lod=-1 ; } ;
        std::array<patch,tiles*tiles> patches{} ;
        std::array<unsigned,4> counts{} ;

        static float profile(float x, float z, motor::noise::gradient_noise_t const & n)
        {
            float const wx=x,wz=z ;
            x *= .425f ; z *= .365f ;
            auto noise = [&](float f){return n.noise(128.7f+x*f, 141.3f+z*f);};
            float const broad=noise(.0038f), mid=noise(.014f), fine=noise(.042f);
            float const u=x+108*broad+38*mid, v=z+115*noise(.006f);
            float const lake=std::sqrt(u*u/(285*285)+v*v/(465*465));
            float h=std::clamp((lake-1)*64.f,-43.f,48.f)+11*mid+4*fine;
            // Each summit has a steep face and a longer shoulder. Offset ranges
            // form saddles and valleys rather than one continuous mountain wall.
            struct peak { float x,z,h,wx,wz,lean; };
            static constexpr peak peaks[]={
                {-475,-400,273,370,360,.36f},{-230,-640,330,320,300,-.40f},
                {30,-740,428,390,345,.55f},{240,-610,310,290,295,-.5f},
                {565,-280,355,345,405,.5f},{660,105,260,320,330,-.35f},
                {530,535,315,385,330,.48f},{-80,780,342,390,405,.4f},
                {-540,450,285,340,460,-.47f},{-650,30,305,315,400,.45f}};
            for(auto const & p:peaks){
                float const dz=(v-p.z)/p.wz, dx=(u-p.x)/p.wx+dz*p.lean;
                // Intersect tilted rock faces; a long crest splits into crags
                // instead of ending in the rotationally symmetric tip of a cone.
                float const spur=std::abs(dx+.36f*dz+.13f*std::sin(dz*6+p.lean*3));
                float const d=std::max(spur*(1.10f+.33f*p.lean),std::abs(dz)*.83f)
                    +.24f*std::abs(dx-.9f*dz)
                    +.06f*std::sin(11.f*dz+4.f*dx);
                float const shoulder=1.f-d;
                h=std::max(h,p.h*shoulder+35*broad+15*mid+5*fine-5);
            }
            float const rock=std::clamp((h-32)/100,0.f,1.f);
            float const gullies=std::abs(n.noise(90+x*.016f+z*.006f,86+z*.009f+2*mid));
            h += rock*(54*broad-75*gullies+18*mid+6*noise(.060f));
            // Distant watersheds flank the valley, with a broad saddle down its axis.
            auto ridge=[&](float across,float along,float centre,float width,float lift){
                float const sweep=240*std::sin(along*.0014f)+95*std::sin(along*.0039f);
                float const spine=std::max(0.f,1-std::abs(across-centre-sweep)/width);
                float const teeth=.70f+.22f*std::sin(along*.0028f)+.12f*std::sin(along*.0063f+1.6f);
                float const crags=n.noise(103+along*.0031f,53+across*.0023f);
                float const cuts=std::abs(n.noise(83+along*.0064f,91+across*.0035f+1.4f*crags));
                return spine*spine*(lift*teeth+300*crags-215*cuts+85*mid);
            };
            float const outer=std::max({ridge(wz,wx,-3350,1280,1170),ridge(wz,wx,3740,1400,950),
                ridge(wx,wz,3480,1290,1020),ridge(wx,wz,-3550,1280,940)});
            float const island=59.f-std::hypot((wx+260.f)*.22f,(wz+110.f)*.44f)+11*broad+5*mid;
            float const elevated=std::clamp((h+outer-140.f)/350.f,0.f,1.f);
            float const fault=n.noise(143+wx*.0048f,64+wz*.0057f);
            float const ribs=std::abs(n.noise(106+wx*.012f+.9f*fault,82+wz*.0042f-.35f*fault));
            float const joint=std::abs(n.noise(91+wx*.0045f+wz*.0041f,62+wz*.019f));
            float const spurs=104*fault-118*ribs-47*joint;
            float const base=std::max(h+outer+elevated*spurs,island);
            float const inland=std::clamp((base-4.f)/23.f,0.f,1.f);
            float const high=std::clamp((base-55.f)/210.f,0.f,1.f);
            float const hummock=n.noise(41.f+wx*.021f,74.f+wz*.016f);
            float const ledge=std::abs(n.noise(23.f+wx*.026f+wz*.009f,17.f+wz*.014f+fault));
            return base+inland*((3.5f+12.f*high)*hummock+high*19.f*(.32f-ledge));
        }
    public:
        auto const & shore() const { return shore_anchor; }
        void select(float x,float y,float z,float viewport_height)
        {
            counts.fill(0);
            constexpr float thresholds[]={690,1540,2850};
            for(int j=0;j<tiles;++j) for(int i=0;i<tiles;++i){
                auto &p=patches[j*tiles+i];
                float const cx=(i+.5f)*edge*step-radius,cz=(j+.5f)*edge*step-radius;
                float const dx=std::max(0.f,std::abs(cx-x)-edge*step*.5f);
                float const dz=std::max(0.f,std::abs(cz-z)-edge*step*.5f);
                float const dy=.35f*std::abs(y-ground(cx,cz));
                float const d=std::sqrt(dx*dx+dz*dz+dy*dy);
                if(p.lod<0) p.lod=0;
                while(p.lod<3 && d>thresholds[p.lod]*1.06f) ++p.lod;
                while(p.lod>0 && d<thresholds[p.lod-1]*.94f) --p.lod;
                float const px=viewport_height/(1.0926f*std::max(d,1.f));
                if(p.terrain>p.lod) p.terrain=p.lod;
                while(p.terrain>0 && p.error[p.terrain]*px>3.8f) --p.terrain;
                while(p.terrain<p.lod && p.error[p.terrain+1]*px<3.1f) ++p.terrain;
                ++counts[p.terrain];
            }
        }
        auto const & lod_counts() const { return counts; }
        template<class F> void each_draw(F draw) const
        {
            for(auto const &p:patches){
                auto const &r=p.spans[p.terrain];
                draw(r.first,r.count);
                auto const &w=p.woods[p.lod]; if(w.count) draw(w.first,w.count);
            }
        }
        float ground(float x,float z) const
        {
            float const u=std::clamp((x+radius)/step,0.f,float(cells)-.001f);
            float const v=std::clamp((z+radius)/step,0.f,float(cells)-.001f);
            int const i=int(u), j=int(v), k=j*(cells+1)+i;
            auto mix=[](float a,float b,float t){return a+(b-a)*t;};
            return mix(mix(heights[k],heights[k+1],u-i),mix(heights[k+cells+1],heights[k+cells+2],u-i),v-j);
        }
        motor::graphics::geometry_object_t build()
        {
            namespace g=motor::graphics;
            motor::noise::gradient_noise_t noise(7103,8,3);
            heights.resize((cells+1)*(cells+1));
            std::vector<vertex> vertices;
            std::vector<unsigned> indices;
            for(int j=0;j<=cells;++j) for(int i=0;i<=cells;++i)
                heights[j*(cells+1)+i]=profile(i*step-radius,j*step-radius,noise);
            for(int j=0;j<=cells;++j) for(int i=0;i<=cells;++i){
                float const x=i*step-radius,z=j*step-radius,h=heights[j*(cells+1)+i];
                float horizon[2]={};
                for(int side=0;side<2;++side) for(float t=18.f;t<5100.f;t*=1.59f){
                    float const k=side?-t:t;
                    horizon[side]=std::max(horizon[side],(ground(x-.88f*k,z+.475f*k)-h)/t);
                }
                vertices.push_back({x,h,z,ground(x-step,z)-ground(x+step,z),2*step,
                    ground(x,z-step)-ground(x,z+step),-horizon[0],horizon[1]});
            }
            using levels=std::array<std::vector<unsigned>,4>;
            std::vector<levels> forest(tiles*tiles);
            std::mt19937 rng(7103);
            std::uniform_real_distribution<float> unit(0,1);
            auto rnd=[&](){return unit(rng);};
            auto tree=[&](float x,float z,float h,float tall,float shape,float tint,levels &out){
                auto point=[&](float a,float r,float y,float kind,float tone){
                    auto const id=unsigned(vertices.size());
                    vertices.push_back({x+r*std::cos(a),y,z+r*std::sin(a),std::cos(a),.42f,std::sin(a),kind,tone});
                    return id;
                };
                // Persistent wood and separate drooping branch fans leave gaps through
                // the near canopy; mid/far trees retain the same height and footprint.
                auto tri=[](auto &v,unsigned a,unsigned b,unsigned c){v.insert(v.end(),{a,b,c});};
                unsigned const wood=unsigned(vertices.size());
                for(int k=0;k<5;++k) point(k*1.25664f,tall*.029f,h,2,tint);
                unsigned top=point(0,0,h+tall*.94f,2,tint);
                for(int k=0;k<5;++k) tri(out[0],wood+k,top,wood+(k+1)%5);
                for(int tier=0;tier<6;++tier){
                    float const t=(tier+.5f)/6, y=h+tall*(.13f+.81f*t);
                    float const spread=tall*shape*(1-.79f*t);
                    for(int k=0;k<6;++k){
                        float const a=k*1.0472f+tier*2.39f+tint+.24f*rnd();
                        float const b=spread*(.7f+.46f*rnd());
                        unsigned const base=point(a,.08f*b,y+tall*.13f,1,tint+.09f*t);
                        point(a-.55f,.76f*b,y,1,tint);
                        point(a,b,y-.08f*tall,1,tint-.08f);
                        point(a+.55f,.74f*b,y,1,tint);
                        tri(out[0],base,base+1,base+2);tri(out[0],base,base+2,base+3);
                    }
                }
                for(int tier=0;tier<3;++tier){
                    unsigned const base=unsigned(vertices.size());
                    for(int k=0;k<7;++k) point(tint+k*.8976f+tier,shape*tall*(1-.29f*tier)*(k%2?.82f:1.f),
                        h+tall*(.14f+.24f*tier+(k%2?.07f:0.f)),1,tint);
                    top=point(0,0,h+tall*(.55f+.225f*tier),1,tint+.12f);
                    for(int k=0;k<7;++k) {
                        tri(out[1],base+k,top,base+(k+1)%7);
                        if(tier==2) tri(out[0],base+k,top,base+(k+1)%7);
                    }
                }
                unsigned const base=unsigned(vertices.size());
                for(int k=0;k<5;++k) point(tint+k*1.25664f,shape*tall,h+tall*.20f,1,tint);
                top=point(0,0,h+tall,1,tint+.12f);
                for(int k=0;k<5;++k){ tri(out[2],base+k,top,base+(k+1)%5); tri(out[3],base+k,top,base+(k+1)%5); }
            };
            // Groves have clearings and a ragged treeline; don't scatter uniformly.
            for(int i=0;i<3200;++i){
                float const cx=(rnd()*2-1)*2900,cz=(rnd()*2-1)*3200;
                float const size=22+82*rnd(), family=rnd();
                for(int k=0;k<18;++k){
                    float const a=rnd()*6.2832f,r=size*std::sqrt(rnd());
                    float const x=cx+r*std::cos(a),z=cz+.65f*r*std::sin(a),h=ground(x,z);
                    if(h<3 || h>165+40*family || std::abs(ground(x+6,z)-h)>4.2f)continue;
                    int const tile=int((z+radius)/(edge*step))*tiles+int((x+radius)/(edge*step));
                    tree(x,z,h-1,1.28f*(7+11*rnd()+3*family),.17f+.13f*family,.15f+.61f*rnd(),forest[tile]);
                }
            }
            // Moraine boulders form broken clusters, not evenly spaced dots.
            // Give every stone a buried foot, an asymmetric shoulder and a fractured top.
            float best=1.e20f;
            for(int g=0;g<9800;++g){
                float const cx=(rnd()*2-1)*2950,cz=(rnd()*2-1)*3100,hc=ground(cx,cz);
                float const grade=std::hypot(ground(cx+12,cz)-hc,ground(cx,cz+12)-hc)/12;
                if(hc < -2 || (hc>24 && (grade<.24f || grade>.94f))) continue;
                float const a=rnd()*6.2832f, mass=3+9*rnd();
                for(int b=0;b<9;++b){
                    float const spread=b?mass*(1+3*rnd()):0, t=a+rnd()*2.8f;
                    float const x=cx+spread*std::cos(t),z=cz+spread*std::sin(t),h=ground(x,z);
                    float const r=mass*(b?.09f+.48f*rnd():1.f), ry=r*(.55f+.74f*rnd());
                    if(h<0.15f) continue;
                    if(!b && h<7 && r>5){
                        float score=std::hypot(x-580.f,z-760.f);
                        if(score<best){best=score;shore_anchor={x,h,z,r};}
                    }
                    auto &out=forest[int((z+radius)/(edge*step))*tiles+int((x+radius)/(edge*step))];
                    unsigned const first=unsigned(vertices.size());
                    float const angle=6.2832f*rnd(),tone=.73f+.25f*rnd();
                    for(int ring=0;ring<3;++ring) for(int k=0;k<7;++k){
                        float const u=angle+k*.8976f+.08f*ring, cs=std::cos(u),sn=std::sin(u);
                        float const radial=(ring==2?.53f:ring==1?1.f:.87f)*(.81f+.31f*rnd());
                        float const y=ring==0?-1.1f:ring==1?.26f+.18f*rnd():.82f+.21f*cs+.12f*rnd();
                        vertices.push_back({x+r*(radial*cs+.16f*ring),h+ry*y,z+.77f*r*radial*sn,
                            cs,ring==2?1.6f:.35f,sn,3,tone*(ring==0?.5f:ring==1?.83f:1.f)});
                    }
                    for(int l=0;l<4;++l){
                        if((l>=2 && r<2) || (l==3 && r<4))continue;
                        for(unsigned k=0;k<7;++k){
                            unsigned lo=first+k,hi=first+(k+1)%7;
                            for(int ring=0;ring<2;++ring,lo+=7,hi+=7)
                                out[l].insert(out[l].end(),{lo,lo+7,hi,hi,lo+7,hi+7});
                        }
                        for(unsigned k=1;k<6;++k)out[l].insert(out[l].end(),{first+14,first+14+k+1,first+14+k});
                    }
                }
            }
            // Partly immersed stones around the inspection shore, independent of the forest seed.
            for(int k=0,placed=0;k<360 && placed<18;++k){
                float const angle=k*2.39996f, radius_m=3.f+.17f*k;
                float const x=shore_anchor[0]+radius_m*std::cos(angle),z=shore_anchor[2]+radius_m*std::sin(angle);
                float const h=ground(x,z),r=.55f+.14f*(k%8);
                if(h>=-.06f || h<-.46f*r) continue;
                auto &out=forest[int((z+radius)/(edge*step))*tiles+int((x+radius)/(edge*step))];
                unsigned const first=unsigned(vertices.size());
                for(int n=0;n<7;++n){
                    float const a=angle+n*.8976f,c=std::cos(a),s=std::sin(a);
                    vertices.push_back({x+r*c,h-.15f*r,z+.68f*r*s,c,.45f,s,3,.84f});
                }
                vertices.push_back({x+.16f*r,h+.63f*r,z,0,1,0,3,.93f});
                for(int l=0;l<2;++l) for(unsigned n=0;n<7;++n)
                    out[l].insert(out[l].end(),{first+n,first+7,first+(n+1)%7});
                ++placed;
            }
            // Understory shares the existing vegetation batches. Keep the small
            // tufts in the near LODs so they don't shimmer on distant hillsides.
            // The near mesh splits each cell along b--d, not a bilinear patch.
            auto near_surface=[&](float x,float z){
                float const u=std::clamp((x+radius)/step,0.f,float(cells)-.001f);
                float const v=std::clamp((z+radius)/step,0.f,float(cells)-.001f);
                int const i=int(u),j=int(v),k=j*(cells+1)+i;
                float const s=u-i,t=v-j,a=heights[k],d=heights[k+1],b=heights[k+cells+1],c=heights[k+cells+2];
                return s+t<=1 ? a+s*(d-a)+t*(b-a) : c+(1-s)*(b-c)+(1-t)*(d-c);
            };
            for(int patch=0;patch<6500;++patch){
                bool const shore_patch=patch<100;
                float const cx=shore_patch?shore_anchor[0]+(rnd()*2-1)*85:(rnd()*2-1)*2900;
                float const cz=shore_patch?shore_anchor[2]+(rnd()*2-1)*85:(rnd()*2-1)*3200;
                float const spread=5+22*rnd(), hue=.52f+.38f*rnd();
                for(int plant=0;plant<9;++plant){
                    float const x=cx+(rnd()*2-1)*spread,z=cz+(rnd()*2-1)*spread,h=ground(x,z);
                    if(h<.6f || h>185 || std::hypot(ground(x+3,z)-h,ground(x,z+3)-h)>1.8f) continue;
                    auto &out=forest[int((z+radius)/(edge*step))*tiles+int((x+radius)/(edge*step))];
                    bool const grass=h<12 || rnd()<.38f;
                    float const height=grass?.90f+.85f*rnd():1.15f+1.75f*rnd();
                    float const phase=rnd()*6.2832f;
                    for(int blade=0;blade<5;++blade){
                        float const a=phase+blade*1.25664f,dx=std::cos(a),dz=std::sin(a);
                        float const r=height*(grass?.31f:.64f),w=r*(grass?.46f:.78f);
                        unsigned const v=unsigned(vertices.size());
                        float const lx=x+r*dx-w*dz,lz=z+r*dz+w*dx,rx=x+r*dx+w*dz,rz=z+r*dz-w*dx;
                        vertices.push_back({lx,near_surface(lx,lz)-.025f,lz,dx,.4f,dz,1,hue*.65f});
                        vertices.push_back({rx,near_surface(rx,rz)-.025f,rz,dx,.4f,dz,1,hue*.65f});
                        float const tip=grass?r*1.7f:r*.35f;
                        vertices.push_back({x+tip*dx,near_surface(x+tip*dx,z+tip*dz)+height*(.68f+.32f*rnd()),z+tip*dz,dx,1.f,dz,1,hue});
                        out[0].insert(out[0].end(),{v,v+1,v+2});
                        if(!grass) out[1].insert(out[1].end(),{v,v+1,v+2});
                    }
                }
            }
            for(int j=0;j<tiles;++j) for(int i=0;i<tiles;++i){
                int const tid=j*tiles+i;
                for(int level=0;level<4;++level){
                    int const stride=1<<level;
                    auto & span=patches[tid].spans[level]; span.first=indices.size();
                    auto id=[&](int x,int z){return unsigned((j*edge+z)*(cells+1)+i*edge+x);};
                    for(int z=0;z<edge;z+=stride) for(int x=0;x<edge;x+=stride){
                        unsigned a=id(x,z),b=id(x,z+stride),c=id(x+stride,z+stride),d=id(x+stride,z);
                        if(stride==1 || (x && z && x+stride<edge && z+stride<edge)){
                            indices.insert(indices.end(),{a,b,d,d,b,c});continue;
                        }
                        // Both sides always emit the full-resolution shared edge.
                        unsigned const centre=id(x+stride/2,z+stride/2);
                        auto side=[&](int sx,int sz,int dx,int dz,bool boundary){
                            int increment=boundary?1:stride;
                            for(int t=0;t<stride;t+=increment) indices.insert(indices.end(),{centre,
                                id(sx+dx*t,sz+dz*t),id(sx+dx*(t+increment),sz+dz*(t+increment))});
                        };
                        side(x,z,0,1,x==0);side(x,z+stride,1,0,z+stride==edge);
                        side(x+stride,z+stride,0,-1,x+stride==edge);side(x+stride,z,-1,0,z==0);
                    }
                    span.count=indices.size()-span.first;
                    // Bound the vertical screen error by comparing the coarse triangles
                    // to their full-resolution samples (interior diagonal b--d).
                    auto &err=patches[tid].error[level];
                    if(level) for(int z=0;z<edge;++z) for(int x=0;x<edge;++x){
                        int const x0=x/stride*stride,z0=z/stride*stride;
                        float const u=float(x-x0)/stride,v=float(z-z0)/stride;
                        float a=heights[id(x0,z0)],b=heights[id(x0,z0+stride)];
                        float c=heights[id(x0+stride,z0+stride)],d=heights[id(x0+stride,z0)];
                        float coarse=u+v<=1 ? a+(d-a)*u+(b-a)*v : c+(b-c)*(1-u)+(d-c)*(1-v);
                        err=std::max(err,std::abs(coarse-heights[id(x,z)]));
                    }
                    if(level) err=std::max(err,patches[tid].error[level-1]);
                    auto const &trees=forest[tid][level];
                    patches[tid].woods[level]={indices.size(),trees.size()};
                    indices.insert(indices.end(),trees.begin(),trees.end());
                }
            }
            auto vb=g::vertex_buffer_t().add_layout_element(g::vertex_attribute::position,g::type::tfloat,g::type_struct::vec3)
                .add_layout_element(g::vertex_attribute::normal,g::type::tfloat,g::type_struct::vec3)
                .add_layout_element(g::vertex_attribute::texcoord0,g::type::tfloat,g::type_struct::vec2);
            vb.resize(vertices.size()).update<vertex>([&](auto *p,size_t){std::copy(vertices.begin(),vertices.end(),p);});
            auto ib=g::index_buffer_t().set_layout_element(g::type::tuint);
            ib.resize(indices.size()).update<unsigned>([&](auto *p,size_t){std::copy(indices.begin(),indices.end(),p);});
            return g::geometry_object_t("flight_grid",g::primitive_type::triangles,std::move(vb),std::move(ib));
        }
    };
}
